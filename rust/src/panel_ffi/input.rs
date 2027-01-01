//! SDL reports the pointer in window coordinates. Button edges round to
//! output pixels. Pass both sizes to `dialogs::layout` so the clickable
//! area follows the painted edges when a window moves between displays.
use super::*;
use crate::{
    dialogs::Control,
    render::output::Pixels,
    sdl_ffi::{events, video::*},
};

pub(super) struct Controller {
    pub controls: bool,
    pub testing: bool,
    automatic: bool,
    remapping: bool,
    instance: u32,
    start: bool,
}
impl Controller {
    pub(super) fn new(d: &Dialog<'_>) -> Self {
        let controls = d.controls();
        let test = controls.filter(|v| v.page == Control::Test);
        Self {
            controls: controls.is_some(),
            testing: test.is_some(),
            automatic: test.is_some_and(|v| v.follow_auto),
            remapping: controls.is_some_and(|v| v.page == Control::Remap && !v.listening),
            instance: test.map_or(0, |v| v.info.instance),
            start: test.is_some_and(|v| v.info.start),
        }
    }
    pub(super) fn mode(&self, capturing: bool) -> Mode {
        if self.remapping {
            Mode::Remap
        } else if self.automatic {
            Mode::Test
        } else if self.testing || capturing {
            Mode::Off
        } else {
            Mode::Panel
        }
    }
    pub(super) fn refresh(&mut self, d: &Dialog<'_>) {
        if let Some(view) = d.controls()
            && self.testing
            && self.instance != view.info.instance
        {
            self.instance = view.info.instance;
            self.start = view.info.start
        }
    }
    /// A quick Start tap can occur between meter refreshes. Wait for
    /// release when the selected device entered the page holding Start.
    fn cancel(&mut self, e: &Event) -> bool {
        if self.instance == 0 || e.pad_button() != Some((self.instance, events::START)) {
            return false;
        }
        if e.kind() == events::PAD_UP {
            self.start = false;
            false
        } else {
            !self.start
        }
    }
}

pub(super) fn sizes(window: Handle) -> Option<(Pixels, Pixels)> {
    let mut size = Pixels::default();
    let mut output = Pixels::default();
    // SAFETY: the owner keeps the SDL window and renderer for this visit.
    unsafe {
        if window.is_null()
            || !SDL_GetWindowSize(window, &mut size.w, &mut size.h)
            || size.w < 1
            || size.h < 1
        {
            return None;
        }
        let renderer = SDL_GetRenderer(window);
        if renderer.is_null()
            || !SDL_GetCurrentRenderOutputSize(renderer, &mut output.w, &mut output.h)
            || output.w < 2
            || output.h < 2
        {
            return None;
        }
    }
    Some((size, output))
}
fn point(window: Handle, x: f32, y: f32) -> (f64, f64) {
    sizes(window).map_or((-1., -1.), |(size, output)| {
        dialogs::layout::pointer(size, output, x, y)
    })
}

impl Live<'_> {
    fn edit(&self, event: &Event) -> bool {
        let mut draft = self.editor.get();
        let mut c = self.cursor.get();
        // SAFETY: read and copy all composed bytes before another pump.
        if let Some(bytes) = unsafe { event.text() } {
            draft.insert(&mut c.focus, bytes);
            c.dirty = true;
        } else if let Some((key, ..)) = event.key_press()
            && let Some(dirty) = draft.key(&mut c.focus, key)
        {
            c.dirty |= dirty;
        } else {
            return false;
        }
        self.editor.set(draft);
        self.publish(c);
        true
    }
    pub(super) fn event(
        &self,
        window: Handle,
        e: &Event,

        _context: Handle,
        capture: Option<&mut host::Capture>,
        pad: &mut Controller,
    ) -> Action {
        if matches!(e.kind(), events::QUIT | events::CLOSE) {
            host::close();
            return Action::Stop;
        }
        if matches!(self.source, Source::Editor) && self.edit(e) {
            return Action::Stay;
        }
        if matches!(e.kind(), events::TEXT | events::KEY_DOWN)
            && let Source::Updating(source, _) = &self.source
            && source.borrow_mut().edit(e)
        {
            let mut cursor = self.cursor.get();
            cursor.focus = 0;
            cursor.dirty = true;
            self.publish(cursor);
            return Action::Stay;
        }
        let capturing = capture.is_some();
        if let Some(capture) = capture {
            match capture.read(e.change(false)) {
                -1 if e.kind() == events::PAD_DOWN => return Action::Back,
                -1 => return Action::Stop,
                control if control >= 0 => return Action::Leave(dialogs::BUTTON + control),
                _ => {}
            }
        }
        if pad.cancel(e) {
            return Action::Back;
        }
        match e.kind() {
            events::RESIZED | events::PIXELS_CHANGED | events::SCALE_CHANGED => {
                match &self.source {
                    Source::Updating(source, _) => source.borrow_mut().resize(),
                    #[cfg(feature = "module-tests")]
                    Source::Legacy(old) => old.resize(_context),
                    _ => {}
                }
                self.painted.set(false)
            }
            events::EXPOSED | events::RESTORED => self.painted.set(false),
            _ => {}
        }
        let mut c = self.cursor.get();
        let action = self
            .view(|d| {
                if e.kind() == events::FOCUS_LOST {
                    c.blur(d)
                } else if let Some((y, flipped)) = e.wheel() {
                    c.wheel(d, y, flipped)
                } else if let Some((x, y)) = e.motion() {
                    let (x, y) = point(window, x, y);
                    c.motion(d, x, y)
                } else if let Some((button, x, y)) = e.mouse_button() {
                    let down = e.kind() == events::MOUSE_DOWN;
                    if down && button == 3 {
                        return c.right_click(d);
                    }
                    if button == 1 {
                        let (x, y) = point(window, x, y);
                        if down {
                            c.press(d, x, y)
                        } else {
                            return c.release(d, x, y);
                        }
                    }
                } else if let Some((key, mods, false)) = e.key_press() {
                    return c.key(d, key, mods, capturing);
                }
                Action::Stay
            })
            .unwrap_or(Action::Stop);
        self.publish(c);
        action
    }
}

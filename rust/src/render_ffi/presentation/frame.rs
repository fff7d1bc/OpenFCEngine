//! The packet arena is reused between split cameras. Decode all borrowed
//! data for one view before returning to the software painter.
use super::*;
use crate::{
    profile::settings::{AA, HUD, SHADOW, SMOOTH},
    render::{output::FrameResult, presentation::View},
    render_ffi::{
        decoder::{self, Frame},
        overlay::{self, Overlays},
        wide,
    },
    stream_ffi,
};
use alloc::boxed::Box;

#[derive(Clone, Copy)]
struct List {
    head: u32,
    serial: u32,
    cameras: u32,
    index: u32,
}

// The packet, impact and shadow tables are much larger than a normal
// stack frame. Reuse an owned allocation but never hold a state lock
// during a camera callback. Preparation refreshes every count and source.
struct Layers(Box<Overlays>);
// SAFETY: inactive storage is never read. Pointed-to data is consumed on
// the rendering thread between prepare and the end of the current draw.
unsafe impl Send for Layers {}
static FREE: State<Option<Layers>> = State::new(None);
impl Layers {
    fn take() -> Self {
        FREE.try_with(Option::take).flatten().unwrap_or_else(|| {
            // SAFETY: the C layout contains scalars, nullable pointers and
            // light tags, whose zero discriminant is Flash.
            Self(unsafe { Box::<Overlays>::new_zeroed().assume_init() })
        })
    }
    fn put(self) {
        FREE.try_with(|free| *free = Some(self));
    }
}

fn initial(list: List, timeline: Timeline) -> Frame {
    let size = timeline.dimensions();
    let view = if list.cameras == 2 {
        if list.index == 0 { 1 } else { 2 }
    } else {
        0
    };
    Frame {
        head: list.head,
        serial: list.serial,
        radio_image: stream_ffi::image(),
        width: size.w,
        height: size.h,
        source_width: mode::ORIGINAL.w,
        source_height: mode::ORIGINAL.h,
        view,
        edge_hud: (appearance() & HUD != 0).into(),
        hud_side: Some(wide::fc_wide_hud_side),
        clear_rgba: [0, 0, 0, 255],
        ..Frame::default()
    }
}

fn prepare(frame: &mut Frame, passes: &mut Overlays, s: Session, tick: u32) {
    // An incomplete expanded grid must use the entire fitted list.
    let original = frame.head;
    frame.head = wide::fc_wide_head(original);
    frame.aspect = (frame.head != original).into();
    let map = s.timeline.map;
    let look = appearance();
    if !map {
        frame.antialias = (look & AA != 0).into();
        frame.smooth_textures = (look & SMOOTH != 0).into();
        frame.texture_mode = s.texture;
        frame.details = look & MATERIALS;
    }
    frame.original = Some(atlas::original);
    // Pause can enable any effect after the original packets expire.
    overlay::capture(frame.aspect != 0, tick, if map { 1 } else { 2 }, passes);
    frame.occlusion = passes.occlusion;
    if passes.terrain.count != 0 {
        frame.terrain = &passes.terrain
    }
    if passes.has_impacts != 0 {
        frame.impacts = &passes.impacts
    }
    if passes.lights.count != 0 {
        frame.lights = &passes.lights
    }
    if passes.fire.count != 0 {
        frame.fire = &passes.fire
    }
    if passes.shadows.count != 0 {
        frame.shadows = &passes.shadows
    }
    frame.surface_shadows = (look & SHADOW != 0).into();
}

pub(crate) fn draw(head: u32, tick: u32) {
    use crate::{
        mission::flow::frame::SERIAL,
        render::{
            RGB565,
            software::{BACK_PITCH, submit::CAMERA_INDEX},
            wide::{PilotView, pilot_view},
        },
    };
    // The logical cameras still arrive in order. Beginning the second
    // one would retire the completed first image even if we then skipped
    // its submission. Consume only this hidden camera's overlay records.
    // SAFETY: this synchronous draw still owns the packet slot.
    let pilot = unsafe { enter(pilot_view) };
    if pilot == PilotView::Hidden {
        if capturing() {
            let mut layers = Layers::take();
            overlay::capture(false, tick, 0, &mut layers.0);
            layers.put();
        }
        return;
    }
    // Always consume the previous half of a split pair, even when a
    // mode change or a failed lock invalidates this submission.
    let pending = update(|s| s.timeline.begin());
    if !capturing() {
        return;
    }
    // SAFETY: the engine owns a locked software surface on this thread.
    // The packet arena stays live through the synchronous decoder call.
    let view = unsafe {
        enter(|r| {
            let cameras = cameras(r);
            if cameras == 0 || r.u32(BACK_PITCH) != 1280 || r.u8(RGB565) == 0 {
                return None;
            }
            Some(List {
                head,
                serial: r.u32(SERIAL),
                cameras,
                index: if cameras == 2 { r.u32(CAMERA_INDEX) } else { 0 },
            })
        })
    };
    let Some(list) = view else { return };
    let s = state();
    let mut frame = initial(list, s.timeline);
    let mut first = None;
    if list.cameras == 2 {
        // SAFETY: split_head only reads the synchronous packet source.
        let head = if list.index <= 1 {
            unsafe { decoder::hd_split_head(&frame) }
        } else {
            0
        };
        if head == 0 || (pilot == PilotView::Shared && list.index != 0 && pending.is_none()) {
            if update(|s| s.timeline.skip()) < 5 {
                let reason = if head == 0 {
                    "invalid split viewport"
                } else {
                    "missing first camera"
                };
                crate::log!(
                    "scene fallback tick={tick} view={} reason={reason}",
                    list.index
                );
            }
            return;
        }
        frame.head = head;
        if pilot == PilotView::Selected {
            // Validate both split prefix commands above, then let the
            // decoder handle this list as one complete image.
            frame.view = 0;
        } else if list.index != 0 {
            first = pending
        }
    }
    let mut layers = Layers::take();
    if s.timeline.omit {
        overlay::capture(false, tick, 0, &mut layers.0);
        update(|s| s.timeline.omit_view(frame.view == 1));
    } else {
        prepare(&mut frame, &mut layers.0, s, tick);
        // SAFETY: the packet reader, overlay arrays and camera are valid
        // until submit returns. A backend must copy anything it retains.
        unsafe { submit(s, first, &frame, tick) }
    }
    layers.put();
}

unsafe fn submit(s: Session, first: Option<View>, frame: &Frame, tick: u32) {
    let wide = frame.aspect != 0;
    let map = s.timeline.map;
    let pair = s.timeline.can_pair(first, wide);
    if s.timeline.target.h == 0 {
        // Original needs only a CPU copy on a pause tick. No context
        // switch, renderer submission or presentation is allowed here.
        if pair {
            // SAFETY: only the renderer owns this decoder, and no display
            // call is in progress during an Original comparison.
            let result = unsafe {
                decoder::hd_scene_decode(s.output.decoded.cast(), frame, ptr::null_mut())
            };
            update(|s| match result {
                FrameResult::Buffered => {
                    s.timeline.first = Some(View {
                        wide: true,
                        ..View::default()
                    })
                }
                FrameResult::Complete => s.timeline.comparison.wait_for_pixels(tick, frame.serial),
                FrameResult::Refused | FrameResult::Failed => {}
            })
        }
        return;
    }

    let picked = diagnostics::picked(tick);
    // SAFETY: prepare attached only initialized passes, borrowed for submit.
    unsafe { diagnostics::lights(tick, frame, picked) }
    let Some(current) = s.output.enter(s.owner) else {
        if update(|s| s.timeline.skip()) == 0 {
            crate::log!("scene skipped: wrong thread or context")
        }
        return;
    };
    if s.first_draw == 0 {
        let start = unsafe { SDL_GetTicksNS() };
        update(|s| s.first_draw = start);
    }
    let mut stats = Stats::default();
    let result = unsafe { s.output.frame.expect("frame")(s.output.state, frame, &mut stats) };
    let view = View { stats, wide, map };
    let Some((image, total)) = update(|s| s.timeline.frame(result, tick, first, view)) else {
        drop(current);
        if result == FrameResult::Failed {
            release()
        }
        if result == FrameResult::Failed
            || (result == FrameResult::Refused && s.timeline.counts.skipped < 5)
        {
            diagnostics::refusal(tick, &stats);
        }
        return;
    };

    if pair {
        update(|s| s.timeline.comparison.wait_for_pixels(tick, frame.serial))
    }
    diagnostics::materials(tick, frame, &stats, s.timeline.counts.submitted);
    window::labels(s.output, s.timeline.target, image.maps, first.is_some());
    if image.maps != 0 && diagnostics::logging() {
        crate::log!(
            "tactical label tick={tick} {}",
            crate::frontend_ffi::mission()
                .as_c_str()
                .to_str()
                .unwrap_or("?")
        );
    }
    if picked {
        diagnostics::capture(tick, image.maps, s.output)
    }
    if s.timeline.counts.submitted.is_multiple_of(500) {
        crate::log!(
            "scene frame tick={tick} packets={} triangles={} uploads={} hit={} skipped={}",
            total.packets,
            total.triangles,
            total.uploads,
            total.cache_hits,
            total.skipped
        );
    }
}

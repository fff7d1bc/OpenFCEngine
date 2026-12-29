//! Persistence runs before any side effects. Keep the requested display
//! separate from the actual render target after a refused live switch.
use super::*;
use crate::{
    dialogs::picture::{Picture, RATIOS, RESOLUTION},
    frontend::preferences::{BASIC, Options, implicit_texture, layout_name, remembered},
    input_ffi::pad,
    menu::{SAVE_EFFECTS, SAVE_MUSIC},
    mixer_ffi::watching,
    profile::{
        Preferences,
        settings::{AA, Camera, LIGHTS, Pad},
    },
    render::screen::Scale,
    sdl_ffi::{placement::Mode, window},
};

#[derive(Clone, Copy)]
pub(super) struct Settings {
    pub scene: [i32; 2],
    pub applied: [i32; 2],
    pub look: i32,
    pub pad: i32,
    pub speech: i32,
    pub limiter: i32,
    pub camera: [Camera; 2],
    pub volume: Option<[i32; 2]>,
    pub probe: bool,
    pub controller: Option<Error>,
    pub upscaling: Option<Error>,
}
impl Settings {
    pub const NEW: Self = Self {
        scene: [0, 0],
        applied: [0, 0],
        look: 0,
        pad: 0,
        speech: 100,
        limiter: 0,
        camera: [Camera::ORIGINAL; 2],
        volume: None,
        probe: false,
        controller: None,
        upscaling: None,
    };
    pub fn pending(self, height: i32, aspect: i32) -> bool {
        if height == 0 {
            self.applied[0] != 0 && desktop::active()
        } else {
            self.applied != [height, aspect]
        }
    }
    pub fn restart(self, p: Picture) -> bool {
        if self.scene != [p.height, p.aspect] && desktop::can_switch() {
            return false;
        }
        self.pending(p.height, p.aspect)
    }
    pub fn picture(self) -> Picture {
        let [height, aspect] = self.scene;
        Picture {
            height,
            aspect,
            look: self.look,
            texture: desktop::texture(),
        }
    }
}
pub(super) fn settings() -> Settings {
    ui(|u| u.settings)
}
fn update(f: impl FnOnce(&mut Settings)) {
    ui(|u| f(&mut u.settings))
}
fn writable() -> bool {
    ui(|u| u.ordinary.is_some())
}
pub(super) fn failed() -> u32 {
    ui(|u| u.ordinary.as_ref().map_or(0, |s| s.failed))
}
fn publish(changes: Preferences) -> Result {
    ui(|u| {
        let s = u.ordinary.as_mut().ok_or(Error::Io)?;
        let mut failed = s.failed;
        let result = changes.apply(s, &mut failed);
        s.failed = failed;
        result
    })
}
fn camera() -> [Camera; 2] {
    [desktop::camera(0), desktop::camera(1)]
}
fn set_camera(pair: [Camera; 2]) {
    update(|s| s.camera = pair);
    for (i, c) in pair.into_iter().enumerate() {
        desktop::set_camera(i as u32, c)
    }
}
pub(super) fn restore_camera() {
    let mut pair = [Camera::ORIGINAL; 2];
    if writable() {
        match read(Kind::Camera) {
            Ok(Value::Camera(c)) => pair = c,
            Err(e) if e != Error::Empty => {
                crate::log!("camera settings unreadable status={}", e as i32)
            }
            _ => {}
        }
    }
    set_camera(pair);
}

/// A camera button changes the current view only. At visit close write
/// the two remembered views together if the saved choices still match.
#[cfg_attr(
    feature = "module-tests",
    unsafe(export_name = "fc_frontend_flush_camera")
)]
pub(crate) extern "C" fn flush_camera() {
    if !writable() || watching() {
        return;
    }
    let saved = settings().camera;
    let Some(pair) = remembered(saved, camera()) else {
        return;
    };
    if read(Kind::Camera) != Ok(Value::Camera(saved)) {
        crate::log!("camera memory skipped, profile unavailable or changed");
        return;
    }
    if let Err(e) = publish(Preferences {
        save_camera: 1,
        camera: pair,
        ..Preferences::default()
    }) {
        crate::log!(
            "camera memory save failed reason={}",
            text(profile::description(e as i32))
        );
        return;
    }
    update(|s| s.camera = pair);
    crate::log!(
        "camera memory saved p1={} p2={}",
        pair[0].last,
        pair[1].last
    );
}

pub(super) fn restore_mix() {
    let (speech, limiter) = match read(Kind::Mix) {
        Ok(Value::Mix(s, l)) => (s, l),
        _ => (100, 0),
    };
    mix(speech, limiter);
}
pub(super) fn mix(speech: i32, limiter: i32) {
    update(|s| {
        s.speech = speech;
        s.limiter = limiter
    });
    desktop::fc_audio_mix_settings(speech, limiter);
    crate::log!("mix settings speech={speech} limiter={limiter}");
}

/// Recordings compare the full progress page on retries. Publish pause
/// volume edits only when returning to the main menu.
pub(crate) fn return_to_menu(r: Records<'_>) {
    if let Some([effects, music]) = ui(|u| u.settings.volume.take()) {
        r.set_u8(SAVE_EFFECTS, effects as u8);
        r.set_u8(SAVE_MUSIC, music as u8);
    }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_preferences_return_to_menu() {
    records(return_to_menu)
}
fn audio(effects: i32, music: i32, paused: bool) {
    update(|s| s.volume = Some([effects, music]));
    if !paused {
        records(return_to_menu)
    }
    desktop::fc_set_effects_volume(effects);
    desktop::fc_set_music_volume(music);
    crate::log!(
        "audio applied effects={} music={}",
        desktop::fc_effects_volume(),
        desktop::music()
    );
}

unsafe extern "C" {
    fn SDL_getenv(key: *const c_char) -> *const c_char;
    fn getenv(key: *const c_char) -> *const c_char;
    fn atoi(number: *const c_char) -> i32;
}
fn controller_override() -> Option<bool> {
    // SAFETY: compare the immutable SDL setting before any other SDL call.
    let p = unsafe { SDL_getenv(c"OPENFC_CONTROLLER".as_ptr()) };
    if p.is_null() {
        return None;
    }
    match unsafe { CStr::from_ptr(p) }.to_bytes() {
        b"1" => Some(true),
        b"0" => Some(false),
        _ => None,
    }
}
pub(super) fn forced() -> bool {
    controller_override() == Some(true)
}
fn probe_look() -> Option<i32> {
    // SAFETY: the C runtime owns this string until the environment changes.
    let p = unsafe { getenv(c"FC_LOOK_TEST".as_ptr()) };
    if p.is_null() {
        return None;
    }
    let look = unsafe { atoi(p) };
    Value::Visuals(look & !(BASIC | LIGHTS))
        .encode()
        .ok()
        .map(|_| look)
}
fn setting(kind: Kind, name: &str) -> Result<Value> {
    let value = if writable() {
        read(kind)
    } else {
        Err(Error::Empty)
    };
    if let Err(e) = value
        && e != Error::Empty
    {
        crate::log!("{name} unreadable status={}", e as i32);
    }
    value
}
pub(super) fn initialize() -> i32 {
    pad::initialize(window::current())
}

pub(crate) fn video(probe: bool, logs: Option<&CStr>) {
    let mut s = settings();
    s.probe = probe;
    if let Ok(Value::Scene(h, a)) = read(Kind::Scene) {
        s.scene = [h, a];
    }
    let prior = read(Kind::Presentation);
    if let Ok(Value::Presentation(look, pad)) = prior {
        s.look = look;
        s.pad = pad
    }
    s.look &= BASIC;
    if let Ok(Value::Details(bits)) = setting(Kind::Details, "HD details") {
        s.look |= bits
    }
    if let Ok(Value::Visuals(bits)) = setting(Kind::Visuals, "Visual options") {
        s.look |= bits
    }
    if probe && let Some(n) = probe_look() {
        s.look = n
    }
    let texture = setting(Kind::Upscaling, "texture upscaling");
    s.upscaling = texture.err();
    desktop::set_texture(match texture {
        Ok(Value::Upscaling(t)) => t,
        Err(Error::Empty) => implicit_texture(s.look),
        _ => 0,
    });
    // Preserve fixed key emulation for an enabled legacy profile. New
    // interactive installs start in mixed keyboard and gamepad mode.
    let interactive = !automatic() || watching();
    let mut direct = interactive && !(prior.is_ok() && s.pad != 0);
    if interactive && prior == Err(Error::Empty) && controller_override() != Some(false) {
        s.pad = 1;
    }
    let mut layout = Pad::PRESETS[0];
    let controller = read(Kind::Controller);
    s.controller = controller.err();
    match controller {
        Ok(Value::Controller(d, l)) => {
            direct = d != 0;
            layout = l;
        }
        Err(e) if e != Error::Empty => {
            crate::log!("controller settings unreadable status={}", e as i32)
        }
        _ => {}
    }
    pad::apply(layout);
    pad::configure(direct, 0);
    crate::log!("appearance loaded={} controller={}", s.look, s.pad);
    if direct {
        crate::log!(
            "controller input=direct device=auto deadzone={} buttons={} sticks={},{}",
            layout.deadzone,
            layout_name(layout),
            layout.left,
            layout.right
        );
    } else if s.pad != 0 || forced() {
        crate::log!("controller input=keyboard device=auto deadzone=25 buttons=FIXED-KEYS");
    }
    pad::request(s.pad != 0);
    s.applied = s.scene;
    update(|state| *state = s);
    // SAFETY: the presentation host copies the optional path at entry.
    unsafe {
        desktop::request(
            s.scene[0],
            s.scene[1],
            probe.into(),
            logs.map_or(core::ptr::null(), CStr::as_ptr),
        )
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_video_start(probe: i32, logs: *const c_char) {
    // SAFETY: boot supplies a terminated string for the duration of this call.
    video(
        probe != 0,
        (!logs.is_null()).then(|| unsafe { CStr::from_ptr(logs) }),
    )
}

pub(super) fn initial(paused: bool) -> Options {
    let s = settings();
    let (scale, bars) = desktop::filter();
    let [effects, music] = records(|r| [r.u8(SAVE_EFFECTS) as i32, r.u8(SAVE_MUSIC) as i32]);
    let mut o = Options {
        mode: desktop::mode(),
        scale,
        bars,
        picture: s.picture(),
        pad: s.pad,
        record: policy(),
        effects,
        music,
        direct: pad::direct().into(),
        device: pad::choice(),
        layout: pad::layout(),
        speech: s.speech,
        limiter: s.limiter,
        camera: camera(),
    };
    if paused {
        o.picture.height = if desktop::active() { s.applied[0] } else { 0 };
        o.picture.aspect = s.applied[1];
        if let Some([effects, music]) = s.volume {
            o.effects = effects;
            o.music = music;
        }
    }
    o
}

fn save(mut changes: Preferences) -> bool {
    let s = settings();
    changes.preserve(
        s.upscaling == Some(Error::Empty),
        s.controller == Some(Error::Empty),
        s.pad != 0,
        || (pad::direct().into(), pad::layout()),
    );
    if let Err(e) = publish(changes) {
        crate::log!(
            "preferences save failed reason={}",
            text(profile::description(e as i32))
        );
        notice(
            c"PREFERENCES",
            if e == Error::Partial || failed() != 0 {
                c"SOME FILES MAY HAVE CHANGED. ACTIVE SETTINGS UNCHANGED.\nCHECK THE PROFILE FOLDER. RETRY IN PREFERENCES."
            } else {
                c"COULD NOT SAVE PREFERENCES. NO CHANGES APPLIED.\nCHECK THE PROFILE FOLDER AND RETRY."
            },
        );
        return false;
    }
    update(|s| {
        if changes.save_controller != 0 {
            s.controller = None
        }
        if changes.save_upscaling != 0 {
            s.upscaling = None
        }
    });
    true
}

fn apply(look: i32, requested: i32) {
    if settings().pad != requested {
        update(|s| s.pad = requested);
        pad::request(requested != 0);
        // Keep a forced controller connected through this launch.
        if (!forced() || !pad::enabled()) && initialize() < 0 {
            notice(
                c"CONTROLLER",
                c"UNAVAILABLE. CHECK THE CONTROLLER AND RETRY.",
            );
        }
    }
    update(|s| s.look = look);
    crate::log!("appearance applied={look} controller={requested}");
}

pub(super) fn save_comparison(draft: Picture) {
    let s = settings();
    let mut changes = Preferences::default();
    changes.picture(draft, s.pad, s.picture(), s.pad);
    if (!changes.changed_look() && changes.save_upscaling == 0) || !save(changes) {
        return;
    }
    if changes.changed_look() {
        apply(draft.look, s.pad)
    }
    if changes.save_upscaling != 0 {
        desktop::set_texture(draft.texture)
    }
}

pub(super) fn report(saved: bool, index: i32, bars: i32, mode: i32) {
    crate::log!(
        "display saved={} fullscreen={} scaling={} bars={} mode={}",
        saved as i32,
        (mode == Mode::Fullscreen as i32) as i32,
        text(Scale::ALL[index as usize].name()),
        bars,
        text(Mode::from_id(mode).name())
    );
}
pub(super) fn resolution(height: i32) -> &'static str {
    ascii(RESOLUTION[height as usize])
}
pub(super) fn aspect(height: i32, aspect: i32) -> &'static str {
    ascii(RATIOS[if height == 0 { 0 } else { aspect as usize }])
}
fn restart_notice(p: Picture) {
    let applied = settings().applied;
    let current = if desktop::active() { applied[0] } else { 0 };
    let reason = if p.height == 0 {
        "480P USES CLASSIC SHADOWS AND ORIGINAL TEXTURES."
    } else if current == 0 {
        "480P KEEPS CLASSIC SHADOWS UNTIL YOU RESTART."
    } else {
        "STARTING A MISSION WILL KEEP THE CURRENT VIEW."
    };
    let details = Text::<168>::new(format_args!(
        "SAVED FOR NEXT LAUNCH    {}  {}\nQUIT THE GAME AND OPEN IT AGAIN TO APPLY.\n{reason}",
        resolution(p.height),
        aspect(p.height, p.aspect)
    ));
    let stay = Text::<40>::new(format_args!(
        "CONTINUE AT {}  {}",
        if current == 0 {
            "480P"
        } else {
            resolution(current)
        },
        aspect(current, applied[1])
    ));
    crate::log!(
        "display restart required active={current} saved={} aspect={}",
        p.height,
        p.aspect
    );
    choose(Panel::new(
        c"RESTART REQUIRED",
        details.as_c_str(),
        &[stay.as_c_str()],
    ));
}

pub(super) fn commit(o: Options, initial: Options, reset: bool, paused: bool) -> bool {
    let state = settings();
    let p = o.picture;
    let aa = p.look & AA != 0 && state.look & AA == 0;
    let live = Options {
        picture: state.picture(),
        record: if paused { initial.record } else { policy() },
        pad: state.pad,
        layout: pad::layout(),
        direct: pad::direct().into(),
        speech: state.speech,
        limiter: state.limiter,
        ..initial
    };
    let edits = o.edits(initial, live, paused);
    let writes = edits.writes(reset, paused, failed());
    if !save(writes) {
        return false;
    }
    if writes.save_camera != 0 {
        set_camera(o.camera)
    }
    if edits.save_scene != 0 {
        update(|s| s.scene = [p.height, p.aspect]);
        crate::log!("scene saved height={} aspect={}", p.height, p.aspect);
        if desktop::change(p.height, p.aspect) != 0 {
            update(|s| s.applied = [p.height, p.aspect]);
            if p.height == 0 {
                desktop::keep();
            }
        }
    }
    if edits.save_recording != 0 {
        recording::configure(o.record);
    }
    if edits.save_audio != 0 {
        audio(o.effects, o.music, paused)
    }
    if edits.save_mix != 0 {
        mix(o.speech, o.limiter)
    }
    if edits.changed_look() {
        apply(p.look, o.pad)
    }
    if edits.save_upscaling != 0 {
        desktop::set_texture(p.texture)
    }
    if paused && (edits.save_upscaling != 0 || p.look != initial.picture.look) {
        desktop::prepare()
    }
    let device = if pad::enabled() { o.device } else { 0 };
    if (o.direct != 0) != pad::direct() || device != pad::choice() || live.layout != o.layout {
        pad::apply(o.layout);
        pad::configure(o.direct != 0, device);
        crate::log!(
            "controller input={} device={} deadzone={} buttons={} sticks={},{}",
            if o.direct != 0 { "direct" } else { "keyboard" },
            if device == 0 { "auto" } else { "session" },
            o.layout.deadzone,
            if o.direct != 0 {
                layout_name(o.layout)
            } else {
                "FIXED-KEYS"
            },
            o.layout.left,
            o.layout.right
        );
    }
    if edits.save_display != 0 {
        report(true, o.scale, o.bars, o.mode);
        desktop::set_filter(o.scale, o.bars);
    }
    if paused {
        return true;
    }
    desktop::set_window(o.mode, p.height, p.aspect);
    if settings().restart(p) {
        restart_notice(p)
    } else if p.height == 0 && aa {
        notice(
            c"MSAA NEEDS HD",
            if desktop::can_switch() {
                c"480P DOES NOT SUPPORT MSAA.\nCHOOSE 720P OR HIGHER IN DISPLAY AND SAVE."
            } else {
                c"480P DOES NOT SUPPORT MSAA.\nCHOOSE 720P OR HIGHER IN DISPLAY AND RESTART."
            },
        );
    } else if aa && !desktop::active() {
        notice(
            c"MSAA UNAVAILABLE",
            c"HD UNAVAILABLE. RUNNING AT 480P.\nMSAA AND HD EFFECTS ARE INACTIVE.",
        );
    }
    true
}

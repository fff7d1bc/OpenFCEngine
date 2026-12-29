//! The game thread publishes voice operations. The SDL callback renders
//! under the same mutex and packs samples after releasing it. Shutdown
//! joins the callback before touching the lock or its protected storage.
use crate::{
    exclusive::State,
    mixer::{BLOCK, Click, Format, Limiter, Mixer, RATE},
    sdl_ffi::{self as sdl, Shared},
};
use core::{
    ffi::{CStr, c_char},
    sync::atomic::{AtomicBool, AtomicI32, Ordering::Relaxed},
};

pub(crate) mod device;

unsafe extern "C" {
    fn sin(x: f64) -> f64;
    fn cos(x: f64) -> f64;
    fn powf(x: f32, y: f32) -> f32;
    fn fc_audio_begin_movie(rate: i32, period_seconds: *mut f64) -> i32;
    #[cfg(feature = "module-tests")]
    fn fc_menu_effect(id: u32, length: *mut u32) -> i32;
    #[cfg(feature = "module-tests")]
    fn fc_watching() -> i32;
}

static MIXER: Shared<Mixer> = Shared::new(Mixer::new());
static OPEN: AtomicI32 = AtomicI32::new(-1);
static MEASURE: AtomicBool = AtomicBool::new(false);
static MUTED: AtomicBool = AtomicBool::new(false);
static SPEECH: AtomicI32 = AtomicI32::new(100);
static LIMIT: AtomicBool = AtomicBool::new(false);
static MENU: AtomicI32 = AtomicI32::new(-1);

// Only the callback uses these buffers. The host serializes device
// requests, including all continuations of a long request.
struct Output {
    sum: [[f32; 2]; BLOCK],
    limiter: Limiter,
}
static OUTPUT: State<Output> = State::new(Output {
    sum: [[0.0; 2]; BLOCK],
    limiter: Limiter::new(),
});

fn fill(first: usize, output: &mut [[i16; 2]], reset: bool) {
    let n = output.len();
    let mixed = OUTPUT.try_with(|out| {
        let sum = &mut out.sum[..n];
        sum.fill([0.0; 2]);
        MIXER.with(|m| {
            let levels = crate::mixer::Levels {
                muted: MUTED.load(Relaxed),
                speech: SPEECH.load(Relaxed),
            };
            m.mix(first, sum, levels, sdl::counter);
        });
        out.limiter.pack(sum, output, LIMIT.load(Relaxed), reset);
    });
    if mixed.is_none() {
        output.fill([0; 2]);
    }
}

fn open() -> bool {
    let status = OPEN.load(Relaxed);
    if status >= 0 {
        return status != 0;
    }
    OPEN.store(0, Relaxed);
    if !MIXER.open() {
        return false;
    }
    // SAFETY: the CRT math functions take values, and initialization
    // finishes before SDL can start a callback.
    MIXER.with(|m| m.prepare(|x| unsafe { sin(x) }, |x| unsafe { cos(x) }));
    let ok = device::open(RATE as i32, MEASURE.load(Relaxed));
    OPEN.store(ok.into(), Relaxed);
    ok
}

fn create(bytes: u32, channels: u32, bits: u32, rate: u32) -> u32 {
    let Some(format) = Format::new(channels, bits, rate) else {
        return 0;
    };
    if !open() {
        return 0;
    }
    let Some(data) = format.silence(bytes) else {
        return 0;
    };
    MIXER.with(|m| m.create(format, data)).unwrap_or(0)
}

fn levels(id: u32, gain: u32, pan: u32) -> bool {
    // SAFETY: the system power function consumes two scalar floats.
    MIXER
        .with(|m| m.levels(id, gain, pan, |db| unsafe { powf(10.0, db) }))
        .unwrap_or(false)
}
fn effects(value: i32) {
    MUTED.store(value <= 0, Relaxed);
    if MEASURE.load(Relaxed) {
        crate::log!("effects level={}", value);
    }
}

#[cfg(not(feature = "module-tests"))]
pub(crate) struct Desktop;
#[cfg(not(feature = "module-tests"))]
impl crate::audio::Mixer for Desktop {
    fn open(&self) -> bool {
        open()
    }
    fn create(&self, bytes: u32, channels: u32, bits: u32, rate: u32) -> u32 {
        create(bytes, channels, bits, rate)
    }
    fn duplicate(&self, buffer: u32) -> u32 {
        MIXER.with(|m| m.duplicate(buffer)).unwrap_or(0)
    }
    fn release(&self, buffer: u32) {
        MIXER.with(|m| m.release(buffer));
    }
    fn upload(
        &self,
        r: crate::records::Records<'_>,
        buffer: u32,
        offset: u32,
        source: u32,
        bytes: u32,
    ) -> bool {
        let data = r.audio_bytes(source, bytes);
        // SAFETY: the scene retains the sample or speech record through
        // this copy. The mixer thread never reads the game directory.
        let samples = unsafe { core::slice::from_raw_parts(data, bytes as usize) };
        MIXER
            .with(|m| m.upload(buffer, offset, samples))
            .unwrap_or(false)
    }
    fn rewind(&self, buffer: u32) {
        MIXER.with(|m| m.rewind(buffer));
    }
    fn play(&self, buffer: u32, looped: bool) -> bool {
        MIXER.with(|m| m.play(buffer, looped)).unwrap_or(false)
    }
    fn stop(&self, buffer: u32) {
        MIXER.with(|m| m.stop(buffer));
    }
    fn levels(&self, buffer: u32, gain: i8, pan: i8) {
        levels(buffer, gain as u32, pan as u32);
    }
    fn focused(&self, buffer: u32, start: Option<bool>, levels: Option<(i8, i8)>) -> bool {
        // SAFETY: the power function takes two scalar floats.
        MIXER
            .with(|m| m.focused(buffer, start, levels, |db| unsafe { powf(10.0, db) }))
            .unwrap_or(false)
    }
    fn cursor(&self, buffer: u32) -> Option<u32> {
        MIXER.with(|m| m.cursor(buffer, sdl::clock)).flatten()
    }
    fn effects(&self, value: i32) {
        if !wide() {
            effects(value);
        }
    }
    fn speaker(&self, buffer: u32) {
        if !wide() {
            MIXER.with(|m| m.speaker(buffer));
        }
    }
}

#[cfg(not(feature = "module-tests"))]
fn wide() -> bool {
    crate::render_ffi::wide::running()
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_audio_mix_settings(percent: i32, limiter: i32) {
    SPEECH.store(percent.clamp(0, 200), Relaxed);
    LIMIT.store(limiter != 0, Relaxed);
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_ui_sound(samples: *const u8, length: u32) -> i32 {
    if samples.is_null() || !(1..=6000).contains(&length) || !open() {
        return -1;
    }
    // SAFETY: the audio fixture supplies a sample for this call only.
    let data = unsafe { core::slice::from_raw_parts(samples, length as usize) };
    queue_click(|filter| Click::convert(data, filter))
}

// Neither opening the device nor touching the voice queue happens
// under a bank borrow. The callback sees only owned output frames.
fn queue_click(convert: impl FnOnce(&crate::mixer::Filter<4>) -> Option<Click>) -> i32 {
    let Some(filter) = MIXER.with(|m| m.menu_filter()) else {
        return -1;
    };
    let Some(click) = convert(&filter) else {
        return -1;
    };
    MIXER.with(|m| m.queue(click)).unwrap_or(-1)
}

#[cfg(not(feature = "module-tests"))]
fn menu_effect(id: u32, length: &mut u32) -> i32 {
    if !open() {
        return -1;
    }
    queue_click(|filter| {
        crate::sound_bank_ffi::sample(id, |pcm| {
            *length = pcm.len() as u32;
            Click::convert(pcm, filter)
        })?
    })
}

#[cfg(feature = "module-tests")]
fn menu_effect(id: u32, length: &mut u32) -> i32 {
    // SAFETY: the fixture invokes fc_ui_sound synchronously.
    unsafe { fc_menu_effect(id, length) }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_play_menu_sound(id: u32) -> i32 {
    let old = MENU.swap(-1, Relaxed);
    if old >= 0 {
        MIXER.with(|m| m.close_click(old));
    }
    if id == 0 {
        return 1;
    }
    if !(154..=162).contains(&id) {
        return 0;
    }
    if MUTED.load(Relaxed) {
        return 1;
    }
    let mut length = 0;
    let stream = menu_effect(id, &mut length);
    MENU.store(stream, Relaxed);
    crate::log!(
        "[audio] UI resource={} frames={} stream={}",
        id,
        length,
        stream
    );
    (stream >= 0).into()
}
#[cfg(feature = "module-tests")]
pub(crate) fn feedback() {
    unsafe extern "C" {
        fn fc_test_panel_click();
    }
    // SAFETY: the isolated UI fixture counts these without a live mixer.
    unsafe { fc_test_panel_click() }
}
#[cfg(not(feature = "module-tests"))]
pub(crate) fn watching() -> bool {
    crate::viewer::session::watching()
}
#[cfg(feature = "module-tests")]
pub(crate) fn watching() -> bool {
    // SAFETY: the game thread owns replay state.
    unsafe { fc_watching() != 0 }
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_panel_click() {
    // A suspended replay must never enqueue a delayed click.
    if !watching() {
        fc_play_menu_sound(154);
    }
}
pub(crate) fn begin_movie(rate: i32) -> Option<f64> {
    let mut period = 0.0;
    // SAFETY: the game thread starts a movie on a live device. The host
    // writes the period synchronously on the successful open.
    (rate > 0 && open() && unsafe { fc_audio_begin_movie(rate, &mut period) } != 0)
        .then_some(period)
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_audio_shutdown() {
    device::close();
    OPEN.store(-1, Relaxed);
    MIXER.with(Mixer::shutdown);
    MENU.store(-1, Relaxed);
    // SAFETY: the game thread is the only publisher and the callback has
    // exited. A later open creates a fresh lock before starting SDL again.
    unsafe { MIXER.close() };
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_audio_instrument() {
    MEASURE.store(true, Relaxed);
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_audio_mark(point: *const c_char, tick: u32, visit: u32) {
    if !MEASURE.load(Relaxed) {
        return;
    }
    // SAFETY: the caller passes a static nul-terminated diagnostic name.
    let point = unsafe { CStr::from_ptr(point) }.to_str().unwrap_or("?");
    let counts = MIXER.with(|m| m.counts());
    let [fx, music, voice, other] = counts.as_ref().map_or([0; 4], |c| c.groups);
    let [fx_db, music_db, voice_db] = counts.map_or([-10001; 3], |c| c.maxima);
    let stats = device::stats();
    crate::log!(
        "mix point={} visit={} tick={} ms={} pcm={} fx={} music={} voice={} other={} fx_db100={} music_db100={} voice_db100={} gap_ms={} late={}",
        point,
        visit,
        tick,
        sdl::ticks() as u32,
        stats.frames,
        fx,
        music,
        voice,
        other,
        fx_db,
        music_db,
        voice_db,
        stats.longest_ms,
        stats.late_callbacks
    );
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_audio_snapshot() {
    let c = MIXER.with(|m| m.counts()).unwrap_or_default();
    crate::console::fragment(format_args!(
        "buffers={} voices={} audio_bytes={} streams={} ",
        c.buffers, c.active, c.bytes, c.streams
    ));
}
#[cfg(feature = "module-tests")]
#[path = "module_tests/mixer.rs"]
mod probes;

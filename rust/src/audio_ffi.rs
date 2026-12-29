//! The game thread owns the scene. The device sees only PCM handles,
//! signed levels and synchronous uploads. No game pointer survives a call.
use crate::{
    audio::{Audio, Bus, Mix},
    exclusive::State,
    geometry::Vec3,
    pool_ffi,
    records::{Records, enter},
    stream::Device,
    stream_ffi::STREAM,
};

#[cfg(not(feature = "module-tests"))]
use crate::mixer_ffi::Desktop;
#[cfg(feature = "module-tests")]
use crate::module_tests::audio::Desktop;

static SCENE: State<Audio> = State::new(Audio::new());

pub(crate) fn bus(r: Records<'_>) -> Bus<'_, Desktop> {
    Bus {
        scene: &SCENE,
        mix: Mix {
            r,
            mixer: &Desktop,
            stream: &STREAM,
        },
    }
}
fn records<T>(op: impl for<'a> FnOnce(Records<'a>) -> T) -> T {
    // SAFETY: the game thread owns the directory through device shutdown.
    unsafe { enter(op) }
}
fn with<T>(op: impl FnOnce(&mut Audio, &Mix<'_, Desktop>) -> T) -> T {
    records(|r| bus(r).with(op))
}

fn release(catalogues: [u32; 2]) {
    for item in catalogues {
        if item != 0 {
            pool_ffi::release(item);
        }
    }
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_game_audio_begin"))]
pub(crate) extern "C" fn begin() {
    end();
    with(|a, cx| a.begin(cx.mixer));
}
#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_game_audio_end"))]
pub(crate) extern "C" fn end() {
    release(with(|a, cx| a.end(cx)));
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_effects_volume() -> i32 {
    with(|a, _| i32::from(a.effects()))
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_set_effects_volume(value: i32) {
    with(|a, cx| a.set_effects(cx.mixer, value));
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_set_music_volume(value: i32) {
    with(|a, cx| a.set_music(cx.mixer, value));
}
pub(crate) fn set_movie_volume(value: i32) {
    with(|a, _| a.set_movie(value));
}
#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_music_volume"))]
pub(crate) extern "C" fn fc_music_volume() -> i32 {
    records(|r| bus(r).music_volume())
}
#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_movie_volume"))]
pub(crate) extern "C" fn movie_volume() -> i32 {
    records(|r| bus(r).movie_volume())
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_sound_event"))]
pub(crate) extern "C" fn event(code: u32, actor: u32) {
    with(|a, cx| a.event(cx, code, actor));
}
#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_sound_point"))]
pub(crate) extern "C" fn point(code: u32, x: u32, z: u32) {
    with(|a, cx| a.point(cx, code, [x as i32, z as i32]));
}
#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_sound_loop"))]
pub(crate) extern "C" fn sound_loop(command: u32, actor: u32) {
    with(|a, cx| a.sound_loop(cx, command, actor));
}
#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_follow_sound"))]
pub(crate) extern "C" fn follow(code: u32, actor: u32) {
    with(|a, cx| a.follow(cx, code, actor));
}
#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_repeat_sound"))]
pub(crate) extern "C" fn repeat(actor: u32, code: u32) {
    with(|a, cx| a.repeat(cx, actor, code));
}
#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_add_actor_sound"))]
pub(crate) extern "C" fn add(code: u32, owner: u32, x: u32, z: u32) -> i32 {
    with(|a, _| a.add_source(code, owner, [x as i32, z as i32]))
}
#[cfg_attr(
    feature = "module-tests",
    unsafe(export_name = "real_move_actor_sound")
)]
pub(crate) extern "C" fn move_source(index: i32, x: u32, z: u32) {
    with(|a, _| a.move_source(index, [x as i32, z as i32]));
}
#[cfg_attr(
    feature = "module-tests",
    unsafe(export_name = "real_stop_actor_sound")
)]
pub(crate) extern "C" fn stop(index: i32) {
    with(|a, cx| a.stop_source(cx.mixer, index));
}
#[cfg_attr(
    feature = "module-tests",
    unsafe(export_name = "real_actor_sound_priority")
)]
pub(crate) extern "C" fn priority(index: i32) -> i32 {
    with(|a, _| a.audible(index).into())
}
#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_clear_sound"))]
pub(crate) extern "C" fn clear() {
    with(|a, cx| a.clear(cx));
}
#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_reset_samples"))]
pub(crate) extern "C" fn reset() {
    release(with(|a, cx| a.reset_samples(cx.mixer)));
}
#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_enable_sound"))]
pub(crate) extern "C" fn enable(enabled: i32) {
    records(|r| bus(r).enable(enabled != 0));
}
#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_audio_resource"))]
pub(crate) extern "C" fn resource(item: u32) {
    if with(|a, cx| a.release_resource(cx, item)) {
        pool_ffi::release(item);
    }
}
#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_audio_tick"))]
pub(crate) extern "C" fn tick(listeners: u32) {
    records(|r| bus(r).tick(listeners));
}
#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_speech_active"))]
pub(crate) extern "C" fn speech_active() -> i32 {
    with(|a, _| a.speech_active().into())
}
pub(crate) fn listener(slot: u32, position: Vec3, heading: u32) {
    with(|a, _| a.listener(slot, position, heading));
}

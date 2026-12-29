//! Keep caller histories independent of the mixer. These traps are linked
//! by portable fixtures only. Production sound stays on the game thread.
use crate::{
    audio::Mixer,
    geometry::Vec3,
    records::{Records, enter},
    stream::Device,
    stream_ffi::STREAM,
};
use core::ffi::c_void;
unsafe extern "C" {
    fn fc_audio_now() -> u32;
    fn fc_movie_volume() -> i32;
    fn fc_music_volume() -> i32;
    fn fc_music_queued() -> u32;
    fn fc_music_start() -> i32;
    fn fc_bind_speech(key: u32, actor: u32);
    fn fc_speech_stop();
    fn fc_speech_load(key: u32, bytes: u32, data: *const c_void) -> i32;
    fn fc_speech_start() -> i32;
}

pub(crate) struct Audio<'a>(pub Records<'a>);

// SAFETY: all calls run on the game thread with the audio session live.
// The stream owner releases its state before calling the device, which
// can synchronously acknowledge a packet or release a voice.
impl Device for Audio<'_> {
    fn now(&self) -> u32 {
        unsafe { fc_audio_now() }
    }
    fn movie_volume(&self) -> i32 {
        unsafe { fc_movie_volume() }
    }
    fn music_volume(&self) -> i32 {
        unsafe { fc_music_volume() }
    }
    fn queued(&self) -> u32 {
        unsafe { fc_music_queued() }
    }
    fn music_start(&self) -> bool {
        unsafe { fc_music_start() != 0 }
    }
    fn bind(&self, key: u32, actor: u32) {
        unsafe { fc_bind_speech(key, actor) }
    }
    fn stop(&self) {
        unsafe { fc_speech_stop() }
    }
    fn play(&self, key: u32, bytes: u32, data: u32) {
        // The game thread owns the resident speech resource throughout
        // the synchronous upload, including a failed upload.
        let source = self.0.audio_bytes(data, bytes);
        unsafe {
            fc_speech_load(key, bytes, source.cast());
            fc_speech_start();
        }
    }
}

#[unsafe(no_mangle)]
extern "C" fn fc_stream_watch() {
    unsafe { enter(|r| STREAM.watch(r, &Audio(r))) };
}
#[unsafe(no_mangle)]
extern "C" fn fc_stream_release_speech() {
    STREAM.with(|s| s.release_speech());
}

unsafe extern "C" {
    fn fc_sound_event(event: u32, actor: u32);
    fn fc_sound_loop(event: u32, actor: u32);
    fn fc_sound_point(sound: u32, x: u32, z: u32);
    fn fc_follow_sound(event: u32, actor: u32);
    fn fc_repeat_sound(owner: u32, event: u32);
    fn fc_add_actor_sound(event: u32, owner: u32, x: u32, z: u32) -> i32;
    fn fc_move_actor_sound(index: i32, x: u32, z: u32);
    fn fc_stop_actor_sound(index: i32);
    fn fc_actor_sound_priority(voice: i32) -> i32;
    fn fc_set_listener(slot: u32, position: *const u32, heading: u32);
    fn fc_clear_sound();
    fn fc_enable_sound(enabled: i32);
    fn fc_audio_tick(listeners: u32);
    fn fc_audio_resource(item: u32);
    fn fc_reset_samples();
    fn fc_speech_active() -> i32;
}
// SAFETY: fixture callbacks consume the copied values synchronously.
pub(crate) extern "C" fn event(event: u32, actor: u32) {
    unsafe { fc_sound_event(event, actor) }
}
pub(crate) fn sound_loop(event: u32, actor: u32) {
    unsafe { fc_sound_loop(event, actor) }
}
pub(crate) fn point(sound: u32, x: u32, z: u32) {
    unsafe { fc_sound_point(sound, x, z) }
}
pub(crate) fn follow(event: u32, actor: u32) {
    unsafe { fc_follow_sound(event, actor) }
}
pub(crate) fn repeat(owner: u32, event: u32) {
    unsafe { fc_repeat_sound(owner, event) }
}
pub(crate) fn add(event: u32, owner: u32, x: u32, z: u32) -> i32 {
    unsafe { fc_add_actor_sound(event, owner, x, z) }
}
pub(crate) fn move_source(index: i32, x: u32, z: u32) {
    unsafe { fc_move_actor_sound(index, x, z) }
}
pub(crate) fn stop(index: i32) {
    unsafe { fc_stop_actor_sound(index) }
}
pub(crate) fn priority(voice: i32) -> i32 {
    unsafe { fc_actor_sound_priority(voice) }
}
pub(crate) fn listener(slot: u32, position: Vec3, heading: u32) {
    unsafe { fc_set_listener(slot, position.as_ptr().cast(), heading) }
}
pub(crate) fn clear() {
    unsafe { fc_clear_sound() }
}
pub(crate) fn enable(enabled: i32) {
    unsafe { fc_enable_sound(enabled) }
}
pub(crate) fn tick(listeners: u32) {
    unsafe { fc_audio_tick(listeners) }
}
pub(crate) fn resource(item: u32) {
    unsafe { fc_audio_resource(item) }
}
pub(crate) fn reset() {
    unsafe { fc_reset_samples() }
}
pub(crate) fn speech_active() -> i32 {
    unsafe { fc_speech_active() }
}

#[unsafe(no_mangle)]
unsafe extern "C" fn real_set_listener(slot: u32, position: *const i32, heading: u32) {
    // SAFETY: the fixture supplies three initialized words for the call.
    crate::audio_ffi::listener(
        slot,
        unsafe { position.cast::<Vec3>().read_unaligned() },
        heading,
    );
}

// The scene caller supplies its own deterministic PCM sink.
unsafe extern "C" {
    fn fc_mixer_open() -> i32;
    fn fc_pcm_create(bytes: u32, channels: u32, bits: u32, rate: u32) -> u32;
    fn fc_pcm_duplicate(buffer: u32) -> u32;
    fn fc_pcm_release(buffer: u32);
    fn fc_pcm_upload(
        buffer: u32,
        offset: u32,
        samples: *const core::ffi::c_void,
        bytes: u32,
    ) -> i32;
    fn fc_pcm_rewind(buffer: u32) -> i32;
    fn fc_pcm_play(buffer: u32, looped: i32) -> i32;
    fn fc_pcm_stop(buffer: u32);
    fn fc_pcm_levels(buffer: u32, gain: u32, pan: u32) -> i32;
    fn fc_pcm_cursor(buffer: u32, position: *mut u32) -> i32;
    fn fc_session_effects(value: i32);
    fn fc_session_speech_buffer(buffer: u32);
}

pub(crate) struct Desktop;

// SAFETY: the host synchronizes mixer state with its callback thread.
// Each function accepts scalar handles, copies any input before returning,
// and cannot call back into gameplay.
impl Mixer for Desktop {
    fn open(&self) -> bool {
        unsafe { fc_mixer_open() != 0 }
    }
    fn create(&self, bytes: u32, channels: u32, bits: u32, rate: u32) -> u32 {
        unsafe { fc_pcm_create(bytes, channels, bits, rate) }
    }
    fn duplicate(&self, buffer: u32) -> u32 {
        unsafe { fc_pcm_duplicate(buffer) }
    }
    fn release(&self, buffer: u32) {
        unsafe { fc_pcm_release(buffer) }
    }
    fn upload(&self, r: Records<'_>, buffer: u32, offset: u32, source: u32, bytes: u32) -> bool {
        let samples = r.audio_bytes(source, bytes);
        unsafe { fc_pcm_upload(buffer, offset, samples.cast(), bytes) != 0 }
    }
    fn rewind(&self, buffer: u32) {
        unsafe { fc_pcm_rewind(buffer) };
    }
    fn play(&self, buffer: u32, looped: bool) -> bool {
        unsafe { fc_pcm_play(buffer, looped.into()) != 0 }
    }
    fn stop(&self, buffer: u32) {
        unsafe { fc_pcm_stop(buffer) }
    }
    fn levels(&self, buffer: u32, gain: i8, pan: i8) {
        unsafe { fc_pcm_levels(buffer, gain as u32, pan as u32) };
    }
    fn cursor(&self, buffer: u32) -> Option<u32> {
        let mut position = 0;
        (unsafe { fc_pcm_cursor(buffer, &mut position) } != 0).then_some(position)
    }
    fn effects(&self, value: i32) {
        unsafe { fc_session_effects(value) }
    }
    fn speaker(&self, buffer: u32) {
        unsafe { fc_session_speech_buffer(buffer) }
    }
}

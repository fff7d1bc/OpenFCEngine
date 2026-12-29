//! Real mixer operations for the silent SDL driver and desktop fixtures.
//! The portable gameplay caller uses its own PCM sink instead.
use super::*;

#[unsafe(no_mangle)]
extern "C" fn real_mixer_open() -> i32 {
    open().into()
}
#[unsafe(no_mangle)]
extern "C" fn real_pcm_create(bytes: u32, channels: u32, bits: u32, rate: u32) -> u32 {
    create(bytes, channels, bits, rate)
}
#[unsafe(no_mangle)]
extern "C" fn real_pcm_duplicate(id: u32) -> u32 {
    MIXER.with(|m| m.duplicate(id)).unwrap_or(0)
}
#[unsafe(no_mangle)]
unsafe extern "C" fn real_pcm_upload(id: u32, offset: u32, samples: *const u8, bytes: u32) -> i32 {
    if samples.is_null() {
        return 0;
    }
    // SAFETY: the fixture provides a readable range for this call.
    let data = unsafe { core::slice::from_raw_parts(samples, bytes as usize) };
    MIXER
        .with(|m| m.upload(id, offset, data))
        .unwrap_or(false)
        .into()
}
#[unsafe(no_mangle)]
extern "C" fn real_pcm_play(id: u32, looped: i32) -> i32 {
    MIXER
        .with(|m| m.play(id, looped != 0))
        .unwrap_or(false)
        .into()
}
#[unsafe(no_mangle)]
extern "C" fn real_pcm_levels(id: u32, gain: u32, pan: u32) -> i32 {
    levels(id, gain, pan).into()
}
#[unsafe(no_mangle)]
extern "C" fn real_pcm_release(id: u32) {
    MIXER.with(|m| m.release(id));
}
#[unsafe(no_mangle)]
extern "C" fn real_pcm_rewind(id: u32) -> i32 {
    MIXER.with(|m| m.rewind(id)).unwrap_or(false).into()
}
#[unsafe(no_mangle)]
extern "C" fn real_pcm_stop(id: u32) {
    MIXER.with(|m| m.stop(id));
}
#[unsafe(no_mangle)]
unsafe extern "C" fn real_pcm_cursor(id: u32, out: *mut u32) -> i32 {
    if out.is_null() {
        return 0;
    }
    let Some(value) = MIXER.with(|m| m.cursor(id, sdl::clock)).flatten() else {
        return 0;
    };
    // SAFETY: out denotes one writable word in the fixture.
    unsafe { out.write(value) };
    1
}
#[unsafe(no_mangle)]
extern "C" fn real_effects_level(value: i32) {
    effects(value);
}
#[unsafe(no_mangle)]
extern "C" fn real_speech_buffer(id: u32) {
    MIXER.with(|m| m.speaker(id));
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_mix_slots() -> u32 {
    MIXER
        .with(|m| {
            let c = m.counts();
            c.buffers + (c.streams << 16)
        })
        .unwrap_or(0)
}

#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_audio_pack(input: *const f32, output: *mut i16, n: i32, reset: i32) {
    let n = n as usize;
    assert!((1..=BLOCK).contains(&n));
    // SAFETY: the synthetic callback provides n non-overlapping stereo frames.
    let frames = unsafe { core::slice::from_raw_parts(input.cast::<[f32; 2]>(), n) };
    let pcm = unsafe { core::slice::from_raw_parts_mut(output.cast::<[i16; 2]>(), n) };
    OUTPUT
        .try_with(|o| o.limiter.pack(frames, pcm, LIMIT.load(Relaxed), reset != 0))
        .unwrap();
}

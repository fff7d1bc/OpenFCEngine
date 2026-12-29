//! The SDL worker owns one byte buffer. Sound and display callers receive
//! scalar observations, or a packet retained until its acknowledgement.
use crate::{
    pool::Route,
    pool_ffi,
    records::Records,
    stream::{
        Buffers, Session,
        reader::{CAPACITY, STRIDE},
    },
};

#[cfg(not(feature = "module-tests"))]
pub(crate) mod loading;
pub(crate) mod reader;
#[cfg(not(feature = "module-tests"))]
pub(crate) mod worker;
#[cfg(feature = "module-tests")]
pub(crate) use reader::module_tests::worker;
const VOICE_BYTES: u32 = 0x25b42;
use crate::stream::portrait::IMAGE_BYTES;
pub(crate) static STREAM: Session = Session::new();

#[cfg(not(feature = "module-tests"))]
use crate::audio_ffi::bus as device;
#[cfg(feature = "module-tests")]
use crate::module_tests::audio::Audio as device;

#[cfg(feature = "module-tests")]
fn records<T>(op: impl for<'a> FnOnce(Records<'a>) -> T) -> T {
    // SAFETY: the session keeps the directory live until device shutdown.
    unsafe { crate::records::enter(op) }
}

pub(crate) fn colours(r: Records<'_>) {
    STREAM.with(|s| s.colours(r));
}
pub(crate) fn open(r: Records<'_>, archive: u32) {
    let speech = pool_ffi::allocate(VOICE_BYTES, Route::Low);
    let image = pool_ffi::allocate(IMAGE_BYTES, Route::Low);
    let pool = pool_ffi::allocate(CAPACITY as u32 * STRIDE, Route::Low);
    reader::close();
    let nodes = pool_ffi::create(640, 8, Route::Low);
    STREAM.with(|s| {
        s.open(
            r,
            pool,
            Buffers {
                speech,
                image,
                nodes,
            },
            archive,
        )
    });
    reader::shared();
}

pub(crate) fn close(r: Records<'_>) {
    interrupt(r);
    reader::close();
    let buffers = STREAM.with(|s| s.close());
    if buffers.nodes != 0 {
        pool_ffi::release(buffers.nodes);
    }
    pool_ffi::release(buffers.speech);
    pool_ffi::release(buffers.image);
}

pub(crate) fn progress() -> u32 {
    STREAM.with(|s| s.progress())
}
pub(crate) fn packet(r: Records<'_>, owner: u32, packet: u32) {
    STREAM.packet(r, &device(r), owner, packet);
}
pub(crate) fn media(kind: u32) -> u32 {
    STREAM.with(|s| s.media(kind))
}
pub(crate) fn finish(r: Records<'_>, resource: u32, kind: u32) {
    STREAM.finish_media(r, &device(r), resource, kind);
}
#[cfg(feature = "module-tests")]
pub(crate) fn resources() -> u32 {
    STREAM.with(|s| s.resources)
}
pub(crate) fn set_resources(table: u32) {
    STREAM.with(|s| s.resources = table);
}
pub(crate) fn service(r: Records<'_>) {
    STREAM.service(r, &device(r));
}
pub(crate) fn interrupt(r: Records<'_>) {
    STREAM.interrupt(&device(r));
}

pub(crate) fn speech(r: Records<'_>, key: u32, owner: Option<u32>, priority: bool) -> u32 {
    match owner {
        Some(actor) => STREAM.request(r, &device(r), key, actor, priority).into(),
        None if priority => STREAM.first(r, &device(r), key),
        None => STREAM.append(r, &device(r), key),
    }
}

pub(crate) fn radio_frame(r: crate::records::Records<'_>) -> u32 {
    STREAM.radio_frame(r, &device(r))
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn real_stream_radio_frame() -> u32 {
    records(radio_frame)
}
pub(crate) fn palette(r: crate::records::Records<'_>) -> u32 {
    STREAM.with(|s| s.palette(r))
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn real_stream_palette() -> u32 {
    records(palette)
}
#[cfg(feature = "module-tests")]
#[unsafe(export_name = "real_stream_image")]
extern "C" fn fc_stream_image() -> u32 {
    image()
}
pub(crate) fn image() -> u32 {
    STREAM.with(|s| s.buffers.image)
}
pub(crate) fn speech_key() -> u32 {
    STREAM.with(|s| s.key())
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn real_stream_speech_key() -> u32 {
    speech_key()
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_stream_flags() -> u8 {
    STREAM.with(|s| s.flags())
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_stream_frame_start() -> u32 {
    STREAM.with(|s| s.frame_start())
}

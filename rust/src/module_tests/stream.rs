//! An isolated game-thread reader with a controlled file and worker.
//! The caller owns the mapped block pool for all visits through close.
use crate::{
    records::enter,
    stream::reader::{Reader, Stage},
    stream_ffi::{
        self,
        reader::{self, with},
    },
};
use core::ffi::c_char;

#[repr(C)]
struct Snapshot {
    stage: u32,
    position: u32,
    ready: u32,
    busy: u8,
    stopped: u8,
    seen: u8,
    range: u8,
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_read_state() -> Snapshot {
    with(|s| Snapshot {
        stage: match s.stage {
            Stage::Shared => 0,
            Stage::Switching => 1,
            Stage::Mission => 2,
        },
        position: s.position,
        ready: s.ready(),
        busy: s.busy().into(),
        stopped: s.stopped.into(),
        seen: s.seen.into(),
        range: s.range.into(),
    })
}

#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_read_open(pool: u32, path: *const c_char) -> u32 {
    // SAFETY: the C worker fixture maps all four blocks and supplies
    // a terminated literal for the duration of this call.
    if pool != 0 {
        reader::close();
        with(|s| *s = unsafe { enter(|r| Reader::open(r, pool)) });
    }
    let length = reader::open(unsafe { core::ffi::CStr::from_ptr(path) });
    with(|s| {
        if pool != 0 {
            s.length = length;
        } else {
            s.switch(length);
        }
    });
    length
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_read_close() {
    reader::close();
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_read_seek(position: u32, resource: u32, base: u32) {
    with(|s| {
        s.position = position;
        s.resource = resource;
        s.data_base = base;
        s.seen = false;
        s.stopped = false;
    });
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_read_wait(timeout: i32) -> i32 {
    unsafe { enter(|r| reader::wait(r, timeout).into()) }
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_read_pump(deliver: i32) -> u32 {
    unsafe { enter(|r| reader::pump(r, deliver != 0)) }
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_read_return(node: u32) {
    unsafe { enter(|r| with(|s| s.advance(r, node))) };
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_read_acknowledge(packet: u32) {
    unsafe { enter(|r| with(|s| s.release(r, packet))) };
}
#[unsafe(no_mangle)]
extern "C" fn fc_test_queue_speech(key: u32, actor: u32, priority: i32) -> u32 {
    unsafe { enter(|r| stream_ffi::speech(r, key, (actor != 0).then_some(actor), priority != 0)) }
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_radio_index(elapsed: u32) -> i32 {
    crate::stream::portrait::radio_index(elapsed)
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_prepare_media(pool: u32, archive: u32, table: u32, speech: u32, image: u32) {
    let buffers = crate::stream::Buffers {
        speech,
        image,
        nodes: 0,
    };
    unsafe {
        enter(|r| {
            stream_ffi::STREAM.with(|s| {
                s.open(r, pool, buffers, archive);
                s.resources = table;
            })
        })
    };
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_service_speech() {
    unsafe { enter(stream_ffi::service) };
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_supply_media(kind: u32) {
    let resource = stream_ffi::media(kind);
    unsafe { enter(|r| stream_ffi::finish(r, resource, kind)) };
}

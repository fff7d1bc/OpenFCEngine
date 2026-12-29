//! Only the game thread collects completed bytes into arena records or
//! changes the live file. The worker lends it one completed prefix.
use super::{STREAM, worker};
#[cfg(not(feature = "module-tests"))]
use crate::game_files_ffi::archive;
#[cfg(feature = "module-tests")]
pub(crate) mod module_tests;
use crate::{
    catalogue::archive::Block,
    records::Records,
    stream::{
        MAX_PATH,
        reader::{CAPACITY, CHUNK, Reader},
    },
};
use core::ffi::CStr;
#[cfg(feature = "module-tests")]
use module_tests as archive;

#[cfg(feature = "module-tests")]
unsafe extern "C" {
    fn fc_load_limit(ready: u32) -> u32;
    fn fc_load_taken(delivered: u32);
}

pub(super) const BATCH: usize = CAPACITY * CHUNK as usize;

pub(crate) fn with<T>(operation: impl FnOnce(&mut Reader) -> T) -> T {
    STREAM.with(|s| operation(&mut s.reader))
}

fn drain() {
    // Begin-close blocks new requests. The existing worker keeps
    // both the file and its destination until the blocking drain returns.
    archive::begin_close();
    if with(|reader| reader.busy()) {
        assert!(worker::finish(-1, |_| {}), "blocking archive drain failed");
        with(Reader::discard);
    }
    archive::close();
}

pub(crate) fn close() {
    drain();
    with(|reader| *reader = Reader::closed());
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_reader_stop"))]
pub(crate) extern "C" fn stop() {
    close();
    worker::stop();
}

pub(crate) fn open(path: &CStr) -> u32 {
    if with(|reader| reader.busy()) {
        drain();
    }
    archive::open(path)
}

pub(super) fn shared() {
    let mut buffer = [0; MAX_PATH];
    let path = crate::config::Directory::Missions
        .path(c"GlblData", &mut buffer)
        .unwrap_or(c"");
    let length = open(path);
    with(|reader| reader.length = length);
}

fn submit(r: Records<'_>) {
    if with(|reader| reader.busy() || reader.stopped) {
        return;
    }
    if !archive::ready() {
        return;
    }
    if let Some(request) = with(|reader| reader.submit(r)) {
        worker::submit(request.offset, request.bytes);
    }
}

pub(crate) fn wait(r: Records<'_>, timeout: i32) -> bool {
    if !with(|reader| reader.busy()) {
        return true;
    }
    if !worker::finish(timeout, |bytes| with(|reader| reader.complete(r, bytes))) {
        return false;
    }
    submit(r);
    true
}

pub(crate) fn pump(r: Records<'_>, deliver: bool) -> u32 {
    if deliver {
        wait(r, 0);
    }
    with(|reader| reader.replenish(r));
    submit(r);
    if deliver {
        // SAFETY: replay observes a numeric frontier. A zero limit keeps
        // completed blocks in the original queue, including its cursor.
        let ready = with(|reader| reader.ready());
        #[cfg(not(feature = "module-tests"))]
        let limit = super::loading::limit(r, ready);
        #[cfg(feature = "module-tests")]
        let limit = unsafe { fc_load_limit(ready) };
        if limit != 0 {
            let count = with(|reader| reader.deliver(r, limit));
            if count != 0 {
                #[cfg(not(feature = "module-tests"))]
                super::loading::taken(r, count);
                #[cfg(feature = "module-tests")]
                unsafe {
                    fc_load_taken(count)
                };
            }
        }
    }
    with(|reader| reader.output())
}

/// A visit from inside the parser returns a block and can submit work,
/// but never collects a new batch or advances replay during that visit.
pub(crate) fn block(r: Records<'_>, previous: u32) -> Block {
    if previous != 0 {
        with(|reader| reader.advance(r, previous));
    }
    let id = pump(r, previous == 0);
    if id != 0 {
        STREAM.with(|s| s.delivered());
    } else if with(|reader| reader.switching()) {
        let path = STREAM.with(|s| {
            s.reset_progress();
            s.mission
        });
        let length = open(CStr::from_bytes_until_nul(&path).expect("mission path"));
        with(|reader| reader.switch(length));
    }
    Block {
        id,
        nodes: STREAM.with(|s| s.buffers.nodes),
    }
}

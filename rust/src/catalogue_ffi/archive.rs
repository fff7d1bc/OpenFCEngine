//! The parser borrows completed arena blocks by key. Media can retain
//! a block during a callback. Only the device acknowledgement releases it.
use crate::{
    catalogue::archive::{Block, Cursor, Reader},
    mission::State,
    pool::Route,
    pool_ffi::storage,
    records::Records,
    scripts_ffi, stream_ffi,
};

struct Stream<'a>(Records<'a>);
impl Reader for Stream<'_> {
    fn block(&self, previous: u32) -> Block {
        stream_ffi::reader::block(self.0, previous)
    }
    fn packet(&self, block: u32, packet: u32) {
        stream_ffi::packet(self.0, block, packet)
    }
    fn media(&self, kind: u32) -> u32 {
        stream_ffi::media(kind)
    }
    fn finish(&self, resource: u32, kind: u32) {
        stream_ffi::finish(self.0, resource, kind)
    }
    fn program(&self, r: Records<'_>, key: u32) -> u32 {
        scripts_ffi::run(r, key, 0, u32::MAX, 0)
    }
    fn allocate(&self, bytes: u32, route: Route) -> u32 {
        storage::allocate(bytes, route)
    }
}

static PARTIAL: State<Option<Cursor>> = State::new(Some(Cursor::empty()));

pub(super) fn reset() {
    PARTIAL
        .try_with(|slot| *slot = Some(Cursor::empty()))
        .expect("stream reset");
}

pub(super) fn poll(r: Records<'_>, append: impl FnMut(u32)) {
    // Message delivery during a header may re-enter the game. Keep both
    // the cursor gate and the pending catalogue queue free while it runs.
    let mut cursor = PARTIAL
        .try_with(Option::take)
        .flatten()
        .expect("nested archive poll");
    cursor.poll(r, &Stream(r), append);
    PARTIAL
        .try_with(|slot| *slot = Some(cursor))
        .expect("archive cursor");
}

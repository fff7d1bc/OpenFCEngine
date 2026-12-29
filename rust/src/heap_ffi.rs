//! The heap chooses record keys and reserves whole regions on demand.
use crate::{
    heap::{self, Heap, Mapping},
    mission::State,
    records::{Records, enter, storage},
};

struct Host;
impl Mapping for Host {
    fn reserve(&self, base: u32, length: u32) -> bool {
        storage::map(base >> 16, length)
    }
    fn release(&self, base: u32) {
        storage::unmap(base >> 16)
    }
}

static HEAP: State<Heap> = State::new(Heap::empty());

fn with_heap<R>(f: impl FnOnce(&mut Heap, Records<'_>) -> R) -> R {
    HEAP.try_with(|h| {
        // SAFETY: all allocations and releases run on the game thread.
        unsafe { enter(|r| f(h, r)) }
    })
    .expect("reentrant heap access")
}

pub(crate) fn reset() {
    HEAP.try_with(|h| *h = Heap::empty())
        .expect("reset during allocation");
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_game_allocate(bytes: u32) -> u32 {
    allocate(bytes)
}

pub(crate) fn allocate(bytes: u32) -> u32 {
    with_heap(|h, r| h.allocate(r, &Host, bytes).unwrap_or_default())
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_game_release(address: u32) {
    release(address);
}
pub(crate) fn release(address: u32) {
    with_heap(|h, r| h.release(r, &Host, address));
}

// A mission buffer starts with the requested byte count. Its callers
// receive the address of the payload, even when it is unaligned.
pub(crate) fn buffer(bytes: u32) -> u32 {
    let Some(size) = heap::prefixed(bytes) else {
        return 0;
    };
    with_heap(|h, r| {
        let Some(block) = h.allocate(r, &Host, size) else {
            return 0;
        };
        r.set_u32(block, bytes);
        block + 4
    })
}
pub(crate) fn release_buffer(address: u32) {
    if let Some(key) = address.checked_sub(4) {
        release(key);
    }
}

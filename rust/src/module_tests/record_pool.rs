//! Linked weapon fixtures exercise the same intrusive pool as the player.
use crate::{effects::RecordPool, pool::Route, pool_ffi::storage, records::enter};

#[unsafe(no_mangle)]
extern "C" fn fc_check_create_record_pool(key: u32, stride: u32, count: u32) -> i32 {
    // SAFETY: the owner supplies a writable header in the mission directory.
    unsafe {
        enter(|r| {
            RecordPool(key)
                .create(r, stride, count, |bytes| {
                    storage::allocate(bytes, Route::High)
                })
                .into()
        })
    }
}

#[unsafe(no_mangle)]
extern "C" fn fc_check_release_record_pool(key: u32) {
    // SAFETY: all users of the fixed storage have released their nodes.
    unsafe { enter(|r| RecordPool(key).release(r, storage::release)) }
}

#[unsafe(no_mangle)]
extern "C" fn fc_check_take_record(key: u32) -> u32 {
    // SAFETY: the caller holds the active mission pool.
    unsafe { enter(|r| RecordPool(key).take(r)) }
}

#[unsafe(no_mangle)]
extern "C" fn fc_check_return_record(key: u32, previous: u32, node: u32) {
    // SAFETY: the predecessor and node come from the same active list.
    unsafe { enter(|r| RecordPool(key).give_back(r, previous, node)) }
}

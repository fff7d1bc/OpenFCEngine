//! Exercise mission orders with an observer after selection. The caller
//! may also supply a stand-in for construction at a queued or timer attempt.
use crate::{
    actors::orders::spawns::{self, Selection},
    actors_ffi,
    records::enter,
};

#[unsafe(no_mangle)]
extern "C" fn fc_test_select_spawns(
    which: u32,
    key: u32,
    method: u32,
    value: u32,
    observe: extern "C" fn(u32, u32, u32, u32, u32),
) {
    let selection = match which {
        0 => Selection::Id(key),
        1 => Selection::Group(key),
        _ => unreachable!(),
    };
    // SAFETY: the fixture supplies the mission registry and synchronous observer.
    unsafe {
        enter(|r| {
            spawns::select(r, selection, method, value, |entry| {
                observe(which, key, entry, method, value);
            })
        })
    }
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_service_spawns(elapsed: u32) {
    // SAFETY: the mission fixture keeps the real constructor available.
    unsafe { enter(|r| actors_ffi::service_spawns(r, elapsed)) }
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_spawn_attempts(elapsed: u32, attempt: extern "C" fn(u32)) {
    // SAFETY: the caller keeps the registry mapped during every attempt.
    unsafe { enter(|r| spawns::service(r, elapsed, |entry| attempt(entry))) }
}

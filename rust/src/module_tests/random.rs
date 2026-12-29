//! A diagnostic sees a copy of both streams, including both cursors.
use crate::random;

#[unsafe(no_mangle)]
pub extern "C" fn fc_random_seed(seed: u32) {
    random::seed(seed);
}
#[unsafe(no_mangle)]
pub extern "C" fn fc_random_primary() -> u32 {
    random::primary()
}
#[unsafe(no_mangle)]
pub extern "C" fn fc_random_secondary() -> u32 {
    random::secondary()
}
#[unsafe(no_mangle)]
pub extern "C" fn fc_random_snapshot() -> random::Streams {
    random::snapshot()
}

// Host fixtures can advance a detached copy without disturbing a match.
mod fixture {
    use crate::random::{Draw, Ring, Streams};

    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_seed_streams(out: *mut Streams, seed: u32) {
        // SAFETY: the host supplies a writable, aligned FcRandomState.
        unsafe { out.write(Streams::from_seed(seed)) }
    }

    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_draw(stream: *mut Ring) -> Draw {
        // SAFETY: the host owns an initialized and exclusive ring for this call.
        unsafe { (*stream).draw() }
    }
}

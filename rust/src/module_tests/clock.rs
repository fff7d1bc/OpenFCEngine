//! The C precision check compares the rounded origins and tick samples
//! with independent binary64 operations. It owns each snapshot by value.
use crate::clock::Clock;

#[repr(C)]
struct Start {
    clock: Clock,
    seed: u32,
}

const _: () = {
    assert!(core::mem::size_of::<Start>() == 32);
    assert!(core::mem::offset_of!(Start, seed) == 24);
};

#[unsafe(no_mangle)]
extern "C" fn fc_clock_start(us: u64) -> Start {
    let (clock, seed) = Clock::start(us);
    Start { clock, seed }
}

#[unsafe(no_mangle)]
extern "C" fn fc_clock_seek(mut clock: Clock, us: u64, position: i32) -> Clock {
    clock.seek(us, position);
    clock
}

#[unsafe(no_mangle)]
extern "C" fn fc_play_ticks(clock: Clock, us: u64) -> u32 {
    clock.play(us)
}

#[unsafe(no_mangle)]
extern "C" fn fc_real_ticks(clock: Clock, us: u64) -> u32 {
    clock.real(us)
}

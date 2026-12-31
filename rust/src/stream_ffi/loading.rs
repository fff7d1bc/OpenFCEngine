//! Start and end the load window at the same boundaries as replay input.
//! No archive or session borrow survives a disk transfer or log write.
use crate::{
    exclusive::State,
    mission::phase::{LOADING, PHASE},
    records::Records,
    replay::Recording,
    stream::{
        loading::{Error, Loading},
        reader::CAPACITY,
    },
};

static VISIT: State<Loading> = State::new(Loading::IDLE);

fn with<R>(op: impl FnOnce(&mut Loading) -> R) -> R {
    VISIT.try_with(op).expect("nested loading observation")
}

pub(crate) fn begin(recording: Option<&Recording>) {
    with(|load| load.begin(recording));
}

pub(crate) fn finish() -> (u32, u32) {
    with(Loading::finish)
}

fn fatal(error: Error) -> ! {
    unsafe extern "C" {
        fn fc_player_fatal(format: *const core::ffi::c_char, ...) -> !;
    }
    // SAFETY: static, NUL-terminated formats. The one argument has C's
    // unsigned width. The desktop fatal handler aborts on invalid replay.
    unsafe {
        match error {
            Error::Index => fc_player_fatal(c"invalid loading ring index".as_ptr()),
            Error::Unexpected => fc_player_fatal(c"unexpected replay load batch".as_ptr()),
            Error::Stalled(at) => fc_player_fatal(c"replay load batch stalled at %u".as_ptr(), at),
            Error::Mismatch => fc_player_fatal(c"replay load batch mismatch".as_ptr()),
        }
    }
}

pub(super) fn limit(r: Records<'_>, ready: u32) -> u32 {
    if r.u32(PHASE) != LOADING {
        return CAPACITY as u32;
    }
    if crate::lan_ffi::active() {
        return crate::lan_ffi::limit(ready);
    }
    with(|load| load.limit(ready, || crate::sdl_ffi::ticks() as u32)).unwrap_or_else(|e| fatal(e))
}

pub(super) fn taken(r: Records<'_>, count: u32) {
    if r.u32(PHASE) == LOADING {
        crate::lan_ffi::taken(count);
    }
    if r.u32(PHASE) == LOADING && with(|load| load.delivered(count)).unwrap_or_else(|e| fatal(e)) {
        crate::observation_ffi::emit(b'B', format_args!("blocks={count}"));
    }
}

//! The game thread samples the host clock by value. Wait calibration
//! survives menu transitions, while each visit owns its own timeline.
use crate::mission::flow::frame;

#[cfg(not(feature = "module-tests"))]
mod pacing {
    use crate::{clock::waits::Calibration, exclusive::State, sdl_ffi};

    static WAITS: State<Calibration> = State::new(Calibration::COLD);

    fn calibration() -> Calibration {
        WAITS
            .try_with(|samples| *samples)
            .expect("clock read during calibration")
    }

    fn wait(live: bool) {
        let start = sdl_ffi::counter();
        sdl_ffi::delay(1);
        let (end, hz) = sdl_ffi::clock();
        WAITS
            .try_with(|samples| samples.observe(end.wrapping_sub(start), hz, live))
            .expect("overlapping wait samples");
    }

    pub(crate) fn frontend() {
        wait(false);
    }

    pub(crate) fn play() {
        // SAFETY: the session reports whether a live mission owns this
        // clock. A playback supplies its own time samples.
        if calibration().ready() && crate::lifecycle::paced() {
            wait(true);
        }
    }

    pub(crate) fn report_waits() {
        let c = calibration();
        crate::log!(
            "frame-wait ready={} live={} suspended={}",
            u8::from(c.ready()),
            c.live_waits,
            c.suspensions
        );
    }
}

#[cfg(not(feature = "module-tests"))]
pub(crate) use pacing::{frontend as wait_frontend, play as wait_live_frame, report_waits};

#[cfg(feature = "module-tests")]
pub(crate) fn wait_frontend() {
    unsafe extern "C" {
        fn fc_wait_frontend();
    }
    // SAFETY: the isolated event loop supplies the mock wait callback.
    unsafe { fc_wait_frontend() }
}

#[cfg(feature = "module-tests")]
pub(crate) fn wait_live_frame() {
    unsafe extern "C" {
        fn fc_wait_live_frame();
    }
    // SAFETY: the session fixture controls the host clock.
    unsafe { fc_wait_live_frame() }
}

unsafe extern "C" {
    fn fc_monotonic_us() -> u64;
}

pub(crate) struct Host;
pub(crate) type Timeline = frame::Timeline<Host>;

pub(crate) fn now() -> u64 {
    // SAFETY: this reads the platform clock by value.
    unsafe { fc_monotonic_us() }
}

impl frame::Source for Host {
    fn micros(&self) -> u64 {
        let micros = now();
        #[cfg(not(feature = "module-tests"))]
        let micros = micros.saturating_sub(crate::lan_ffi::clock_offset(micros));
        micros
    }

    fn timed_replay(&self) -> bool {
        crate::lifecycle::timed_replay()
    }

    fn map_clock(&self, live: u32) -> u32 {
        #[cfg(not(feature = "module-tests"))]
        let live = crate::lan_ffi::map_clock(live);
        #[cfg(not(feature = "module-tests"))]
        if crate::lan_ffi::failed() {
            return live;
        }
        crate::lifecycle::map_clock(live)
    }

    #[cfg(not(feature = "module-tests"))]
    fn menu_clock(&self, live: u32) -> u32 {
        let agreed = crate::lan_ffi::menu_clock(live);
        if crate::lan_ffi::failed() {
            return live;
        }
        crate::replay_ffi::menu_clock(agreed, crate::lan_ffi::active())
    }

    fn wait(&self) {
        wait_live_frame();
        #[cfg(not(feature = "module-tests"))]
        crate::lan_ffi::between_turns();
    }
}

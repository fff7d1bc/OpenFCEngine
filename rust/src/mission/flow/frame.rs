//! Both players share one visit. Only the sampled play and real times,
//! duration and frame number need to be visible to the rest of the world.
use super::{CLOCK, DELTA, FROZEN, PLAYER_COUNT, Records};
use crate::{camera::GUIDE, clock::Clock, mission::phase::SPLIT};

pub(crate) const REAL_CLOCK: u32 = 0x511e54;
pub(crate) const SERIAL: u32 = 0x511f40;
const GUIDE_SETTINGS: u32 = 284;
const MIN: u32 = 8;
const MAX: u32 = 60;

pub fn loading(r: Records<'_>) {
    r.set_u32(CLOCK, 0);
    r.set_u32(DELTA, MIN);
}

pub fn next(r: Records<'_>) {
    r.set_u32(SERIAL, r.u32(SERIAL).wrapping_add(1));
}

pub trait Source {
    fn micros(&self) -> u64;
    fn timed_replay(&self) -> bool;
    fn map_clock(&self, live: u32) -> u32;
    fn menu_clock(&self, live: u32) -> u32 {
        live
    }
    fn wait(&self);
}

/// The admission baseline follows the last published input, including a
/// replay replacement. Neither it nor the host origins outlive the visit.
pub struct Timeline<S> {
    source: S,
    clock: Clock,
    accounted: u32,
}

impl<S: Source> Timeline<S> {
    pub fn begin(source: S) -> (Self, u32) {
        let (clock, seed) = Clock::start(source.micros());
        (
            Self {
                source,
                clock,
                accounted: 0,
            },
            seed,
        )
    }

    #[cfg(all(feature = "module-tests", not(test)))]
    pub const fn detached(source: S) -> Self {
        Self {
            source,
            clock: Clock::EMPTY,
            accounted: 0,
        }
    }

    pub fn start(&mut self, r: Records<'_>) {
        r.set_u32(DELTA, MIN);
        r.set_u32(SERIAL, 0);
        self.clock.seek(self.source.micros(), 0);
        // Start one step before zero so the first frame can run immediately.
        // The host sample for the seek can replace DELTA before we read it.
        self.accounted = r.u32(DELTA).wrapping_neg();
        r.set_u32(REAL_CLOCK, 0);
        r.set_u32(CLOCK, 0);
        r.set_u8(SPLIT, (r.u32(PLAYER_COUNT) == 2).into());
    }

    pub fn pause(&mut self) {
        self.clock.pause(self.source.micros());
    }

    /// The map records its own override. Keep the two host reads distinct.
    pub fn resume_map(&mut self, r: Records<'_>) {
        self.clock.resume(self.source.micros());
        let live = self.clock.play(self.source.micros());
        self.accounted = self.source.map_clock(live);
        r.set_u32(CLOCK, self.accounted);
    }

    /// A menu opened over a held map leaves the map's pause intact.
    pub fn resume_menu(&mut self, r: Records<'_>) {
        if r.u8(FROZEN) == 0 {
            self.clock.resume(self.source.micros());
        }
        self.accounted = self
            .source
            .menu_clock(self.clock.play(self.source.micros()));
        r.set_u32(CLOCK, self.accounted);
    }

    /// The nominal step lasts eight units at 300 units per second. An early
    /// wake retries both samples and checks the replay again between them.
    pub fn measure(&mut self, r: Records<'_>) {
        let elapsed = loop {
            r.set_u32(CLOCK, self.clock.play(self.source.micros()));
            if self.source.timed_replay() {
                self.accounted = r.u32(CLOCK).wrapping_sub(MIN);
            }
            r.set_u32(REAL_CLOCK, self.clock.real(self.source.micros()));
            let delta = r.u32(CLOCK).wrapping_sub(self.accounted);
            if delta as i32 >= MIN as i32 {
                break delta;
            }
            if early(delta) {
                self.source.wait();
            }
        };
        let guide = r.u32(GUIDE);
        let steps = if guide != 0 && r.u8(guide + GUIDE_SETTINGS) != 0 {
            r.u8(guide + GUIDE_SETTINGS + 1)
        } else {
            0
        };
        let duration = if steps == 0 {
            elapsed
        } else {
            u32::from(steps) * 5
        };
        r.set_u32(DELTA, duration.min(MAX));
    }

    /// Input publication can invoke an observer. Retries consume the duration
    /// from before publication. Each material update reads the live duration.
    pub fn publish(
        &mut self,
        r: Records<'_>,
        input: impl FnOnce(),
        retries: impl FnOnce(u16),
        materials: impl FnOnce(u32),
        surfaces: impl FnOnce(u32),
    ) {
        self.accounted = r.u32(CLOCK);
        let interval = r.u32(DELTA);
        input();
        retries(interval as u16);
        materials(r.u32(DELTA));
        surfaces(r.u32(DELTA));
    }

    pub fn outro_tick(&mut self, r: Records<'_>) {
        let sample = r.u32(CLOCK);
        let elapsed = sample.wrapping_sub(self.accounted);
        self.accounted = sample;
        r.set_u32(DELTA, elapsed);
    }
}

// A sample anywhere within the current unit may still leave two *whole*
// clock units before the deadline. Wrapped negative intervals must poll.
fn early(elapsed: u32) -> bool {
    elapsed < MIN - 2
}

#[test]
fn waiting_reserves_two_whole_ticks() {
    let previous = u32::MAX - 1;
    for t in 0u32..=u16::MAX as u32 {
        let elapsed = previous.wrapping_add(t).wrapping_sub(previous);
        assert_eq!(early(elapsed), (t + 1) * 10 + 20 <= 80);
    }
    assert!(!early(0x80000000) && !early(u32::MAX));
}

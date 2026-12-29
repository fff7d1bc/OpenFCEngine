//! One mission has two time origins. A pause advances the play origin by
//! the paused interval. Real time continues from the original start.
#![forbid(unsafe_code)]
#[cfg(any(test, not(feature = "module-tests")))]
pub(crate) mod waits;
use core::mem::{align_of, offset_of, size_of};

#[repr(C)]
pub struct Clock {
    real_origin: f64,
    play_origin: f64,
    paused_at: f64,
}

const _: () = {
    assert!(size_of::<Clock>() == 24 && align_of::<Clock>() == 8);
    assert!(offset_of!(Clock, play_origin) == 8 && offset_of!(Clock, paused_at) == 16);
};

fn timestamp(us: u64) -> f64 {
    // The source counter's high word is signed. Round to binary64 before
    // subtraction, even when the host sample is above 2^53 microseconds.
    us as i64 as f64
}

const SIGNED_LIMIT: f64 = -(i64::MIN as f64);

fn ticks(origin: f64, us: u64) -> u32 {
    // Keep both products. Combining the factors changes the tick after a seek.
    let elapsed = timestamp(us) - origin;
    let scaled = (elapsed * 3.0) * (1.0 / 10000.0);
    if !(-SIGNED_LIMIT..SIGNED_LIMIT).contains(&scaled) {
        // An invalid conversion yields the low word of INT64_MIN.
        return 0;
    }
    scaled as i64 as u32
}

impl Clock {
    /// Tick fixtures can run without opening a mission.
    #[cfg(any(test, feature = "module-tests"))]
    pub const EMPTY: Self = Self {
        real_origin: 0.0,
        play_origin: 0.0,
        paused_at: 0.0,
    };
    pub fn start(us: u64) -> (Self, u32) {
        let now = timestamp(us);
        // Modulo 2^31 of the rounded counter. The highest signed inputs
        // round up to 2^63, just outside the signed conversion range.
        let seed = if now == SIGNED_LIMIT {
            0
        } else {
            (now as i64 as u32) & 0x7fff_ffff
        };
        (
            Self {
                real_origin: now,
                play_origin: now,
                paused_at: 0.0,
            },
            seed,
        )
    }

    pub fn pause(&mut self, us: u64) {
        self.paused_at = timestamp(us);
    }

    pub fn resume(&mut self, us: u64) {
        self.play_origin += timestamp(us) - self.paused_at;
    }

    pub fn seek(&mut self, us: u64, position: i32) {
        let elapsed = (f64::from(position) * 10000.0) * (1.0 / 3.0);
        self.play_origin = timestamp(us) - elapsed;
    }

    pub fn play(&self, us: u64) -> u32 {
        ticks(self.play_origin, us)
    }

    pub fn real(&self, us: u64) -> u32 {
        ticks(self.real_origin, us)
    }
}

/// Advance a fractional motion or pose clock. The stored remainder
/// is signed when loaded, even on the first update after a reset.
pub fn substeps(r: crate::records::Records<'_>, field: u32, elapsed: u32, shift: u32) -> u32 {
    let ticks = elapsed.wrapping_add(r.u8(field) as i8 as u32);
    r.set_u8(field, (ticks & ((1 << shift) - 1)) as u8);
    ((ticks as i32) >> shift) as u32
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn pre_mission_sample_uses_the_host_origin() {
        let clock = Clock::EMPTY;
        assert_eq!((clock.real(1_000_000), clock.play(1_000_000)), (300, 300));
    }

    #[test]
    fn seek_and_sample_round_at_different_boundaries() {
        let (mut clock, seed) = Clock::start(0);
        assert_eq!(seed, 0);
        clock.seek(26667, 5);
        assert_eq!(clock.play(26667), 4);
        clock.seek(26667, 9);
        assert_eq!(clock.play(26667), 9);
        clock.seek(26667, -5);
        assert_eq!(clock.play(26667), (-4i32) as u32);
        assert_eq!(clock.real(26667), 8);
    }

    #[test]
    fn resume_excludes_only_the_paused_interval() {
        let (mut clock, seed) = Clock::start(0x80000001);
        assert_eq!(seed, 1);
        clock.pause(0x80000001 + 80000);
        clock.resume(0x80000001 + 180000);
        assert_eq!(clock.play(0x80000001 + 180000), 24);
        assert_eq!(clock.real(0x80000001 + 180000), 54);
    }

    #[test]
    fn seed_uses_the_rounded_signed_timestamp() {
        assert_eq!(Clock::start((1 << 53) + 1).1, 0);
        assert_eq!(Clock::start((1 << 53) + 3).1, 4);
        assert_eq!(Clock::start(i64::MAX as u64).1, 0);
        assert_eq!(Clock::start(u64::MAX).1, 0x7fff_ffff);
        for invalid in [f64::NAN, f64::INFINITY, f64::NEG_INFINITY, f64::MAX] {
            assert_eq!(ticks(invalid, 0), 0);
        }
    }

    #[test]
    fn separate_pose_and_movement_clocks_keep_signed_remainders() {
        crate::records::fixture(0x410000, 65536, |r| {
            const M: u32 = 0x4100b6;
            const P: u32 = M + 1;
            assert_eq!(super::substeps(r, M, 13, 3), 1);
            assert_eq!(super::substeps(r, P, 13, 1), 6);
            assert_eq!((r.u8(M), r.u8(P)), (5, 1));
            assert_eq!(super::substeps(r, M, 3, 3), 1);
            assert_eq!(super::substeps(r, P, 3, 1), 2);
            assert_eq!((r.u8(M), r.u8(P)), (0, 0));
            r.set_u8(M, 0xfd);
            assert_eq!(super::substeps(r, M, 2, 3), u32::MAX);
            assert_eq!(r.u8(M), 7);
            assert_eq!(super::substeps(r, M, u32::MAX, 3), 0);
            assert_eq!(r.u8(M), 6);
        });
    }
}

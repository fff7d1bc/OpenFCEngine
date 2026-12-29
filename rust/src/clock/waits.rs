//! One host millisecond is a worthwhile wait only on clocks that can
//! deliver it reliably. Learn that in menus. The simulation owns the
//! eight-tick deadline and never waits during its last two whole ticks.
#![forbid(unsafe_code)]

const WARMUP: u8 = 32;
const MAX_WAIT_US: u64 = 3500;

#[derive(Clone, Copy, Default)]
pub struct Calibration {
    timely: u8,
    short: bool,
    pub live_waits: u32,
    pub suspensions: u32,
}

impl Calibration {
    pub const COLD: Self = Self {
        timely: 0,
        short: false,
        live_waits: 0,
        suspensions: 0,
    };

    pub fn ready(self) -> bool {
        self.timely == WARMUP
    }

    pub fn observe(&mut self, ticks: u64, frequency: u64, live: bool) {
        let duration = ticks
            .checked_mul(1_000_000)
            .filter(|&t| t != 0)
            .and_then(|t| t.checked_div(frequency));
        if live {
            self.live_waits = self.live_waits.wrapping_add(1);
            // A positive return below one microsecond may be a single
            // early wake. A second one in succession loses calibration.
            if duration == Some(0) && self.ready() && !self.short {
                self.short = true;
                return;
            }
        }
        self.short = false;
        match duration {
            Some(1..=MAX_WAIT_US) => {
                if !live {
                    self.timely = (self.timely + 1).min(WARMUP);
                }
            }
            _ => {
                self.timely = 0;
                if live {
                    self.suspensions = self.suspensions.wrapping_add(1);
                }
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn warm(c: &mut Calibration) {
        for _ in 1..WARMUP {
            c.observe(3500, 1_000_000, false);
            assert!(!c.ready());
        }
        c.observe(3500, 1_000_000, false);
        assert!(c.ready());
    }

    #[test]
    fn only_a_full_menu_warmup_can_enable_gameplay_waits() {
        let mut c = Calibration::COLD;
        for slow in [15_625, 0, 3501, 8000] {
            for _ in 0..31 {
                c.observe(1000, 1_000_000, false);
            }
            c.observe(slow, 1_000_000, false);
            assert!(!c.ready());
        }
        warm(&mut c);
        for _ in 0..1000 {
            c.observe(1000, 1_000_000, false);
        }
        for _ in 0..12 {
            c.observe(1100, 1_000_000, true);
        }
        assert!(c.ready());
        c.observe(3501, 1_000_000, true);
        assert_eq!((c.live_waits, c.suspensions), (13, 1));
        assert!(!c.ready());
        warm(&mut c);
        c.observe(0, 1_000_000, true);
        assert_eq!((c.live_waits, c.suspensions), (14, 2));
        assert!(!c.ready());
    }

    #[test]
    fn early_returns_need_a_valid_clock_and_a_calibrated_player() {
        let mut c = Calibration::COLD;
        for _ in 0..31 {
            c.observe(10_000, 10_000_000, false);
        }
        let mut unready = c;
        unready.observe(8, 10_000_000, true);
        assert!(!unready.ready() && !unready.short && unready.suspensions == 1);
        c.observe(8, 10_000_000, false);
        warm(&mut c);
        let mut menu = c;
        menu.observe(8, 10_000_000, false);
        assert!(!menu.ready() && !menu.short);
        for _ in 0..10 {
            c.observe(8, 10_000_000, true);
            assert!(c.short && c.ready());
            c.observe(10, 10_000_000, true);
            assert!(!c.short && c.ready());
        }
        c.observe(35009, 10_000_000, true);
        assert!(c.ready());
        c.observe(35010, 10_000_000, true);
        assert!(!c.ready());
        assert_eq!((c.live_waits, c.suspensions), (22, 1));

        for (ticks, hz, once) in [
            (0, 10_000_000, false),
            (8, 0, false),
            (u64::MAX, 10_000_000, false),
            (u64::MAX / 1_000_000 + 1, 10_000_000, false),
            (9, 10_000_000, true),
            (35010, 10_000_000, false),
        ] {
            warm(&mut c);
            let mut first = c;
            first.observe(ticks, hz, true);
            assert_eq!(first.ready(), once);
            c.observe(8, 10_000_000, true);
            let before = c.suspensions;
            c.observe(ticks, hz, true);
            assert!(!c.ready() && !c.short);
            assert_eq!(c.suspensions, before + 1);
        }
        warm(&mut c);
        c.observe(1, 10_000_000, true);
        c.observe(10_000, 10_000_000, false);
        assert!(c.ready() && !c.short);
    }
}

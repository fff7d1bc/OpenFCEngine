//! A tick uses the preceding target speed. Cornering changes the target
//! for the next tick, and a running timer prevents acceleration only.
use super::*;

fn step(rate: i32, elapsed: u32) -> i32 {
    rate.wrapping_mul(elapsed as i32) / 16
}

fn adjust(speed: i32, target: i32, change: i32) -> i32 {
    match speed.cmp(&target) {
        core::cmp::Ordering::Less => speed.wrapping_add(change).min(target),
        core::cmp::Ordering::Greater => speed.wrapping_sub(change).max(target).max(0),
        core::cmp::Ordering::Equal => speed,
    }
}

fn corner_factor(gap: i32, reduction: i32) -> i32 {
    // Limit braking to a quarter-turn. Both candidate arcs at the PC
    // fold point (2028) exceed this cap.
    let turn = if gap > 2028 { 4096 - gap } else { gap };
    65536 - (turn.min(1024).wrapping_mul(reduction) >> 6)
}

impl Route<'_> {
    fn timer(self, elapsed: u32) {
        let timer = self.get(TIMER);
        if timer == 0 {
            return;
        }
        let mut left = timer.abs().wrapping_sub(elapsed as i32);
        // Only overshooting restores the target. An exact expiry
        // releases the throttle with the old target still active.
        if left < 0 {
            let mut speed = self.get(LIMIT);
            if self.flags() & TURN_SPEED != 0 {
                speed = product(self.get(FACTOR) << 4, speed);
            }
            self.set(TARGET_SPEED, speed);
            left = 0;
        }
        self.set(TIMER, if timer < 0 { -left } else { left });
    }
    pub(super) fn distance(self, elapsed: u32) -> i32 {
        self.timer(elapsed);
        let speed = self.speed();
        let target = self.get(TARGET_SPEED);
        let velocity = if speed > target || (speed < target && self.get(TIMER) == 0) {
            let rate = self.get(if speed > target { DECEL } else { ACCEL });
            adjust(speed, target, step(rate, elapsed))
        } else {
            speed
        };
        self.set_speed(velocity);
        velocity.wrapping_mul(elapsed as i32)
    }
    fn enter_turn(self, flags: u32) {
        let gap = (self.get(NEXT_YAW) - self.get(START_YAW)) & 4095;
        if gap == 0 {
            return;
        }
        let base = self.get(LIMIT);
        let reduction = 4096 - self.get(FACTOR);
        if flags & QUARTER_SPEED != 0 {
            self.set(TARGET_SPEED, base >> 2);
        } else if reduction > 0 {
            self.set(TARGET_SPEED, product(corner_factor(gap, reduction), base));
        }
        self.set_flags(flags | TURN_SPEED);
    }
    pub(super) fn corner_speed(self) {
        let flags = self.flags();
        match (flags & TURN_SPEED != 0, flags & TURN != 0) {
            (false, true) => self.enter_turn(flags),
            (true, false) => {
                self.set_flags(flags & !TURN_SPEED);
                self.set(TARGET_SPEED, self.get(LIMIT));
            }
            _ => {}
        }
        let base = self.get(LIMIT);
        if self.get(TARGET_SPEED) < base >> 3 && self.get(TIMER) == 0 {
            self.set(TARGET_SPEED, base);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn every_yaw_gap_uses_the_shorter_arc_and_the_same_cap() {
        for gap in 0..4096 {
            let turn = gap.min(4096 - gap).min(1024);
            let target = product(corner_factor(gap, 2048), 100);
            assert_eq!(target, 100 * (2048 - turn) / 2048);
        }
    }
    #[test]
    fn braking_alone_clamps_negative_speed() {
        assert_eq!(step(-20, 7), -8);
        let change = step(20, 8);
        assert_eq!(change, 10);
        for (speed, target, result) in [
            (100, 75, 90),
            (80, 75, 75),
            (70, 75, 75),
            (75, 75, 75),
            (5, -10, 0),
            (-20, -5, -10),
        ] {
            assert_eq!(adjust(speed, target, change), result);
        }
    }
}

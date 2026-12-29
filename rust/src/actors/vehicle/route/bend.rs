//! Incoming and outgoing tangents determine the turn. Heading, position
//! and roll follow different curves through the same interval.
use super::*;
use crate::actors::fields;

fn fraction(distance: i32, length: i32) -> i32 {
    let factor = reciprocal((length.unsigned_abs() >> 1) as i32);
    let amount = product(factor, distance.wrapping_abs());
    if (distance > 0) != (length > 0) {
        amount.wrapping_neg()
    } else {
        amount
    }
}

fn span(current: i32, progress: i32, next: i32) -> i32 {
    (current / 2)
        .min(current.wrapping_sub(progress))
        .min(next / 2)
        .max(0)
}

// Exact half-turns steer positive. The bank retains the sign of the
// raw difference, including a negative half-turn.
fn steering(difference: i32) -> i32 {
    let gap = difference & 4095;
    if gap > 2048 { gap - 4096 } else { gap }
}

fn bank(difference: i32) -> i32 {
    let lean = if difference > 2048 {
        difference - 4096
    } else if difference < -2048 {
        difference + 4096
    } else {
        difference
    };
    -3 * lean.clamp(-2048, 2048) / 8
}

fn heading_offset(angle: i32, scale: i32, position: i32) -> i32 {
    let slope = (scale << 2).wrapping_mul(angle) >> 9;
    slope.wrapping_mul(position) >> 16
}

fn weight(gap: i32, scale: i32) -> i32 {
    let influence = product(gap, scale << 10) >> 2;
    influence.wrapping_mul(influence) >> 12
}

impl Route<'_> {
    pub(super) fn set_yaw(self) {
        let next = self.get(NEXT_YAW);
        self.set(START_YAW, next);
        self.set(YAW, next);
    }
    pub(super) fn set_pitch(self) {
        let next = self.get(NEXT_PITCH);
        self.set(START_PITCH, next);
        self.set(PITCH, next);
    }
    pub(super) fn clear_bank(self) {
        self.set(BANK, 0);
        self.set(LEAN, 0);
    }
    pub(super) fn yaw_vector(self) {
        let (x, z) = sincos(self.r, self.get(YAW) as u16);
        self.r.set_u32(self.base + HEADING, x as u32);
        self.r.set_u32(self.base + HEADING + 8, z as u32);
    }
    pub(super) fn pitch_vector(self) {
        let (_, cosine) = sincos(self.r, self.get(PITCH) as u16);
        self.r.set_u32(self.base + HEADING + 4, cosine as u32);
    }
    pub(super) fn initial_facing(self) {
        let [x, y, z] = vector(self.r, self.actor.key() + DIRECTION);
        self.set(NEXT_YAW, (heading(self.r, z, x) >> 12) & 4095);
        self.set_yaw();
        self.yaw_vector();
        // Spawn uses one's complement and the tangent's Y. Later turns
        // use negation and reconstruct Y from the pitch table.
        let angle = heading(self.r, distance2(x, z), y) >> 12;
        self.set(NEXT_PITCH, !angle & 4095);
        self.set_pitch();
        self.r.set_u32(self.base + HEADING + 4, y as u32);
    }
    pub(super) fn next_facing(self) {
        let flags = self.flags();
        let [x, y, z] = vector(self.r, self.base + NEXT_VECTOR);
        if !self.reversing() {
            if flags & LOCK_YAW == 0 && self.get(YAW) != self.get(NEXT_YAW) {
                self.set(YAW, self.get(NEXT_YAW));
            }
            self.set(NEXT_YAW, (heading(self.r, z, x) >> 12) & 4095);
        }
        let angle = heading(self.r, distance2(x, z), y) >> 12;
        self.set(NEXT_PITCH, -angle & 4095);
        self.set_flags(flags & !TURN);
        if flags & ENABLE_BANK != 0 {
            self.clear_bank();
        }
    }
    pub(super) fn prepare_turn(self) {
        let flags = self.flags();
        if flags & SNAP != 0 {
            return;
        }
        if self.reversing() {
            self.set(YAW_CHANGE, 0);
            self.set(PITCH_CHANGE, 0);
            return;
        }
        let raw = self.get(NEXT_YAW) - self.get(START_YAW);
        let yaw = steering(raw);
        let pitch = if flags & LOCK_PITCH == 0 {
            steering(self.get(NEXT_PITCH) - self.get(START_PITCH))
        } else {
            0
        };
        self.set(YAW_CHANGE, yaw);
        self.set(PITCH_CHANGE, pitch);
        if pitch == 0 && yaw == 0 {
            return;
        }
        let extent = span(
            self.get(LENGTH),
            self.progress() >> 8,
            self.get(NEXT_LENGTH),
        );
        self.set(EXTENT, extent);
        self.set(
            TURN_SCALE,
            if extent == 0 {
                32767
            } else {
                reciprocal(extent << 7) >> 10
            },
        );
        if yaw != 0 && flags & ENABLE_BANK != 0 {
            let ratio = fraction(self.speed(), self.get(LIMIT)).min(65536);
            self.set(LEAN, product(ratio, bank(raw) << 16) >> 16);
        }
        let incoming = fraction(extent << 8, self.get(LENGTH) << 8);
        let outgoing = fraction(extent << 8, self.get(NEXT_LENGTH) << 8);
        for axis in [0, 2, 4] {
            let end = product(self.get(NEXT_DELTA + axis) << 8, outgoing);
            let start = product(self.get(DELTA + axis) << 8, incoming);
            self.set(BLEND + axis, end.wrapping_sub(start) >> 10);
        }
        self.set_flags((self.flags() & !DEPART) | APPROACH);
    }

    /// The junction is distance zero. A negative distance approaches
    /// the junction and a positive distance leaves it.
    pub fn sample(self, distance: i32) {
        #[cfg(all(feature = "module-tests", not(test)))]
        if let Some(corner) = hooks().corner {
            corner(self.base, self.actor.key());
        }
        let extent = self.get(EXTENT) << 8;
        let gap = extent.wrapping_sub(distance.wrapping_abs());
        let position = extent.wrapping_add(distance);
        if self.get(LEAN) != 0 && self.flags() & TURN != 0 {
            let amount = product(fraction(gap, extent), self.get(LEAN) << 16) >> 16;
            self.set(BANK, amount & 4095);
        }
        let yaw = self.get(YAW_CHANGE);
        let scale = self.get(TURN_SCALE);
        if yaw != 0 {
            // Yaw lock leaves the three position corrections active.
            if self.flags() & LOCK_YAW == 0 {
                let offset = heading_offset(yaw, scale, position);
                self.set(YAW, (self.get(START_YAW) + offset) & 4095);
            }
            let influence = weight(gap, scale);
            for axis in 0..3 {
                let correction = product(influence, self.get(BLEND + 2 * axis) << 8);
                let key = self.actor.key() + fields::POSITION + 4 * axis;
                self.r
                    .set_u32(key, self.r.u32(key).wrapping_add_signed(correction));
            }
        }
        if self.get(PITCH_CHANGE) != 0 {
            let factor = product(scale << 10, position >> 1);
            let offset = product(factor, self.get(PITCH_CHANGE) << 16) >> 16;
            self.set(PITCH, (self.get(START_PITCH) + offset) & 4095);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn signed_turn_extent_and_bank_at_the_heading_seam() {
        assert_eq!(span(11, 4, 15), 5);
        assert_eq!(span(11, 4, 9), 4);
        assert_eq!(span(11, 8, 9), 3);
        assert_eq!(span(11, 12, 9), 0);
        assert_eq!(span(-1, -10, 9), 0);
        assert_eq!((bank(2048), bank(-2048)), (-768, 768));
        assert_eq!((bank(2049), bank(-2049)), (767, -767));
        assert_eq!(steering(-2048), 2048);
        assert_eq!(steering(12 - 4090), 18);
        assert_eq!(steering(4090 - 12), -18);
        for gap in 0..4096 {
            assert_eq!(steering(gap), if gap <= 2048 { gap } else { gap - 4096 });
        }
    }
    #[test]
    fn the_reciprocal_rounds_before_multiplication() {
        for length in [6, 7] {
            assert_eq!(fraction(3, length), 32767);
            assert_eq!(fraction(-3, length), -32767);
            assert_eq!(fraction(3, -length), -32767);
            assert_eq!(fraction(-3, -length), 32767);
        }
        assert_eq!(fraction(7, 0), 0);
        assert_eq!(fraction(7, 1), 0);
    }
}

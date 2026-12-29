//! Visiting one view drives both animation and sound. Two views can
//! therefore decrement a countdown twice at the same mission tick.
use super::*;
use crate::{animation, contacts::BASIS, geometry::sincos, random};

pub(super) fn countdown(ticks: u8, step: u8, frame: i32) -> (u8, i32) {
    let left = ticks.wrapping_sub(step);
    let next = if (1..=240).contains(&left) {
        frame
    } else {
        i32::from(frame != 1)
    };
    (left, next)
}

/// Reflected animation uses a signed clock and visits each endpoint
/// once. The ordinary loop continues across the high bit of the clock.
pub(super) fn frame(now: u32, count: u16, ticks: u8, reflect: bool) -> i32 {
    if !reflect {
        let period = u32::from(count) * u32::from(ticks);
        return if period == 0 {
            0
        } else {
            ((now % period) / u32::from(ticks)) as i32
        };
    }
    let last = i32::from(count) - 1;
    let period = 2 * last * i32::from(ticks);
    if period == 0 {
        return 0;
    }
    let step = (now as i32 % period) / i32::from(ticks);
    if step <= last { step } else { 2 * last - step }
}

pub(super) fn phase(now: u32, speed: i8) -> i32 {
    let step = (now.wrapping_mul(u32::from(speed.unsigned_abs())) & 4095) as i32;
    if speed < 0 { 4095 - step } else { step }
}

pub(super) fn offset(phase: i32, amplitude: i16) -> i32 {
    let amplitude = i32::from(amplitude);
    let mut distance = phase * amplitude * 2 / 4096;
    let reverse = distance <= amplitude;
    if !reverse {
        distance -= amplitude;
    }
    if distance > amplitude >> 1 {
        distance = amplitude - distance;
    }
    if reverse { -distance } else { distance }
}

impl Prop {
    fn animate(self, r: Records<'_>) {
        let flags = r.u8(self.0 + FLAGS);
        let ticks = r.u8(self.0 + TICKS);
        if flags & PAUSED != 0 || ticks == 0 {
            return;
        }
        let now = r.u32(CLOCK);
        let next = if flags & COUNTDOWN != 0 {
            let current = self.shape().frame(r);
            let (left, next) = countdown(ticks, now as u8 & 7, current);
            r.set_u8(self.0 + TICKS, left);
            if next != current {
                let mask = if next == 0 { 127 } else { 15 };
                let delay = (random::secondary() & mask) + 1;
                r.set_u8(self.0 + TICKS, delay as u8);
            }
            next
        } else {
            let count = r.u16(r.u32(self.0) + 12);
            frame(now, count, ticks, flags & REFLECT != 0)
        };
        animation::bounds(r, self.0, next as u32);
    }

    fn turn(self, r: Records<'_>) {
        let speed = r.u8(self.0 + TURN) as i8;
        if speed == 0 {
            return;
        }
        let mut yaw = phase(r.u32(CLOCK), speed);
        if r.u8(self.0 + FLAGS) & SWING != 0 {
            let amplitude = r.u16(self.0 + AMPLITUDE) as i16;
            if amplitude != 0 {
                let heading = i32::from(r.u16(self.0 + HEADING) as i16);
                yaw = heading + 2 * offset(yaw, amplitude);
            }
        }
        let (sin, cos) = if yaw == 0 {
            (0, 65536)
        } else {
            sincos(r, yaw as u16)
        };
        let basis = self.0 + BASIS;
        r.set_u32(basis + 24, sin as u32);
        r.set_u32(basis + 32, cos as u32);
        r.set_u32(basis + 8, sin.wrapping_neg() as u32);
        r.set_u32(basis, cos as u32);
        if r.u8(self.0 + SOUND) != 0 {
            self.shape().refresh_center(r);
        }
    }

    fn visit(self, r: Records<'_>, host: &impl Services, index: u32, mask: u16) {
        if r.u8(self.0 + FLAGS) & HIDDEN != 0 {
            return;
        }
        r.set_u32(cell(r.u32(GRID), index) + STAMP, r.u32(CLOCK));
        if r.u16(self.0 + MASK) & mask == 0 {
            return;
        }
        self.animate(r);
        self.turn(r);
        host.draw(r, self.0);
        self.play(r, host);
    }
}

pub fn visit(r: Records<'_>, host: &impl Services, z: u32, x: u32, fields: u32) {
    const TILES: u32 = 5;
    const STRIDE: u32 = 20;
    if r.u32(GRID) == 0 {
        return;
    }
    for row in 0..TILES {
        for column in 0..TILES {
            let mask = r.u32(fields + STRIDE * (row * TILES + column));
            if mask == 0 {
                continue;
            }
            let index = x
                .wrapping_add(row)
                .wrapping_mul(r.u32(COLUMNS))
                .wrapping_add(column)
                .wrapping_add(z);
            let mut prop = r.u32(cell(r.u32(GRID), index));
            while prop != 0 {
                Prop(prop).visit(r, host, index, mask as u16);
                prop = r.u32(prop + NEXT);
            }
        }
    }
}

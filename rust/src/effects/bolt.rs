//! A travelling bolt leaves its first frame unaged. Exhausting the pool
//! suppresses only the visible bolt, after the shot has delivered its hit.
use super::RecordPool;
use crate::{
    geometry::{Vec3, guidance},
    records::Records,
};

pub const POOL: RecordPool = RecordPool(0x4a2aa0);
const AGE: u32 = 58;
const DURATION: u32 = 60;
const FLAGS: u32 = 62;
const FIRST: u16 = 0x8000;

fn lifetime(distance: i32, span: u32, speed: u32) -> u16 {
    let travel = (distance >> 4).wrapping_sub(span as i32);
    if travel < 0 {
        return 0;
    }
    let numerator = travel.wrapping_mul(300);
    let per_second = (speed as i32) >> 4;
    if per_second == 0 {
        numerator as u16
    } else {
        numerator.wrapping_div(per_second) as u16
    }
}

pub fn emit(r: Records<'_>, span: u32, width: i16, speed: u32, color: u32, start: Vec3, end: Vec3) {
    let bolt = POOL.take(r);
    if bolt == 0 {
        return;
    }
    let (distance, direction) = guidance(core::array::from_fn(|i| end[i].wrapping_sub(start[i])));
    for (i, d) in direction.into_iter().enumerate() {
        let component = i32::from((d >> 4) as i16);
        let extent = (span as i32).wrapping_mul(component) >> 12;
        let velocity = ((speed as i32) / 300).wrapping_mul(component) >> 8;
        r.set_u16(bolt + 52 + 2 * i as u32, extent as u16);
        r.set_u32(bolt + 40 + 4 * i as u32, velocity as u32);
        r.set_u32(bolt + 4 + 4 * i as u32, start[i] as u32);
    }
    r.set_u16(bolt + AGE, 0);
    r.set_u16(bolt + DURATION, lifetime(distance, span, speed));
    r.set_u16(bolt + FLAGS, FIRST);
    r.set_u32(bolt + 64, color);
    r.set_u16(bolt + 68, (width >> 1) as u16);
}

fn advance(r: Records<'_>, bolt: u32, ticks: u32) -> bool {
    let flags = r.u16(bolt + FLAGS);
    let mut age = r.u16(bolt + AGE);
    if flags & FIRST != 0 {
        r.set_u16(bolt + FLAGS, flags & !FIRST);
    } else {
        age = age.wrapping_add(ticks as u16);
        r.set_u16(bolt + AGE, age);
    }
    if age >= r.u16(bolt + DURATION) {
        return false;
    }
    for i in 0..3 {
        let velocity = r.u32(bolt + 40 + 4 * i) as i32;
        let displacement = velocity.wrapping_mul(age.into()) >> 4;
        let start = r.u32(bolt + 4 + 4 * i).wrapping_add_signed(displacement);
        let extent = i32::from(r.u16(bolt + 52 + 2 * i) as i16) << 4;
        r.set_u32(bolt + 16 + 4 * i, start);
        r.set_u32(bolt + 28 + 4 * i, start.wrapping_add_signed(extent));
    }
    true
}

pub fn update(r: Records<'_>, ticks: u32) {
    let mut previous = 0;
    let mut bolt = r.u32(POOL.0 + 4);
    while bolt != 0 {
        let next = r.u32(bolt);
        if advance(r, bolt, ticks) {
            previous = bolt;
        } else {
            POOL.give_back(r, previous, bolt);
        }
        bolt = next;
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    #[test]
    fn first_frame_keeps_both_endpoints_and_late_expiry_reuses_the_slot() {
        fixture(0x4a0000, 65536, |r| {
            let item = 0x4a4000;
            assert!(POOL.create(r, 72, 1, |_| item));
            emit(r, 320, -3, 0x30000, 25, [0, 14, 33], [65536, 14, 33]);
            emit(r, 320, 96, 0x30000, 99, [0; 3], [0; 3]);
            assert_eq!(r.u32(item + 64), 25);
            assert_eq!(r.u16(item + 68) as i16, -2);
            update(r, 100);
            assert_eq!(r.u16(item + AGE), 0);
            assert_eq!((r.u32(item + 16), r.u32(item + 28)), (0, 5120));
            update(r, 65537);
            assert_eq!(r.u16(item + AGE), 1);
            update(r, 1000);
            assert_eq!(POOL.take(r), item);
        });
    }

    #[test]
    fn zero_speed_uses_the_wrapped_numerator_and_a_short_beam_expires_immediately() {
        assert_eq!(lifetime(1600, 25, 15), 22500);
        assert_eq!(lifetime(1600, 101, 0), 0);
        assert_eq!(lifetime(1600, 25, (-32i32) as u32), (-11250i32) as u16);
    }
}

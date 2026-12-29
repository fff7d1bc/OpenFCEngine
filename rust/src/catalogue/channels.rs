//! Terrain channels each use the mission delta. A model wave changes the
//! delta inherited by every following channel, even in the next list node.
use super::{
    chunks::HEADER,
    materials::{self, BYTES, width},
};
use crate::{actors::CLOCK, geometry::sincos, random, records::Records, terrain::lighting};

const REVERSE: u8 = 2;
const PAUSED: u8 = 4;
const SINE: u8 = 17;

#[derive(Clone, Copy)]
enum Target {
    Terrain,
    Model,
}

pub fn tick_materials(r: Records<'_>, elapsed: u32) {
    advance(r, r.u32(materials::TERRAIN), elapsed, Target::Terrain);
    lighting::age(r, elapsed);
}

pub fn tick_surfaces(r: Records<'_>, elapsed: u32) {
    let clock = r.u32(CLOCK);
    let mut node = r.u32(materials::MODEL_PALETTES);
    while node != 0 {
        // Every repeat uses the same key, clock and command. The source
        // belongs to the palette chunk, separate from the destination.
        if r.u32(node + 8) as i32 > 0 {
            tint(r, r.u32(node + 4), node + HEADER, clock);
        }
        node = r.u32(node);
    }
    advance(r, r.u32(materials::MODEL_SURFACES), elapsed, Target::Model);
}

fn tint(r: Records<'_>, commands: u32, key: u32, clock: u32) {
    let position = u32::from(r.u8(key + 1)).wrapping_mul(clock) & 4095;
    let phase = position.min(4095 - position) as i32;
    let dest = commands + 12 * u32::from(r.u8(key)) + 5;
    for component in 0..3 {
        let start = i32::from(r.u8(key + 2 + component));
        let end = i32::from(r.u8(key + 5 + component));
        // Include both endpoints. A falling ramp divides toward zero.
        let change = (end - start + 1) * phase / 2048;
        r.set_u8(dest + component, (start + change) as u8);
    }
}

fn advance(r: Records<'_>, mut node: u32, mut elapsed: u32, target: Target) {
    while node != 0 {
        for i in 0..r.u32(node + 8) as i32 {
            let channel = node + HEADER + BYTES * i as u32;
            let flags = r.u8(channel + 3);
            if flags & PAUSED != 0 {
                continue;
            }
            let mode = r.u8(channel + 2);
            let rate = r.u16(channel + 4);
            let timer = r.u16(channel + 6);
            if mode >= 16 {
                let step = i32::from(rate as i16).wrapping_mul(elapsed as i32) >> 3;
                if matches!(target, Target::Model) {
                    elapsed = step as u32;
                }
                let phase = timer.wrapping_add(step as u16) & 0x7fff;
                r.set_u16(channel + 6, phase);
                let next = wave(r, mode, phase, r.u8(channel));
                if next == r.u8(channel + 1) {
                    continue;
                }
                r.set_u8(channel + 1, next);
            } else {
                let left = timer.wrapping_sub(elapsed as u16);
                if left as i16 > 0 {
                    r.set_u16(channel + 6, left);
                    continue;
                }
                // Expiry moves one frame even when several periods elapsed.
                r.set_u16(channel + 6, left.wrapping_add(rate));
                discrete(r, channel, mode, flags);
            }
            copy_frame(r, channel, width(flags));
        }
        node = r.u32(node);
    }
}

fn wave(r: Records<'_>, mode: u8, phase: u16, count: u8) -> u8 {
    // Sine traverses one turn. Other waves repeat a cosine half-turn.
    let sample = if mode == SINE {
        sincos(r, phase >> 3).0
    } else {
        sincos(r, (phase >> 3) & 2047).1
    };
    let count = i32::from(count);
    ((((sample + 65536) * count) >> 17).min(count - 1)) as u8
}

fn discrete(r: Records<'_>, channel: u32, mode: u8, flags: u8) {
    let count = r.u8(channel);
    let frame = r.u8(channel + 1);
    // Binding guarantees a valid frame and at least two for ping-pong.
    let next = match mode {
        0 => {
            if frame + 1 == count {
                0
            } else {
                frame + 1
            }
        }
        1 => {
            if frame == 0 {
                count - 1
            } else {
                frame - 1
            }
        }
        2 if flags & REVERSE != 0 && frame > 0 => frame - 1,
        2 if flags & REVERSE == 0 && frame + 1 < count => frame + 1,
        2 => {
            r.set_u8(channel + 3, flags ^ REVERSE);
            if frame == 0 { 1 } else { count - 2 }
        }
        3 => (random::primary() % u32::from(count)) as u8,
        // Unknown modes still refresh texture coordinates on expiry.
        _ => return,
    };
    r.set_u8(channel + 1, next);
}

fn copy_frame(r: Records<'_>, channel: u32, bytes: u32) {
    let source = r.u32(channel + 8) + bytes * u32::from(r.u8(channel + 1));
    let dest = r.u32(channel + 12);
    // With overlapping frames a later read observes the previous write.
    for offset in (0..bytes).step_by(2) {
        r.set_u16(dest + offset, r.u16(source + offset));
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn unchanged_surface_waves_still_scale_the_next_node() {
        fixture(0x480000, 0xa0000, |r| {
            let node = 0x4a8001;
            let next = node + 28;
            r.set_u32(node, next);
            r.set_u32(node + 8, 1);
            r.set_u32(next + 8, 1);
            let p = node + HEADER;
            let q = next + HEADER;
            r.set_u8(p, 2);
            r.set_u8(p + 1, 1);
            r.set_u8(p + 2, SINE);
            r.set_u16(p + 4, (-16_i16) as u16);
            r.set_u8(q, 4);
            r.set_u16(q + 6, 100);
            r.set_u32(materials::MODEL_SURFACES, node);
            tick_surfaces(r, 7);
            assert_eq!(r.u16(p + 6), 0x7ff2);
            assert_eq!(r.u16(q + 6), 114);
            r.set_u32(materials::TERRAIN, node);
            tick_materials(r, 7);
            assert_eq!(r.u16(q + 6), 107);
        });
    }

    #[test]
    fn ping_pong_does_not_repeat_the_endpoints() {
        fixture(0x10000, 65536, |r| {
            let p = 0x10080;
            r.set_u8(p, 3);
            for (frame, flags) in [(1, 0), (2, 0), (1, REVERSE), (0, REVERSE), (1, 0)] {
                discrete(r, p, 2, r.u8(p + 3));
                assert_eq!((r.u8(p + 1), r.u8(p + 3)), (frame, flags));
            }
        });
    }
}

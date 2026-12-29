//! Class 4 borrows mesh descriptors and owns a 256-bit face selection
//! plus up to twelve compact motion records. A landing intersects the
//! current selection with that piece, even after another landing.
use super::*;

pub const BYTES: u32 = 204;
const SELECTOR: u32 = 160;
const LIVE: u32 = 161;
const PIECES: u32 = 162;
const FLOOR: u32 = 164;
const MASK: u32 = 168;
const MOTION: u32 = 200;
const MAX: u32 = 12;
pub const STRIDE: u32 = 20;
const ROW: u32 = 20;
const HIERARCHY: u32 = 20;
const CHANNELS: u32 = 24;
const LINKS: u32 = 36;
const VX: u32 = 6;
const VY: u32 = 8;
const VZ: u32 = 10;
pub const PITCH: u32 = 12;
pub const YAW: u32 = 14;
const GRAVITY: u32 = 16;
const PITCH_RATE: u32 = 18;
const YAW_RATE: u32 = 19;
const _: () = assert!(MASK + 32 == MOTION && MOTION + 4 == BYTES);

#[derive(Clone, Copy)]
pub struct Start {
    pub source: Actor,
    pub owner: u32,
    pub impulse: Option<Impulse>,
    pub selector: u8,
}

fn pose(r: Records<'_>, row: u32, channels: u32, frame: i32, poses: &mut [Pose]) -> Vec3 {
    let slot = match r.u8(row) {
        i if (1..=MAX as u8).contains(&i) => usize::from(i),
        _ => 1,
    };
    let local = Joint(row).local(r, channels, frame, Rig::Signed);
    poses[slot] = poses[slot - 1].child(local);
    poses[slot].origin
}

fn contains(r: Records<'_>, row: u32, vertex: u8) -> bool {
    u32::from(vertex).wrapping_sub(r.u8(row + 3).into()) < u32::from(r.u8(row + 4))
}

fn first(r: Records<'_>, mut row: u32, vertex: u8) -> Option<u32> {
    for _ in 0..MAX {
        if contains(r, row, vertex) {
            return Some(row);
        }
        if r.u8(row + 7) & 128 != 0 {
            break;
        }
        row += ROW;
    }
    None
}

/// The first bit stays unused. The last 255 faces fit the eight
/// selection words shared by the breakup actor and the mesh renderer.
pub fn command_bit(mask: u32, left: u32) -> Option<(u32, u32)> {
    (1..=255)
        .contains(&left)
        .then(|| (mask + 4 * (left >> 5), 1 << (left & 31)))
}

fn select(r: Records<'_>, actor: u32, model: u32, landed: Option<u32>) {
    if landed.is_none() {
        for i in 0..8 {
            r.set_u32(actor + MASK + 4 * i, 0);
        }
    }
    let list = r.u32(model + LINKS);
    let count = r.u32(list) as i32;
    if count <= 0 {
        return;
    }
    // Count backwards from one. The first draw bit is unused and only
    // the final 255 faces fit the eight words read by the renderer.
    for left in (1..=(count as u32).min(255)).rev() {
        let Some((field, bit)) = command_bit(actor + MASK, left) else {
            continue;
        };
        let mask = r.u32(field);
        if landed.is_some() && mask & bit == 0 {
            continue;
        }
        let offset = (count as u32 - left).wrapping_mul(COMMAND_BYTES);
        let command = (list + 4).wrapping_add(offset);
        let Some(row) = landed.or_else(|| first(r, r.u32(model + HIERARCHY), r.u8(command + 4)))
        else {
            continue;
        };
        let vertices = if shape(r.u32(command)) == 4 { 4 } else { 3 };
        let kept = (0..vertices).all(|i| contains(r, row, r.u8(command + 4 + i)));
        match (kept, landed) {
            (true, None) => r.set_u32(field, mask | bit),
            (false, Some(_)) => r.set_u32(field, mask & !bit),
            _ => {}
        }
    }
}

fn copy(r: Records<'_>, actor: Actor, start: Start) {
    let a = actor.key();
    let source = start.source;
    let b = source.key();
    for i in (40..116).step_by(4) {
        r.set_u32(a + i, r.u32(b + i));
    }
    r.set_u8(a + 32, 0);
    r.set_u8(a + SELECTOR, start.selector);
    r.set_u8(a + 33, 0);
    r.set_u8(a + 34, 255);
    r.set_u8(a + 35, 0);
    actor.set_flags(r, source.flags(r));
    r.set_u8(a + 114, r.u8(a + 114) & !16);
    let number = source.number(r) | 0x800;
    r.set_u8(a + 22, 4);
    r.set_u16(a + 20, number);
    r.set_u8(a + 146, r.u8(b + 146));
    let flags = actor.flags(r);
    r.set_u8(a + 147, r.u8(b + 147));
    actor.set_flags(r, (flags & 0xffbf_dfff) | 0x0120_001d);
    for i in [148, 152, 156, 132] {
        r.set_u32(a + i, 0);
    }
    for i in [12, 14, 16, 18] {
        r.set_u8(a + i, 0);
    }
}

impl<H: Events> World<'_, H> {
    fn random_piece(&self, piece: u32) {
        let r = self.r;
        r.set_u16(piece + VX, (self.host.draw() & 63) as u16);
        r.set_u16(piece + VY, 256 + (self.host.draw() & 255) as u16);
        let z = self.host.draw() & 63;
        r.set_u16(piece + GRAVITY, 0xff00);
        r.set_u16(piece + VZ, z as u16);
        r.set_u8(piece + PITCH_RATE, self.host.draw() as u8);
        r.set_u8(piece + YAW_RATE, self.host.draw() as u8);
    }

    pub fn assemble(&self, actor: Actor, start: Start) {
        let (r, a) = (self.r, actor.key());
        let motion = self.host.allocate(MAX * STRIDE, Route::Actor);
        r.set_u32(a + MOTION, motion);
        copy(r, actor, start);
        let model = r.u32(a + 40);
        let mut row = r.u32(model + HIERARCHY);
        let mut poses = [Pose::default(); MAX as usize + 1];
        let (frame, channels, base) = if start.owner != 0 {
            poses[0] = Pose {
                basis: basis(r, IDENTITY),
                origin: vector(r, IDENTITY + 36),
            };
            (
                actor.shape().frame(r),
                r.u32(model + CHANNELS),
                launch::inherited(r, start.owner, start.impulse),
            )
        } else {
            (0, 0, [0; 3])
        };
        let mut count = 0;
        while motion != 0 && count < MAX {
            let piece = motion + count * STRIDE;
            for i in [0, 2, 4, PITCH, YAW] {
                r.set_u16(piece + i, 0);
            }
            if start.owner == 0 {
                self.random_piece(piece);
            } else {
                let center = pose(r, row, channels, frame, &mut poses);
                let motion = self.motion(start.owner, center, base);
                let [x, y, z] = motion.velocity;
                for (offset, value) in [(VX, x), (GRAVITY, motion.gravity), (VY, y), (VZ, z)] {
                    r.set_u16(piece + offset, (value >> 4) as u16);
                }
                // Both bytes use the first spin, but launch still drew both.
                let rate = (motion.angles[0] as i16 >> 4) as u8;
                r.set_u8(piece + PITCH_RATE, rate);
                r.set_u8(piece + YAW_RATE, rate);
            }
            count += 1;
            if r.u8(row + 7) & 128 != 0 {
                break;
            }
            row += ROW;
        }
        let floor = self.host.floor(actor.shape().center(r));
        let relative = floor.wrapping_sub(r.u32(a + 96) as i32);
        r.set_u16(a + FLOOR, (relative >> 3) as u16);
        r.set_u8(a + PIECES, count as u8);
        r.set_u8(a + LIVE, count as u8);
        select(r, a, model, None);
    }
}

pub(super) fn step(r: Records<'_>, actor: u32, piece: u32, elapsed: u32) -> bool {
    let gravity = signed(r, piece + GRAVITY);
    if gravity == 0 {
        return false;
    }
    if signed(r, piece + 2) < signed(r, actor + FLOOR) {
        r.set_u16(piece + GRAVITY, 0);
        return true;
    }
    let advance = |offset, delta: i32| {
        let key = piece + offset;
        r.set_u16(key, r.u16(key).wrapping_add(delta as u16));
    };
    let motion = |speed: i32| speed.wrapping_mul(elapsed as i32) >> 8;
    let spin = |rate| i32::from(r.u8(piece + rate) as i8).wrapping_mul(elapsed as i32) >> 6;
    advance(VY, motion(gravity));
    // The vertical step uses the already narrowed speed.
    advance(0, motion(signed(r, piece + VX)));
    advance(2, motion(signed(r, piece + VY)));
    advance(4, motion(signed(r, piece + VZ)));
    advance(YAW, spin(YAW_RATE));
    advance(PITCH, spin(PITCH_RATE));
    false
}

pub fn finished(r: Records<'_>, actor: Actor, elapsed: u32) -> bool {
    let a = actor.key();
    let motion = r.u32(a + MOTION);
    for i in 0..i32::from(r.u8(a + PIECES) as i8) {
        if !step(r, a, motion + i as u32 * STRIDE, elapsed) {
            continue;
        }
        r.set_u8(a + LIVE, r.u8(a + LIVE).wrapping_sub(1));
        let model = r.u32(a + 40);
        let row = r.u32(model + HIERARCHY) + ROW * i as u32;
        select(r, a, model, Some(row));
    }
    r.u8(a + LIVE) as i8 <= 0
}

pub fn motion(r: Records<'_>, actor: u32) -> u32 {
    r.u32(actor + MOTION)
}
pub fn draw(r: Records<'_>, actor: u32) -> (u32, u32, u32) {
    let pieces = motion(r, actor);
    (r.u8(actor + SELECTOR).into(), pieces, actor + MASK)
}

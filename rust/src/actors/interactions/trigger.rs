//! Mission triggers can use circular bounds or follow an actor. A
//! carrier number resolves just once, then its full live ID must match.
use super::*;
use crate::{
    actors::{CLOCK, by_number, messages},
    geometry::{root_q16, rotate, transpose},
    weapons::projectile,
};

pub const BYTES: u32 = 184;
const ATTACHED: u8 = 38;
const FLAGS: u32 = 160;
const FILTER: u32 = 161;
const VALUE: u32 = 162;
const LAST: u32 = 164;
const CARRIER: u32 = 168;
const ID: u32 = 172;
const POINT: u32 = 176;
const PENDING: u32 = 177;
const HALF: u32 = 178;
const ONCE: u8 = 4;
const REFLECT: u8 = 8;
const DISABLED: u8 = 16;

fn half(r: Records<'_>, key: u32) -> i32 {
    signed(r, key) / 2
}

fn box_bounds(r: Records<'_>, a: u32, def: u32) {
    r.set_u32(a + CARRIER, 0);
    r.set_u32(a + ID, signed(r, def + 44) as u32);
    let point = r.u8(def + 46);
    r.set_u8(a + PENDING, 1);
    r.set_u8(a + POINT, point.wrapping_sub(1));
    r.set_u16(a + HALF, half(r, def + 50) as u16);
    r.set_u16(a + HALF + 2, half(r, def + 52) as u16);
    let z = half(r, def + 48);
    let x = signed(r, a + HALF);
    let y = signed(r, a + HALF + 2);
    r.set_u16(a + HALF + 4, z as u16);
    // Keep the horizontal sum intact. The vertical remainder is lost
    // separately before the two terms reach the second root.
    let planar = ((x * x + z * z) >> 8) as u32;
    let vertical = ((y * y) >> 8) as u32;
    let radius = root_q16(planar);
    r.set_u32(a + 104, root_q16(planar + vertical));
    r.set_u16(a + 110, (radius >> 4) as u16);
    r.set_u16(a + 108, half(r, def + 52) as u16);
}

pub fn initialize(r: Records<'_>, body: Actor, def: u32, ranked: impl FnOnce(Vec3, i32) -> i32) {
    let a = body.key();
    r.set_u32(a + 104, (signed(r, def + 36) << 4) as u32);
    let width = r.u16(def + 36);
    r.set_u16(a + 108, width);
    r.set_u16(a + 110, width);
    r.set_u8(a + FILTER, r.u8(def + 41));
    r.set_u16(a + VALUE, r.u16(def + 42));
    r.set_u8(a + FLAGS, r.u8(def + 40));
    let kind = body.class(r);
    r.set_u32(a + LAST, 0);
    if kind == ATTACHED {
        box_bounds(r, a, def);
    }
    reveal(r, body);
    let floor = ranked(vector(r, a + 80), layer_rank(r.u16(def + 38) as i16));
    let flags = body.flags(r) | 0x00a0_0011;
    r.set_u32(a + 96, floor as u32);
    r.set_u32(a + 84, floor as u32);
    let options = r.u8(a + FLAGS);
    body.set_flags(r, flags);
    if options & REFLECT != 0 {
        r.set_u8(a + FILTER, 7);
    }
}

fn overlaps(r: Records<'_>, body: Actor, other: Actor) -> bool {
    let a = body.key();
    let b = other.key();
    let radius = signed(r, b + 110);
    let height = signed(r, b + 108);
    let width = (radius + signed(r, a + 110)) << 4;
    let tall = (height + signed(r, a + 108)) << 4;
    let center = other.shape().center(r);
    let origin = body.shape().center(r);
    for (i, bound) in [(0, width), (2, width), (1, tall)] {
        if origin[i].wrapping_sub(center[i]).wrapping_abs() > bound {
            return false;
        }
    }
    // Broad bounds use both centers. The local comparison uses the
    // entrant's basis and the trigger's position instead of its center.
    let position = vector(r, a + 80);
    let delta = core::array::from_fn(|i| center[i].wrapping_sub(position[i]));
    let local = rotate(&transpose(&other.shape().pose(r).basis), delta);
    [(0, radius), (2, radius), (1, height)]
        .into_iter()
        .all(|(i, extent)| (local[i] >> 4).abs() <= signed(r, a + HALF + 2 * i as u32) + extent)
}

pub fn accepts(r: Records<'_>, body: Actor, other: Actor) -> bool {
    let a = body.key();
    let flags = r.u8(a + FLAGS);
    if flags & DISABLED != 0 {
        return false;
    }
    let request = u32::from(flags & ONCE != 0);
    can_use(r, r.u8(a + FILTER), r.u16(a + VALUE), other, request)
        && (body.class(r) != ATTACHED || overlaps(r, body, other))
        && (r.u32(a + LAST) != r.u32(CLOCK) || r.u8(a + FLAGS) & ONCE == 0)
}

fn follow(r: Records<'_>, body: Actor) {
    const LOST: u32 = u32::MAX - 2;
    let a = body.key();
    if r.u8(a + PENDING) != 0 {
        let number = r.u32(a + ID);
        r.set_u8(a + PENDING, 0);
        if let Some(carrier) = by_number(r, number) {
            let id = carrier.id(r);
            r.set_u32(a + CARRIER, carrier.key());
            r.set_u32(a + ID, id);
        } else {
            r.set_u32(a + ID, LOST);
        }
    }
    let id = r.u32(a + ID);
    let Some(carrier) = Actor::at(r.u32(a + CARRIER)).filter(|other| other.id(r) == id) else {
        if id != LOST {
            r.set_u32(a + ID, LOST);
        }
        return;
    };
    let pose = carrier.shape().pose(r);
    body.shape().set_basis(r, pose.basis);
    let point = r.u8(a + POINT) as i8;
    let origin = if point < 0 {
        pose.origin
    } else {
        carrier.shape().socket(r, point as u32)
    };
    body.shape().set_origin(r, origin);
    crate::contacts::store_vector(r, a + 92, vector(r, a + 80));
}

pub fn tick(r: Records<'_>, body: Actor, notify: impl FnOnce(), run: impl Fn(u32, u32)) {
    let a = body.key();
    if r.u8(a + 12) != 0 {
        notify();
        messages::consume(r, body, |message| {
            let value = message.value(r);
            match message.command {
                120 => r.set_u16(a + VALUE, value.into()),
                121 => r.set_u8(a + FILTER, value),
                122 => {
                    let flags = r.u8(a + FLAGS);
                    let flags = if value == 0 {
                        flags | DISABLED
                    } else {
                        flags & !DISABLED
                    };
                    r.set_u8(a + FLAGS, flags);
                    if value != 0 && flags & 32 != 0 {
                        let script = r.u32(a + 156);
                        if script != 0 && r.u8(script) != 0 {
                            run(script, u32::MAX);
                        }
                    }
                }
                _ => return false,
            }
            true
        });
    }
    if body.class(r) == ATTACHED {
        follow(r, body);
    }
}

pub fn contact(
    r: Records<'_>,
    body: Actor,
    other: Actor,
    retire: impl Fn(Actor),
    run: impl FnOnce(u32, u32),
) {
    let a = body.key();
    r.set_u32(a + LAST, r.u32(CLOCK));
    if r.u8(a + FLAGS) & REFLECT != 0 {
        projectile::redirect(r, other, body);
    }
    if r.u8(a + FLAGS) & 1 != 0 {
        other.set_flags(r, other.flags(r) | 0x0400_0000);
        retire(other);
    }
    // Retiring the entrant can change the trigger's policy.
    if r.u8(a + FLAGS) & 2 != 0 {
        hit_script(r, body, other, run);
    } else {
        retire(body);
    }
}

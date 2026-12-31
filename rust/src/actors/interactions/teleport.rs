//! The entrance and destination have independent layers. Only the
//! destination sign-extends its layer byte. Height callbacks can update
//! the shared definition before each offset is read.
use super::*;

pub const BYTES: u32 = 176;
const DEST: u32 = 160;
const FILTER: u32 = 173;
const VALUE: u32 = 174;
use crate::mission::flow::FLASH;

pub fn initialize(r: Records<'_>, body: Actor, def: u32, ranked: impl Fn(Vec3, i32) -> i32) {
    let a = body.key();
    r.set_u32(a + DEST + 8, r.u32(def + 36).wrapping_mul(2));
    let x = r.u32(def + 40).wrapping_mul(2);
    r.set_u32(a + DEST + 4, 0);
    r.set_u32(a + DEST, x);
    let floor = ranked(vector(r, a + DEST), layer_rank(r.u8(def + 46) as i8));
    r.set_u32(
        a + DEST + 4,
        floor.wrapping_add(signed(r, def + 44) << 4) as u32,
    );
    let floor = ranked(vector(r, a + 80), layer_rank(r.u8(def + 47)));
    let y = floor.wrapping_add(signed(r, def + 54) << 4);
    r.set_u32(a + 96, y as u32);
    r.set_u32(a + 84, y as u32);
    let extent = r.u16(def + 52);
    r.set_u16(a + 108, extent);
    r.set_u16(a + 110, extent);
    r.set_u32(a + 104, (signed(r, def + 52) << 4) as u32);
    r.set_u8(a + FILTER, r.u8(def + 49));
    let flags = body.flags(r);
    r.set_u16(a + VALUE, r.u16(def + 50));
    reveal(r, body);
    let extra = r.u8(def + 48);
    body.set_flags(r, flags | 0x00a0_0011);
    let filter = r.u8(a + FILTER);
    r.set_u8(a + 172, extra);
    if filter == 1 && r.u16(a + VALUE) == u16::from(class::PLAYER) {
        r.set_u8(a + FILTER, 8);
    }
}

pub fn accepts(r: Records<'_>, body: Actor, other: Actor) -> bool {
    can_use(
        r,
        r.u8(body.key() + FILTER),
        r.u16(body.key() + VALUE),
        other,
        0,
    )
}

pub fn enter(r: Records<'_>, body: Actor, other: Actor, run: impl FnOnce(u32, u32)) {
    let subject = if other.class(r) == class::PLAYER_PROXY {
        Actor::at(pilots::owner(r, other)).expect("teleport proxy owner")
    } else {
        other
    };
    let a = body.key();
    let key = subject.key();
    for axis in [0, 4, 8] {
        r.set_u32(key + 80 + axis, r.u32(a + DEST + axis));
    }
    subject.shape().refresh_center(r);
    if subject.class(r) == class::PLAYER {
        let index = i32::from(subject.player_slot(r) as i8);
        r.set_u16(FLASH.wrapping_add_signed(2 * index), 300);
    }
    hit_script(r, body, subject, run);
}

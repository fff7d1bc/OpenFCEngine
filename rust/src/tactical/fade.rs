//! Exiting the map suspends its shared teleport and range flash.
#![forbid(unsafe_code)]
use crate::mission::flow::{EXIT_AGE as AGE, FLASH};
use crate::{
    actors::{DELTA, pilots::INDEX},
    records::Records,
    render::packet::{BLEND, COMMAND, FORMAT, Packet},
};

pub fn trigger(r: Records<'_>, actor: u32) -> bool {
    let player = super::pilot(r, actor);
    let at = AGE.wrapping_add_signed(2 * i32::from(r.u8(player + INDEX) as i8));
    if r.u16(at) != 0 {
        return false;
    }
    r.set_u16(at, 1);
    r.u8(player + 222) == 0
}

pub fn draw(r: Records<'_>, slot: u32, full: bool, dim: impl FnOnce() -> bool) {
    let age = AGE + 2 * slot;
    let elapsed = r.u16(age) as i16;
    if elapsed != 0 {
        if elapsed >= 900 {
            r.set_u32(super::PHASE, 6);
        } else {
            r.set_u16(age, (elapsed as u16).wrapping_add(r.u16(DELTA)));
        }
        return;
    }
    let intensity = FLASH + 2 * slot;
    let before = i32::from(r.u16(intensity) as i16);
    if before == 0 {
        return;
    }
    let delta = r.u32(DELTA) as i32;
    let after = before.wrapping_sub(delta / 2).wrapping_sub(delta).max(0);
    r.set_u16(intensity, after as u16);
    if after == 0 {
        return;
    }
    let packet = Packet::allocate(r);
    let right = if full { 2560 } else { 1280 };
    r.set_u32(packet.0, 0);
    for (i, p) in [[0, 0], [right, 0], [right, 1920], [0, 1920]]
        .into_iter()
        .enumerate()
    {
        packet.set_xy(r, i as u32, p);
    }
    r.set_u8(packet.0 + COMMAND, 60);
    r.set_u8(packet.0 + FORMAT, 7);
    r.set_u8(packet.0 + BLEND, 2);
    let shade = (after.min(255) as u32) / 2;
    let shade = if dim() { shade / 4 } else { shade };
    r.set_u32(packet.colour(0), shade * 0x01010100);
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{
        actors::pilots::BLOCK,
        records::fixture,
        render::packet::{BYTES, COLOUR, CURSOR, XY},
    };
    #[test]
    fn exit_runs_once_and_defers_the_teleport_flash_until_a_later_frame() {
        fixture(0x480000, 0xa0000, |r| {
            let actor = 0x500000;
            let player = actor + 512;
            let packet = 0x501000;
            r.set_u32(actor + BLOCK, player);
            r.set_u8(player + INDEX, 1);
            r.set_u32(CURSOR, packet);
            r.set_u16(FLASH + 2, 300);
            r.set_u32(DELTA, 31);
            assert!(trigger(r, actor));
            assert!(!trigger(r, actor));
            draw(r, 1, false, || panic!("no flash"));
            assert_eq!(r.u16(AGE + 2), 32);
            assert_eq!(r.u16(FLASH + 2), 300);
            r.set_u16(AGE + 2, 900);
            draw(r, 1, false, || panic!("no flash"));
            assert_eq!(r.u32(super::super::PHASE), 6);
            r.set_u16(AGE + 2, 0);
            draw(r, 1, false, || true);
            assert_eq!(r.u16(FLASH + 2), 254);
            assert_eq!(r.u32(CURSOR), packet + BYTES);
            assert_eq!(r.u32(packet + COLOUR), 0x1f1f1f00);
            assert_eq!(r.u16(packet + XY + 4), 1280);
            r.set_u32(DELTA, 200);
            draw(r, 1, true, || panic!("expired"));
            assert_eq!(r.u16(FLASH + 2), 0);
            assert_eq!(r.u32(CURSOR), packet + BYTES);
        });
    }
}

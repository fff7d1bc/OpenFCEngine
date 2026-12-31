//! The software display reads one portrait as four consecutive strips.
//! A split viewport consumes its own half, including the shared seam.
use super::{
    Anchors, BLEND, FORMAT, PALETTE, PENDING, PHASE, PIXELS, PLAY, PLAYER_COUNT, Packet,
    RADIO_FRAME, Records, SLOT, SPLIT, start,
};
use crate::render::RENDERER;
use crate::render::packet::BYTES;
use crate::stream::portrait::{Destination, RADIO_STREAM};

pub trait Speech: Anchors {
    fn event(&self, key: u32);
    fn key(&self) -> u32;
    fn frame(&self, r: Records<'_>) -> u32;
    fn palette(&self, r: Records<'_>) -> u32;
    fn destination(&self) -> Destination;
}

fn image(r: Records<'_>, screen: &impl Speech, camera: u32) {
    if r.u32(RADIO_FRAME) == 0 || !screen.destination().on_hud(r) {
        return;
    }
    let split = super::half_screen(r);
    let x = if !split {
        508
    } else if camera != 0 {
        0
    } else {
        256
    };
    let hardware = r.u32(RENDERER) as i32 > 0;
    let mut packet = start(r, 0x85);
    let narrow = match r.u32(PLAYER_COUNT) {
        1 => false,
        2 => split,
        _ => true,
    };
    let mut width = if narrow { 32 } else { 64 };
    if !hardware && (!narrow || camera == 1) {
        width -= 1;
    }
    r.set_u32(
        packet.uv(0),
        u32::from_le_bytes([
            if narrow && camera != 0 { 32 } else { 0 },
            0,
            width,
            if hardware { 48 } else { 12 },
        ]),
    );
    packet.set_xy(r, 0, [x, 380]);
    r.set_u8(packet.0 + BLEND, 0);
    if hardware {
        r.set_u8(packet.0 + SLOT, 13);
        return;
    }
    r.set_u8(packet.0 + FORMAT, 7);
    r.set_u32(packet.0 + PALETTE, screen.palette(r));
    r.set_u32(packet.0 + PIXELS, r.u32(RADIO_FRAME));
    r.set_u8(packet.0 + SLOT, 13);
    for _ in 1..4 {
        let next = Packet::allocate(r);
        r.copy(packet.0, next.0, BYTES as usize);
        r.set_u16(next.xy(0) + 2, r.u16(next.xy(0) + 2).wrapping_add(24));
        r.set_u8(next.uv(0), r.u8(next.uv(0)).wrapping_add(64));
        packet = next;
    }
}

pub fn draw(r: Records<'_>, screen: &impl Speech, camera: u32) {
    if r.u8(SPLIT) != 0 {
        screen.side(if !super::half_screen(r) {
            1
        } else if camera != 0 {
            -2
        } else {
            2
        });
    }
    image(r, screen, camera);
    if r.u8(SPLIT) != 0 {
        screen.side(0);
    }
}

pub fn update(r: Records<'_>, screen: &impl Speech, present: bool) {
    if r.u32(PHASE) == PLAY {
        let sound = r.u32(PENDING);
        if (1..130).contains(&sound) {
            screen.event(sound);
        }
        if sound != 0 {
            r.set_u32(PENDING, 0);
        }
    }
    r.set_u32(RADIO_STREAM, screen.key());
    let frame = screen.frame(r);
    r.set_u32(RADIO_FRAME, frame);
    if present && frame != 0 && r.u32(PLAYER_COUNT) == 1 {
        screen.side(1);
        draw(r, screen, 0);
        screen.side(0);
    }
}

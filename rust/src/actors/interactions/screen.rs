//! Marker attachment is per view. A video surface instead holds the
//! radio screen count until a seen stream ends or changes identity.
use super::*;
use crate::{
    actors::{messages, selection::FORCE_ACTIVE},
    contacts::store_vector,
    geometry::root_q16,
    stream::{
        SCREENS,
        portrait::{RADIO_FRAME, RADIO_STREAM},
    },
};

pub const MARKER_BYTES: u32 = 208;
pub const SIDES: u32 = 161;
pub const RADIUS: u32 = 162;
pub const POINTS: u32 = 168;
pub const VIDEO_BYTES: u32 = POINTS + 15 * 8;
const VIEW: u32 = 160;
const PENDING: u32 = 161;
const MODES: u32 = 164;
const STYLES: u32 = 168;
const POSITIONS: u32 = 176;
const TRACKING: u32 = 768;
const FLAGS: u32 = 160;
const STREAM: u32 = 164;
const NO_STREAM: u16 = (-10i16) as u16;
const REQUESTED: u8 = 1;
const FRAME_SEEN: u8 = 2;

pub fn marker(r: Records<'_>, body: Actor, definition: u32) {
    let a = body.key();
    body.set_flags(r, body.flags(r) | 0x0020_000d);
    let mode = r.u8(definition + 36);
    r.set_u8(a + PENDING, 1);
    r.set_u8(a + VIEW, mode);
    r.set_u8(a + 162, r.u8(definition + 38));
    r.set_u8(a + 163, r.u8(definition + 39));
    r.set_u32(a + MODES, r.u32(definition + 40));
    for i in 0..8 {
        r.set_u8(a + STYLES + i, r.u8(definition + 44 + i));
        r.set_u32(a + POSITIONS + 4 * i, r.u32(definition + 52 + 4 * i));
    }
}

pub fn attach(r: Records<'_>, body: Actor, remove: bool) {
    let a = body.key();
    let views = match r.u8(a + VIEW) {
        0 => 0..1,
        1 => 1..2,
        _ => 0..2,
    };
    for slot in views {
        let Some(owner) = Actor::at(r.player_key(slot)) else {
            continue;
        };
        let block = r.u32(owner.key() + pilots::BLOCK);
        if block != 0 && (!remove || r.u32(block + TRACKING) == a) {
            r.set_u32(block + TRACKING, if remove { 0 } else { a });
        }
    }
}

pub fn tick_marker(r: Records<'_>, body: Actor) {
    let a = body.key();
    if r.u8(a + PENDING) != 0 {
        attach(r, body, false);
        r.set_u8(a + PENDING, 0);
    }
    messages::consume(r, body, |message| {
        let value = u32::from(message.value(r));
        match message.command {
            75 => {
                let group = value >> 3;
                if group < 8 {
                    let shift = 3 * group;
                    let previous = r.u32(a + MODES) & !(7 << shift);
                    r.set_u32(a + MODES, previous | ((value & 7) << shift));
                }
            }
            76 => {
                let key = a + STYLES + (value >> 5);
                r.set_u8(key, (r.u8(key) & 0xe0) | (value as u8 & 31));
            }
            _ => return false,
        }
        true
    });
}

pub fn video(r: Records<'_>, body: Actor, definition: u32, floor: impl FnOnce(Vec3) -> i32) {
    let a = body.key();
    let [yaw, pitch, roll] = [40, 42, 44].map(|i| signed(r, definition + i));
    body.shape().set_basis(r, world_axes(r, yaw, pitch, roll));
    let ground = floor(body.position(r));
    let y = ground.wrapping_add(signed(r, definition + 46) << 4);
    r.set_u8(a + FLAGS, 0);
    r.set_u32(a + fields::Y, y as u32);
    r.set_u16(a + STREAM, NO_STREAM);
    store_vector(r, a + fields::CENTER, body.position(r));
    body.set_flags(r, (body.flags(r) & 0xffff_dcf7) | 0x0032_0005);
    r.set_u8(a + SIDES, r.u8(definition + 48));
    let width = signed(r, definition + 36) / 2;
    let height = signed(r, definition + 38) / 2;
    let half = height / 2;
    let mut point = a + POINTS;
    for y in [height, half, 0, -half, -height] {
        for x in [width, 0, -width] {
            r.set_u16(point, x as u16);
            r.set_u16(point + 2, y as u16);
            r.set_u32(point + 4, 0);
            point += 8;
        }
    }
    let square = (width * width + height * height) >> 8;
    r.set_u16(a + RADIUS, (root_q16(square as u32) >> 4) as u16);
}

/// Keep the screen active from the request until a displayed portrait ends
/// or the stream changes. A queued clip may have no frame yet.
pub(crate) fn request_video(r: Records<'_>, body: Actor, key: u32) {
    body.set_flags(r, body.flags(r) | FORCE_ACTIVE);
    let flags = body.key() + FLAGS;
    let state = r.u8(flags);
    // The HUD counts active screens. Replacing a request on the same
    // screen leaves only one activation for tick_video to release.
    if state & REQUESTED == 0 {
        r.set_u32(SCREENS, r.u32(SCREENS).wrapping_add(1));
    }
    r.set_u8(flags, state | REQUESTED);
    r.set_u16(body.key() + STREAM, key as u16);
}

pub fn visible(r: Records<'_>, body: Actor) -> bool {
    r.u8(body.key() + FLAGS) & REQUESTED != 0 && body.flags(r) & 32 == 0
}

pub fn tick_video(r: Records<'_>, body: Actor) {
    let a = body.key();
    let state = r.u8(a + FLAGS);
    if state & REQUESTED == 0 {
        return;
    }
    let frame = r.u32(RADIO_FRAME);
    if state & FRAME_SEEN != 0
        && (frame == 0 || signed(r, a + STREAM) as u32 != r.u32(RADIO_STREAM))
    {
        let flags = body.flags(r);
        r.set_u16(a + STREAM, NO_STREAM);
        r.set_u8(a + FLAGS, state & !(REQUESTED | FRAME_SEEN));
        body.set_flags(r, flags & !FORCE_ACTIVE);
        r.set_u32(SCREENS, r.u32(SCREENS).wrapping_sub(1));
    } else if frame != 0 {
        r.set_u8(a + FLAGS, state | FRAME_SEEN);
    }
}

//! The packet arena is consumed in three stages. The wider camera needs
//! raw depths. The presenter sees a stable linked list. The software
//! painter reads the same list last and may change its vertices.
use super::{BACK_BITS, FRAME, MULTIPLY, RECIP, REQUEST, WIDTH, viewport};
use crate::{
    actors::PLAYER_COUNT,
    mission::{level::ROLE, phase::SPLIT},
    records::Records,
    render::RGB565,
    render::packet::{BYTES, CAPACITY, COMMAND, CURSOR, RECORDS, VIEW_INDEX, XY},
};
#[cfg(test)]
mod tests;

pub const CAMERA_INDEX: u32 = 0x511d20;
pub(crate) const MODES: u32 = 0x487080;
pub(crate) const MODE_BYTES: u32 = 20;
pub(super) const RECIPROCALS: u32 = 4000;
const BUCKETS: u32 = 0x499ad0;
const COUNT: u32 = 0x499af4;
const ENTRIES: u32 = 1024;
const LINK: u32 = 8;

pub trait Display {
    fn capture(&self, r: Records<'_>, full: bool);
    fn lock(&self, r: Records<'_>);
    fn draw(&self, r: Records<'_>, head: u32);
    fn unlock(&self, r: Records<'_>);
}

/// Every bucket is a short, zero-command list node. Even an empty
/// bucket points to the one before it. Zero depths use bucket zero.
fn reset(r: Records<'_>) {
    let table = r.u32(BUCKETS);
    for i in (1..=r.u32(COUNT)).rev() {
        let p = table + i * LINK;
        r.set_u32(p, p - LINK);
    }
    r.set_u32(table, 0);
}

const LEVELS: u32 = 128;
const CHANNELS: u32 = 32;
const CHANNEL_BYTES: u32 = 2 * LEVELS * CHANNELS;
const RED: u32 = 0x499b70;
const GREEN: u32 = RED + CHANNEL_BYTES;
const BLUE: u32 = GREEN + CHANNEL_BYTES;
const _: () = assert!(BLUE + CHANNEL_BYTES == WIDTH);

fn intensity(level: u32, component: u32) -> u32 {
    ((level * component) >> 5).min(31)
}

fn colours(r: Records<'_>, check: impl FnOnce()) {
    // The packed channels are indexed by component first. The byte
    // table is transposed so each light level owns one contiguous row.
    let shift = u32::from(r.u8(RGB565) != 0);
    for level in 0..LEVELS {
        for component in 0..CHANNELS {
            let lane = 2 * (LEVELS * component + level);
            let value = intensity(level, component);
            r.set_u16(RED + lane, (value << (10 + shift)) as u16);
            r.set_u16(GREEN + lane, (value << (5 + shift)) as u16);
            r.set_u16(BLUE + lane, value as u16);
        }
    }
    check();
    for level in 0..LEVELS {
        for component in 0..CHANNELS {
            r.set_u8(
                MULTIPLY + CHANNELS * level + component,
                intensity(level, component) as u8,
            );
        }
    }
}

pub fn setup(r: Records<'_>, mut allocate: impl FnMut(u32) -> u32, check: impl FnOnce()) {
    let reciprocals = allocate(4 * RECIPROCALS);
    r.set_u32(RECIP, reciprocals);
    r.set_u32(reciprocals, 0);
    for i in 1..RECIPROCALS {
        r.set_u32(reciprocals + 4 * i, 0x40000000 / i);
    }
    let records = allocate(BYTES * CAPACITY);
    r.set_u32(RECORDS, records);
    r.set_u32(CURSOR, records);
    r.set_u32(VIEW_INDEX, 0);
    let links = allocate(LINK * (ENTRIES + 1));
    r.set_u32(BUCKETS, links);
    r.set_u32(COUNT, ENTRIES);
    for i in 0..=ENTRIES {
        r.set_u8(links + i * LINK + COMMAND, 0);
    }
    reset(r);
    colours(r, check);
}

fn bucket(depth: i32, low: i32, shift: u32) -> u32 {
    if depth == 0 {
        0
    } else {
        ((depth.wrapping_sub(low) >> shift) as u32).wrapping_add(1)
    }
}

fn order(r: Records<'_>, start: u32, end: u32) -> u32 {
    let mut high = -0x40000000;
    let mut low = 0x40000000;
    for p in (start..end).step_by(BYTES as usize) {
        let key = r.u32(p) as i32;
        if key != 0 {
            high = high.max(key);
            low = low.min(key);
        }
    }
    let count = r.u32(COUNT);
    let range = high.wrapping_sub(low);
    let width = range.wrapping_add(count as i32 - 1) / (count as i32);
    // Keep the 32-bit shift convention for a frame with only overlays.
    let shift = ((width as u32).max(1).ilog2() + 1) & 31;
    let table = r.u32(BUCKETS);
    // Head insertion in reverse order leaves equal keys in draw order.
    for p in (start..end).step_by(BYTES as usize).rev() {
        let depth = r.u32(p) as i32;
        let index = bucket(depth, low, shift);
        let bucket = table.wrapping_add(LINK.wrapping_mul(index));
        r.set_u32(p, r.u32(bucket));
        r.set_u32(bucket, p);
    }
    // A maximum of exactly -0x400000 selects the first nonzero
    // bucket, even when another surface is farther away.
    let first = if high == -0x400000 {
        0
    } else {
        (range >> shift) as u32
    };
    // With no nonzero depth, range is i32::MIN and the byte offset
    // wraps to one link. This still visits the zero bucket.
    table.wrapping_add(LINK.wrapping_mul(first.wrapping_add(1)))
}

fn prefix(r: Records<'_>, head: u32, command: u8, x: u16, y: u16) {
    let record = r.u32(CURSOR);
    r.set_u32(CURSOR, record + BYTES);
    r.set_u8(record + COMMAND, command);
    r.set_u16(record + XY, x);
    r.set_u16(record + XY + 2, y);
    r.set_u32(record, r.u32(head));
    r.set_u32(head, record);
}

fn visible(r: Records<'_>) -> bool {
    let mode = MODES + MODE_BYTES * r.u32(REQUEST);
    r.set_u32(FRAME, r.u32(BACK_BITS));
    viewport(r, r.u32(mode), r.u32(mode + 4));
    let role = r.u32(ROLE);
    (role as i32) < 0 || r.u8(SPLIT) != 0 || r.u32(CAMERA_INDEX) == role & 15
}

pub fn packets(r: Records<'_>, display: &impl Display, full: bool) {
    display.capture(r, full);
    let start = r.u32(RECORDS);
    let end = r.u32(CURSOR);
    if start == end {
        return;
    }
    let head = order(r, start, end);
    if r.u8(SPLIT) != 0 || full {
        let x = if !full && r.u32(VIEW_INDEX) != 0 {
            320
        } else {
            0
        };
        prefix(r, head, 16, x, 0);
        prefix(r, head, 8, if full { 640 } else { 320 }, 480);
    }
    r.set_u32(CURSOR, start);
    display.lock(r);
    if visible(r) {
        display.draw(r, head);
    }
    display.unlock(r);
    reset(r);
}

pub fn view(r: Records<'_>, display: &impl Display, slot: u32) {
    r.set_u32(CAMERA_INDEX, slot);
    packets(r, display, false);
    // Unlock may have changed the local role or number of cameras.
    let next = r.u32(VIEW_INDEX).wrapping_add(1);
    let wrap = (next as i32) >= (r.u32(PLAYER_COUNT) as i32);
    r.set_u32(VIEW_INDEX, if wrap { 0 } else { next });
}

//! Tables owned by one visit. A number of model and terrain records
//! share backing storage, so preserve allocation and teardown order.
#![forbid(unsafe_code)]
use super::codes;
use crate::catalogue::models::POINT_CAPACITY;
use crate::mission::phase::LOADOUT;
use crate::sprites::{
    LAST_GC,
    palette::{ANIMATIONS, PAGE, PALETTES},
};
use crate::{
    actors::{SESSION, Scheduler, orders, props},
    camera::{self, View},
    catalogue::{admission, descriptors, graphs, sequences},
    fragments,
    records::Records,
    regions, schedule, sprites,
    weapons::{ammo, cadence},
};

pub const RESULTS: u32 = 0x4996d4;
pub const INPUT: u32 = 0x4996c0;
use crate::mission::phase::{FROZEN, PAUSED};
pub const ROLE: u32 = 0x511fa0;
pub const NOTICE: u32 = 0x4996cc;
pub const MODEL_POINTS: u32 = 0x4a0f58;
pub const MODEL_CLIP: u32 = 0x4a074c;
pub const UV_SHIFT: u32 = 0x4a0750;
const PATH: u32 = 0x499668;
const MAPPED: u32 = 0x511fa8;
use crate::scripts::BYTES as SCRIPT_BYTES;
pub(crate) const PALETTE: u32 = 0x50e380;
use crate::effects::dome::MASK_BUFFER as DOME_MASK;
const FRAGMENTS: u32 = 0x4a2900;
const PARTS: u32 = 200;
const PART_BYTES: u32 = 88;
use crate::hud::font::{self, COUNT as FONT_COUNT};
const FONT_SOURCE: u32 = font::FONTS + font::SOURCE;

pub fn prepare(r: Records<'_>, archive: u32) {
    for field in [0x511fb0, RESULTS, INPUT + 4, INPUT] {
        r.set_u32(field, 0);
    }
    r.set_u8(FROZEN, 0);
    r.set_u32(0x511fb4, 0);
    let loadout = r.u32(r.u32(SESSION) + LOADOUT);
    let id = match loadout {
        0 => 26,
        1 => 28,
        2 => 29,
        3 => 30,
        5 => 50,
        _ => 0,
    };
    r.set_u32(MAPPED, id);
    r.set_u32(camera::GUIDE, 0);
    r.set_u32(PATH, archive);
}

pub fn reset_slots(r: Records<'_>, reset_queue: impl FnOnce()) {
    r.clear(SCRIPT_BYTES, 128);
    r.clear_player(0);
    r.set_u32(PAUSED, 0);
    reset_queue();
    r.clear_player(1);
}

pub fn catalogues(r: Records<'_>) {
    r.set_u32(ammo::COUNT, 0);
    r.set_u32(descriptors::HEAD, 0);
    r.set_u32(descriptors::TAIL, 0);
}

pub fn local(r: Records<'_>) -> bool {
    (r.u32(ROLE) as i32) < 0
}

pub fn start_notice(r: Records<'_>) {
    r.set_u32(NOTICE, u32::MAX);
}

pub fn reset_weapons(r: Records<'_>) {
    r.set_u16(codes::OVERRIDE, 0);
    r.set_u32(cadence::COUNT, 0);
}

fn palette(r: Records<'_>, actors: &Scheduler) {
    // Slot zero stays clear. Three entries are visible before the
    // scheduler reset, the other 28 become available immediately after.
    const COLOURS: [u32; 31] = [
        0x00f800, 0xf8000000, 0x00f80000, 0xf8f80000, 0x00f8f800, 0xf800f800, 0xf8f8f800,
        0x0078f800, 0x007800, 0x78000000, 0x00780000, 0x78780000, 0x00787800, 0x78007800,
        0x78787800, 0x00387800, 0x00f800, 0xf8000000, 0x00f80000, 0x8080f800, 0xf8807000,
        0x80f88000, 0x0000f800, 0xf8000000, 0x00f80000, 0xf8f80000, 0x00f8f800, 0xf800f800,
        0xf8f8f800, 0x0078f800, 0x78787800,
    ];
    r.set_u32(descriptors::RPNS_BASE, 0);
    r.set_u32(PALETTE, 0);
    let publish = |i: usize| r.set_u32(PALETTE + 4 * (i as u32 + 1), COLOURS[i]);
    let early = [2, 18, 24];
    for i in early {
        publish(i);
    }
    actors.begin(r);
    for i in 0..COLOURS.len() {
        if !early.contains(&i) {
            publish(i);
        }
    }
    r.set_u8(admission::FLIGHT_FIELD_PENDING, 1);
}

pub fn begin(r: Records<'_>, actors: &Scheduler, allocate: impl Fn(u32) -> u32) {
    View::reset(r);
    palette(r, actors);
    r.set_u32(0x511fc4, 0);
    r.set_u32(0x4a05a8, 0);
    schedule::reset(r);
    // The first word counts occupied entries, followed by 128 order keys.
    let table = allocate(4 + 128 * 4);
    r.set_u32(orders::TABLE, table);
    r.set_u32(table, 0);
    r.set_u32(graphs::COUNT, 0);
    r.set_u32(DOME_MASK, allocate(1024));
    r.set_u32(MODEL_POINTS, allocate(8 * POINT_CAPACITY));
    r.set_u32(MODEL_CLIP, allocate(POINT_CAPACITY));
    r.set_u16(UV_SHIFT, 0);
}

fn begin_fragments(r: Records<'_>, allocate: impl Fn(u32) -> u32) {
    r.set_u32(fragments::COUNT, 0);
    let base = allocate(PARTS * PART_BYTES);
    r.set_u32(fragments::FREE, base);
    r.set_u32(FRAGMENTS, base);
    if base == 0 {
        return;
    }
    r.clear(base, (PARTS * PART_BYTES) as usize);
    for index in 0..PARTS - 1 {
        let node = base + index * PART_BYTES;
        r.set_u32(node + fragments::NEXT, node + PART_BYTES);
    }
}

pub fn entities(r: Records<'_>, allocate: impl Fn(u32) -> u32, slots: impl Fn(u32, u32) -> u32) {
    for field in [
        LAST_GC,
        sequences::TYPE_COUNT,
        sequences::BITMAPS,
        sprites::GRID,
    ] {
        r.set_u32(field, 0);
    }
    let sprites = slots(384, 68);
    r.set_u32(ANIMATIONS, 0);
    r.set_u32(sprites::POOL, sprites);
    for field in [sprites::DEFINITIONS, PALETTES, PAGE, 0x4a1404, props::GRID] {
        r.set_u32(field, 0);
    }
    r.set_u32(props::POOL, slots(250, 92));
    let audio = allocate(260);
    r.set_u32(props::AUDIO, audio);
    r.set_u32(audio, u32::MAX);
    r.set_u32(regions::HEAD, 0);
    begin_fragments(r, allocate);
}

pub fn release_fragments(r: Records<'_>, free: impl Fn(u32)) {
    free(r.u32(FRAGMENTS));
    r.set_u32(FRAGMENTS, 0);
}

fn optional(r: Records<'_>, field: u32, free: &impl Fn(u32)) {
    let key = r.u32(field);
    if key != 0 {
        free(key);
    }
}

pub fn release_pyramid(r: Records<'_>, free: impl Fn(u32)) {
    let definitions = r.u32(sprites::DEFINITIONS);
    if definitions != 0 {
        let count = r.u32(sprites::COUNT) as i32;
        for i in (0..count).rev() {
            free(r.u32(definitions + 4 * i as u32));
        }
        free(definitions);
        r.set_u32(sprites::DEFINITIONS, 0);
    }
    r.set_u32(sprites::COUNT, 0);
    for field in [PALETTES, PAGE] {
        optional(r, field, &free);
        r.set_u32(field, 0);
    }
}

pub fn release_entities(r: Records<'_>, free: impl Fn(u32), end_terrain: impl FnOnce(Records<'_>)) {
    schedule::reset(r);
    release_pyramid(r, &free);
    optional(r, ANIMATIONS, &free);
    r.set_u32(ANIMATIONS, 0);
    for (pool, grid) in [(sprites::POOL, sprites::GRID), (props::POOL, props::GRID)] {
        free(r.u32(pool));
        r.set_u32(pool, 0);
        optional(r, grid, &free);
        r.set_u32(grid, 0);
    }
    optional(r, props::AUDIO, &free);
    let mut node = r.u32(regions::HEAD);
    while node != 0 {
        let next = r.u32(node + regions::NEXT);
        free(node);
        node = next;
    }
    r.set_u32(regions::HEAD, 0);
    for field in [DOME_MASK, MODEL_POINTS, MODEL_CLIP] {
        free(r.u32(field));
    }
    end_terrain(r);
    let mut font = 0;
    while font < r.u32(FONT_COUNT) as i32 {
        free(r.u32(FONT_SOURCE + font as u32 * font::STRIDE));
        font += 1;
    }
    View::release(r, free);
}

pub fn end(r: Records<'_>, free: impl Fn(u32)) {
    r.set_u32(ammo::COUNT, 0);
    free(r.u32(orders::TABLE));
    r.set_u32(cadence::COUNT, 0);
}

#[cfg(test)]
mod tests;

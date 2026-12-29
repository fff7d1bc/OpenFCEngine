//! Build the draw lists and the collision grid from one active roster.
//! The visibility mask uses the nearest bounding edge. The collision
//! grid uses the center, even for an actor admitted outside both views.
#![forbid(unsafe_code)]
use super::{
    Actor, Records, SESSION,
    active::{Extent, participants},
    pairs,
};
use crate::actors::fields;
use crate::contacts::contact_ring;
use crate::mission::phase::ASSAULT;

use crate::actors::PLAYER_COUNT;
pub(crate) const FULL_WIDTH: u32 = 0x4a3038;
pub(crate) const FULL_HEIGHT: u32 = 0x4a303c;
use crate::terrain::GRID as TERRAIN;
pub(crate) const CELLS: u32 = 0x4a31b0;
const NODES: u32 = 0x4a31b8;
pub(crate) const LISTS: u32 = 0x4a31a0;
const COUNTS: u32 = 0x4a3ac0;
pub(crate) const CENTERS: u32 = 0x4a39b8;
pub(crate) const ORIGINS: u32 = 0x4a3b00;
pub(crate) const FIELDS: u32 = 0x50dc80;
const TILES: u32 = 5;
const SIDE: u32 = TILES * 4;
const SKIP_GRID: u32 = 4;
const INCLUDE_HIDDEN: u32 = 0x100;
const PROXY: u8 = 18;
const LIST_LIMIT: i32 = 256;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
struct Area {
    z: u32,
    x: u32,
    width: u32,
    height: u32,
}

impl Area {
    fn cameras(origin: u32, split: bool) -> Self {
        let [z, x, z2, x2] = origin.to_le_bytes().map(|n| u32::from(n) * 4);
        if !split {
            return Self {
                z,
                x,
                width: SIDE,
                height: SIDE,
            };
        }
        Self {
            z: z.min(z2),
            x: x.min(x2),
            width: SIDE + z.abs_diff(z2),
            height: SIDE + x.abs_diff(x2),
        }
    }
    fn for_tick(r: Records<'_>, split: bool) -> Self {
        if r.u32(r.u32(SESSION) + super::SESSION_MODE) != ASSAULT {
            return Self::cameras(r.u32(ORIGINS), split);
        }
        // The variable border applies twice to width. Height always
        // loses sixteen cells, even on maps with a different border.
        let border = r.u32(r.u32(TERRAIN) + 24).wrapping_mul(4).wrapping_sub(4);
        Self {
            z: border,
            x: border,
            width: r.u32(FULL_WIDTH).wrapping_sub(border.wrapping_mul(2)),
            height: r.u32(FULL_HEIGHT).wrapping_sub(16),
        }
    }
    fn cell(self, x: i32, z: i32) -> Option<u32> {
        let col = (z >> 15).wrapping_sub(self.z as i32);
        let row = (x >> 15).wrapping_sub(self.x as i32);
        if !(0..self.width as i32).contains(&col) || !(0..self.height as i32).contains(&row) {
            return None;
        }
        Some(row as u32 * self.width + col as u32)
    }
}

fn edge(point: i32, eye: i32, radius: i32) -> i32 {
    let delta = point.wrapping_sub(eye);
    if delta.wrapping_abs() <= radius {
        eye
    } else if delta > 0 {
        point.wrapping_sub(radius)
    } else {
        point.wrapping_add(radius)
    }
}

fn bit(x: i32, z: i32) -> u32 {
    0x8000 >> (((x >> 15) & 3) * 4 + ((z >> 15) & 3))
}

#[derive(Clone, Copy)]
struct Camera {
    view: u32,
    x: i32,
    z: i32,
    origin: u16,
    list: u32,
    count: i32,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
enum Visibility {
    Hidden,
    SameTile,
    Exact,
}

impl Camera {
    fn at(r: Records<'_>, view: u32) -> Self {
        Self {
            view,
            z: r.u32(CENTERS + view * 8) as i32,
            x: r.u32(CENTERS + view * 8 + 4) as i32,
            origin: r.u16(ORIGINS + 2 * view),
            list: r.u32(LISTS + 4 * view),
            count: r.u32(COUNTS + 4 * view) as i32,
        }
    }
    fn visible(
        self,
        r: Records<'_>,
        actor: Actor,
        x: i32,
        z: i32,
        radius: i32,
        split: bool,
    ) -> Visibility {
        if actor.class(r) == PROXY && (!split || actor.proxy_slot(r) == self.view) {
            return Visibility::Exact;
        }
        let x = edge(x, self.x, radius);
        let z = edge(z, self.z, radius);
        let origin = if split {
            r.u16(ORIGINS + 2 * self.view)
        } else {
            self.origin
        };
        let [oz, ox] = origin.to_le_bytes();
        let row = ((x >> 17) - i32::from(ox)) as u32;
        let col = ((z >> 17) - i32::from(oz)) as u32;
        if row >= TILES || col >= TILES {
            return Visibility::Hidden;
        }
        let mask = r.u32(FIELDS + 20 * ((self.view * TILES + row) * TILES + col));
        if mask & bit(x, z) != 0 {
            Visibility::Exact
        } else if mask != 0 {
            Visibility::SameTile
        } else {
            Visibility::Hidden
        }
    }
    fn admit(&mut self, r: Records<'_>, actor: Actor, split: bool) -> bool {
        if self.count >= LIST_LIMIT {
            return false;
        }
        let head = if split {
            r.u32(LISTS + 4 * self.view)
        } else {
            self.list
        };
        r.set_u32(
            head.wrapping_add((self.count as u32).wrapping_mul(4)),
            actor.key(),
        );
        self.count += 1;
        true
    }
}

impl Actor {
    fn proxy_slot(self, r: Records<'_>) -> u32 {
        let body = r.u32(self.key() + crate::actors::pilots::OWNER);
        u32::from(r.u8(r.u32(body + 172) + 193))
    }
}

/// A cell stores a byte index. Each node stores a full link. Do not mask
/// the write address at 256, where the original storage meets the cached
/// camera centers. Both cameras were sampled before insertion started.
fn node(index: u32) -> u32 {
    NODES + index * 8
}

fn insert(r: Records<'_>, offset: u32, actor: Actor, index: u32) {
    let cell = r.u32(CELLS) + offset;
    let old = r.u8(cell);
    r.set_u8(cell, index as u8);
    let at = node(index);
    r.set_u32(at, actor.key());
    r.set_u32(at + 4, if old != 0 { node(u32::from(old)) } else { 0 });
}

fn collect(r: Records<'_>, area: Area, split: bool) {
    let mut views = [Camera::at(r, 0), Camera::at(r, 1)];
    let views = &mut views[..1 + usize::from(split)];
    let mut next = 1;
    'participants: for actor in participants(r, Extent::Initial) {
        let shape = actor.shape();
        let [x, _, z] = shape.center(r);
        let radius = shape.volume_radius(r);
        let mut visible = false;
        for camera in &mut *views {
            let visibility = camera.visible(r, actor, x, z, radius, split);
            visible |= visibility == Visibility::Exact;
            // View two may draw an entire occupied tile. Physics still
            // requires the exact bit in either view unless forced.
            let draw = visibility == Visibility::Exact
                || (camera.view == 1 && visibility == Visibility::SameTile);
            if draw && !camera.admit(r, actor, split) {
                continue 'participants;
            }
        }
        let flags = actor.flags(r);
        if flags & SKIP_GRID == 0
            && (visible || flags & INCLUDE_HIDDEN != 0)
            && let Some(offset) = area.cell(x, z)
        {
            insert(r, offset, actor, next);
            next += 1;
        }
    }
    for camera in views {
        r.set_u32(COUNTS + 4 * camera.view, camera.count as u32);
    }
}

fn head(r: Records<'_>, cell: u32) -> Option<u32> {
    let index = r.u8(cell);
    (index != 0).then(|| node(u32::from(index)))
}

fn visit(r: Records<'_>, area: Area, events: &mut impl pairs::Events) {
    let base = r.u32(CELLS);
    let width = area.width;
    for row in 0..area.height {
        for col in 0..width {
            let cell = base + row * width + col;
            let Some(first) = head(r, cell) else { continue };
            pairs::compare(r, events, first, None);
            // Load each neighbor only after every previous response.
            // A pair on the boundary is visited once, in this order.
            let mut neighbor = |at| {
                if let Some(other) = head(r, at) {
                    pairs::compare(r, events, first, Some(other));
                }
            };
            if col + 1 < width {
                neighbor(cell + 1);
            }
            if row + 1 < area.height {
                let below = cell + width;
                neighbor(below);
                if col + 1 < width {
                    neighbor(below + 1);
                }
                if col > 0 {
                    neighbor(below - 1);
                }
            }
        }
    }
}

pub fn prepare(r: Records<'_>, events: &mut impl pairs::Events) {
    r.set_u32(COUNTS + 4, 0);
    r.set_u32(COUNTS, 0);
    let split = r.u32(PLAYER_COUNT) != 1;
    let area = Area::for_tick(r, split);
    // The cell array is cleared in whole 32-bit words.
    r.clear(
        r.u32(CELLS),
        (area.height.wrapping_mul(area.width) & !3) as usize,
    );
    collect(r, area, split);
    for slot in 0..2 {
        r.set_u8(contact_ring(slot), 0);
    }
    visit(r, area, events);
}

/// Query the active roster without admitting anything to the contact grid.
/// The two views use different admission rules. Consult the actual draw
/// list for the requested slot instead of guessing which rule applied.
pub(crate) fn missing_models(
    r: Records<'_>,
    slot: u32,
    mut in_view: impl FnMut(i32, i32, u32) -> bool,
    mut visit: impl FnMut(Actor),
) {
    let camera = Camera::at(r, slot);
    if !(0..LIST_LIMIT).contains(&camera.count) {
        return;
    }
    let mut keys = [0; LIST_LIMIT as usize];
    let drawn = &mut keys[..camera.count as usize];
    for (i, key) in drawn.iter_mut().enumerate() {
        *key = r.u32(camera.list + 4 * i as u32);
    }
    for actor in participants(r, Extent::Initial) {
        if drawn.contains(&actor.key()) {
            continue;
        }
        let shape = actor.shape();
        let [x, _, z] = shape.center(r);
        let radius = shape.volume_radius(r);
        let x = edge(x, camera.x, radius);
        let z = edge(z, camera.z, radius);
        if in_view(x >> 17, z >> 17, bit(x, z)) {
            visit(actor);
        }
    }
}

/// The model pass takes its count and list once. It can replace either
/// before shadows are cast. Entries within each list remain live.
pub fn draw(
    r: Records<'_>,
    slot: u32,
    mut model: impl FnMut(Actor),
    mut shadow: impl FnMut(crate::contacts::Shape),
) {
    let visible = || {
        let list = r.u32(LISTS + 4 * slot);
        let count = r.u32(COUNTS + 4 * slot) as i32;
        (0..count).filter_map(move |i| Actor::at(r.u32(list + 4 * i as u32)))
    };
    for actor in visible() {
        model(actor);
    }
    for actor in visible() {
        if actor.flags(r) & 32 == 0 && r.u8(actor.key() + fields::DRAW_FLAGS) & 16 != 0 {
            shadow(actor.shape());
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn drawing_reads_replaced_entries_then_uses_a_fresh_list_for_shadows() {
        fixture(0x410000, 0x100000, |r| {
            const OLD: u32 = 0x420000;
            const NEW: u32 = 0x421000;
            const FIRST: u32 = 0x430000;
            const NEXT: u32 = 0x431000;
            const OTHER: u32 = 0x432000;
            r.set_u32(LISTS + 4, OLD);
            r.set_u32(COUNTS + 4, 2);
            r.set_u32(OLD, FIRST);
            r.set_u32(OLD + 4, FIRST);
            r.set_u32(NEW, FIRST);
            r.set_u32(NEW + 4, NEXT);
            r.set_u32(NEW + 8, OTHER);
            r.set_u32(FIRST + 36, 32);
            r.set_u8(FIRST + 114, 16);
            r.set_u8(OTHER + 114, 16);
            let mut seen = Vec::new();
            let mut shadows = Vec::new();
            draw(
                r,
                1,
                |actor| {
                    seen.push(actor.key());
                    r.set_u32(OLD + 4, NEXT);
                    r.set_u32(LISTS + 4, NEW);
                    r.set_u32(COUNTS + 4, 3);
                },
                |shape| shadows.push(shape.key()),
            );
            assert_eq!(seen, [FIRST, NEXT]);
            assert_eq!(shadows, [OTHER + 40]);
            r.set_u32(COUNTS + 4, u32::MAX);
            draw(r, 1, |_| panic!(), |_| panic!());
        })
    }

    #[test]
    fn union_has_room_for_both_viewports() {
        for a in 0..=255u32 {
            for b in 0..=255u32 {
                let origin = a | b << 8 | b << 16 | a << 24;
                assert_eq!(
                    Area::cameras(origin, false),
                    Area {
                        z: a * 4,
                        x: b * 4,
                        width: 20,
                        height: 20
                    }
                );
                let border = a.min(b) * 4;
                let size = a.max(b) * 4 + 20 - border;
                assert_eq!(
                    Area::cameras(origin, true),
                    Area {
                        z: border,
                        x: border,
                        width: size,
                        height: size
                    }
                );
            }
        }
        let area = Area::cameras(0x01280411, true);
        assert_eq!(
            area,
            Area {
                z: 68,
                x: 4,
                width: 112,
                height: 32
            }
        );
        let area = Area::cameras(0x070b, false);
        let x = (8 << 17) + (2 << 15);
        let z = (14 << 17) + (1 << 15);
        assert_eq!(area.cell(x, z), Some(6 * 20 + 13));
        assert_eq!(area.cell(-32769, 0), None);
        assert_eq!(area.cell(12 << 17, z), None);
        assert_eq!(bit(x, z), 0x40);
    }

    #[test]
    fn outer_edge_and_subcell_boundaries() {
        for point in -32..=32 {
            for camera in -31..=31 {
                for radius in 0..=16 {
                    assert_eq!(
                        edge(point, camera, radius),
                        camera.clamp(point - radius, point + radius)
                    );
                }
            }
        }
        assert_eq!(edge(i32::MIN, 0, 1), 0);
        assert_eq!(edge(-1, 0, 0), -1);
        for x in 0..16 {
            for z in 0..16 {
                let mask = 0x8000 >> ((x % 4) * 4 + z % 4);
                assert_eq!(bit(x << 15, z << 15), mask);
                assert_eq!(bit((x << 15) + 32767, (z << 15) + 32767), mask);
            }
        }
        assert_eq!(node(1), 0x4a31c0);
        assert_eq!(node(256), CENTERS);
    }

    #[test]
    fn assault_insets_match_the_settings_of_the_current_level() {
        fixture(0x400000, 0x130000, |r| {
            r.set_u32(SESSION, 0x403000);
            r.set_u32(0x403000 + 92, ASSAULT);
            r.set_u32(TERRAIN, 0x408000);
            r.set_u32(0x408000 + 24, 4);
            r.set_u32(FULL_WIDTH, 52);
            r.set_u32(FULL_HEIGHT, 60);
            let area = Area::for_tick(r, true);
            assert_eq!(
                area,
                Area {
                    z: 12,
                    x: 12,
                    width: 28,
                    height: 44
                }
            );
            assert_eq!(area.cell(12 << 15, 12 << 15), Some(0));
            assert_eq!(area.cell(55 << 15, 39 << 15), Some(28 * 44 - 1));
            assert_eq!(area.cell(56 << 15, 39 << 15), None);
        })
    }

    struct Alone;
    impl pairs::Events for Alone {
        fn accepts(&mut self, _: Actor, _: u32, _: Actor) -> bool {
            panic!("one actor cannot form a pair")
        }
        fn hit(&mut self, _: Actor, _: u32, _: Actor, _: u32) {
            panic!("unexpected collision")
        }
    }

    #[test]
    fn wider_models_are_read_only_and_respect_each_slots_actual_list() {
        fixture(0x400000, 0x130000, |r| {
            let gun = Actor::at(0x405000).unwrap();
            let base = Actor::at(0x406000).unwrap();
            r.set_u32(SESSION, 0x403000);
            r.set_u32(PLAYER_COUNT, 2);
            r.set_u32(CELLS, 0x400000);
            r.set_u32(LISTS, 0x410000);
            r.set_u32(LISTS + 4, 0x411000);
            r.active().set_count(2);
            // Same placement, different radii. The nearer edges straddle
            // the subcell boundary. View two admits the whole tile.
            for (i, actor, radius) in [(0, gun, 110), (1, base, 90)] {
                r.active().set(i, Some(actor));
                r.set_u32(actor.key() + fields::ID, i + 1);
                r.set_u32(actor.shape().key() + crate::contacts::CENTER, 32768 + 100);
                r.set_u32(actor.shape().key() + crate::contacts::VOLUME_RADIUS, radius);
            }
            r.set_u32(FIELDS, 0x8000);
            r.set_u32(FIELDS + 20 * TILES * TILES, 0x8000);
            prepare(r, &mut Alone);
            let collect = |slot, mask| {
                let mut out = Vec::new();
                missing_models(
                    r,
                    slot,
                    |x, z, bit| x == 0 && z == 0 && mask & bit != 0,
                    |actor| out.push(actor),
                );
                out
            };
            assert!(collect(0, 0x8000).is_empty());
            assert_eq!(collect(0, 0x8800), [base]);
            assert!(collect(1, 0x8800).is_empty());
            assert_eq!(r.u32(COUNTS), 1);
            assert_eq!(r.u32(COUNTS + 4), 2);
            assert_eq!(r.u32(0x410000), gun.key());
            assert_eq!(r.u32(FIELDS), 0x8000);
            assert_eq!(r.u32(node(1)), gun.key());
            r.set_u32(base.key() + fields::ID, 0);
            assert!(collect(0, 0xffff).is_empty());
        });
    }

    #[test]
    fn a_tile_in_view_two_can_draw_without_enabling_contact() {
        fixture(0x400000, 0x130000, |r| {
            let actor = Actor::at(0x405000).unwrap();
            r.set_u32(SESSION, 0x403000);
            r.set_u32(PLAYER_COUNT, 2);
            r.set_u32(CELLS, 0x400000);
            r.set_u32(LISTS, 0x410000);
            r.set_u32(LISTS + 4, 0x411000);
            r.active().set_count(1);
            r.active().set(0, Some(actor));
            r.set_u32(actor.key() + 8, 17);
            let second = FIELDS + 20 * TILES * TILES;
            r.set_u32(FIELDS, 0x4000);
            r.set_u32(second, 0x4000);
            prepare(r, &mut Alone);
            assert_eq!(r.u32(COUNTS), 0);
            assert_eq!(r.u32(COUNTS + 4), 1);
            assert_eq!(r.u32(0x411000), actor.key());
            assert_eq!(r.u8(0x400000), 0);
            for flags in 0..512 {
                actor.set_flags(r, flags);
                for visible in [false, true] {
                    r.set_u32(second, if visible { 0x8000 } else { 0x4000 });
                    prepare(r, &mut Alone);
                    let admit = if visible {
                        flags & 4 == 0
                    } else {
                        flags & 0x104 == 0x100
                    };
                    assert_eq!(r.u8(0x400000), u8::from(admit));
                }
            }
        });
    }
}

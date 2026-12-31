//! Actor and player beams share aiming and drawing. Weapon reach clamps
//! only a scattered actor shot. A wall replaces the endpoint but leaves
//! the original impact and source effects available for placement.
use super::{area::Impact, *};
use crate::geometry::{dot, inverse_root, product, sincos};
use core::array::from_fn;

mod special;
pub use special::{Player, special};
#[cfg(test)]
mod tests;

const STRAND: u8 = 11;
const SEGMENT: u8 = 12;
const POINT: u8 = 14;
const POINT_EFFECT: u32 = 26;
const SPREAD: u32 = 14;

#[repr(C)]
pub struct Style {
    pub(crate) segments: i16,
    pub(crate) rows: i16,
    pub(crate) color: [u8; 3],
    pub(crate) duration: i16,
    pub(crate) amplitude: i16,
    pub(crate) motion: i16,
    pub(crate) interval: i16,
    pub(crate) repeats: i8,
    pub(crate) damage: u16,
    pub(crate) flags: u16,
}

impl Style {
    pub const LINK: Self = Self::new(32, [127, 127, 255], 682, 16384, -12288);

    pub const fn new(
        segments: i16,
        color: [u8; 3],
        duration: i16,
        amplitude: i16,
        motion: i16,
    ) -> Self {
        Self {
            segments,
            rows: 1,
            color,
            duration,
            amplitude,
            motion,
            interval: 0,
            repeats: 0,
            damage: 0,
            flags: 1,
        }
    }

    pub(crate) fn custom(r: Records<'_>, key: u32) -> Self {
        Self {
            segments: r.u16(key + 54) as i16,
            rows: r.u16(key + 56) as i16,
            color: from_fn(|i| r.u8(key + 59 + i as u32)),
            duration: r.u16(key + 62) as i16,
            amplitude: r.u16(key + 64) as i16,
            motion: r.u16(key + 66) as i16,
            interval: r.u16(key + 68) as i16,
            ..Self::LINK
        }
    }
}

const _: () = {
    use core::mem::{align_of, offset_of, size_of};
    assert!(size_of::<Style>() == 22 && align_of::<Style>() == 2);
    assert!(offset_of!(Style, duration) == 8 && offset_of!(Style, damage) == 18);
};

pub trait Host: Shots {
    fn draw(&self) -> u32;
    fn wall(&self, r: Records<'_>, origin: Vec3, end: Vec3) -> Option<Vec3>;
    fn impact(&self, r: Records<'_>, handler: u32, target: Actor, hit: Impact);
    fn point(&self, r: Records<'_>, shot: area::ribbon::Shot);
    fn fixed(&self, r: Records<'_>, point: Vec3, width: u16) -> u32;
    fn attached(&self, r: Records<'_>, actor: Actor, width: u16) -> u32;
    fn strand(&self, r: Records<'_>, head: u32, tail: u32, style: Style);
}

pub(super) fn impact(
    r: Records<'_>,
    host: &impl Host,
    source: Actor,
    target: Actor,
    amount: u32,
    kind: u8,
) {
    let hit = Impact {
        id: u32::from(source.number(r)),
        source: source.key(),
        amount: r.u16(amount),
        kind,
    };
    host.impact(r, target.handler(r), target, hit);
}

#[derive(Clone, Copy)]
enum Source {
    Actor(u32),
    Player,
}

impl Source {
    fn definition(self, r: Records<'_>, config: u32) -> Option<u32> {
        let id = r.u8(config + SOURCE_EFFECT);
        if id == 0 {
            return None;
        }
        let bank = if matches!(self, Self::Player) {
            0x511000
        } else {
            0x510c00
        };
        let key = r.u32(bank + 4 * u32::from(id));
        (key != 0 && r.u8(key + 4) == 0x58).then_some(key)
    }

    fn radius(self, r: Records<'_>, config: u32, custom: Option<u32>, target: Actor) -> i32 {
        if matches!(self, Self::Actor(_)) || custom.is_none() {
            let spread = r.u16(config + SPREAD) as i16;
            if spread != 0 {
                return i32::from(spread);
            }
        }
        if let Some(key) = custom {
            let size = r.u16(key + 52) as i16;
            if size >= 0 {
                return i32::from(size) << 4;
            }
            if matches!(self, Self::Player) {
                return target.shape().volume_radius(r) >> 1;
            }
        }
        area::radius(r, target) >> 1
    }
}

struct Beam {
    origin: Vec3,
    point: Vec3,
    custom: Option<u32>,
    source_effect: u8,
    show_hit: bool,
}

fn forward(direction: i32, length: i32) -> i32 {
    (direction >> 4).wrapping_mul(length) >> 8
}

fn beyond(square: i32, reach: i16) -> bool {
    let length = i32::from(reach);
    (square & !15) > (((length * length) >> 8) & !15)
}

// Planar components shed two bits before the wrapped product. The
// height component retains the full second sine through the final scale.
fn scatter(radius: i32, (sine, cosine): (i32, i32), (z, plane): (i32, i32)) -> Vec3 {
    let planar = |axis: i32| (axis >> 2).wrapping_mul(plane >> 2) >> 12;
    [planar(sine), planar(cosine), z].map(|x| product(radius, x))
}

fn tail_width(r: Records<'_>, key: u32, width: u16) -> u16 {
    if r.u8(key + 74) & 8 == 0 { width } else { 0 }
}

impl Beam {
    fn new(r: Records<'_>, origin: Vec3, config: u32, custom: Option<u32>) -> Self {
        let code = custom.map_or(config + SOURCE_EFFECT, |key| key + 21);
        Self {
            origin,
            point: origin,
            custom,
            source_effect: r.u8(code),
            show_hit: false,
        }
    }

    fn aim(
        &mut self,
        r: Records<'_>,
        host: &impl Host,
        source: Source,
        config: u32,
        actor: Actor,
        target: Option<Actor>,
    ) -> Option<Actor> {
        let Some(target) = target else {
            let facing = match source {
                Source::Player => FACING,
                Source::Actor(_) => MOTION,
            };
            let reach = i32::from(r.u16(config + REACH) as i16);
            let direction = vector(r, actor.key() + facing);
            self.point = from_fn(|i| self.origin[i].wrapping_add(forward(direction[i], reach)));
            return None;
        };
        if let Some(key) = self.custom {
            let socket = r.u8(key + 30);
            if socket < 4 {
                self.point = host.socket(r, target.shape().key(), socket.into());
                return Some(target);
            }
        } else if matches!(source, Source::Player) && r.u8(config) == SEGMENT {
            self.point = target.shape().center(r);
            return Some(target);
        }

        let radius = source.radius(r, config, self.custom, target);
        let turn = || sincos(r, host.draw() as u16);
        let offset = scatter(radius, turn(), turn());
        let center = target.shape().center(r);
        let delta = area::delta(self.origin, center);
        self.show_hit = true;
        if let Source::Actor(weapon) = source {
            let square = dot(delta, delta);
            let reach = r.u16(r.u32(weapon) + REACH) as i16;
            if beyond(square, reach) {
                let scale = product(inverse_root(r, square), i32::from(reach) << 4);
                self.point = from_fn(|i| self.origin[i].wrapping_sub(product(scale, delta[i])));
                return None;
            }
        }
        let reverse = dot(delta, offset) < 0;
        self.point = from_fn(|i| {
            if reverse {
                center[i].wrapping_sub(offset[i])
            } else {
                center[i].wrapping_add(offset[i])
            }
        });
        Some(target)
    }

    fn draw(&self, r: Records<'_>, host: &impl Host, default_end: u16) {
        let width = self.custom.map_or(24, |key| r.u16(key + 72));
        let head = host.fixed(r, self.origin, width);
        let end = self
            .custom
            .map_or(default_end, |key| tail_width(r, key, width));
        let tail = host.fixed(r, self.point, end);
        let style = self.custom.map_or(Style::LINK, |key| Style::custom(r, key));
        host.strand(r, head, tail, style);
    }
}

pub(super) fn fire(
    r: Records<'_>,
    host: &impl Host,
    weapon: u32,
    actor: Actor,
    origin: Vec3,
    target: Option<Actor>,
    kind: u8,
) {
    let source = Source::Actor(weapon);
    let config = r.u32(weapon);
    let custom = if r.u8(config + cadence::ACTION) == STRAND {
        source.definition(r, config)
    } else {
        None
    };
    let mut beam = Beam::new(r, origin, config, custom);
    let target = beam.aim(r, host, source, config, actor, target);
    if let Some(wall) = host.wall(r, origin, beam.point) {
        beam.point = wall;
        beam.show_hit = true;
    } else if let Some(target) = target {
        impact(r, host, actor, target, r.u32(weapon) + AMOUNT, kind);
    }
    // A hit can replace the fire configuration before the visual pass.
    if r.u8(r.u32(weapon) + cadence::ACTION) == STRAND {
        beam.draw(r, host, 16);
    }
    if beam.show_hit {
        let id = r.u8(r.u32(weapon) + POINT_EFFECT);
        if id != 0 {
            let mut data = placement(beam.point, 4);
            data[0] = 768;
            host.effect(0, id, Some(&data), false);
        }
    }
    if beam.source_effect != 0 {
        let model = actor.shape().key();
        let socket = r.u8(weapon + cadence::SOCKET) as i8;
        let mut data = placement(host.socket(r, model, i32::from(socket) as u32), 101);
        data[0] = 768;
        data[17] = model;
        host.effect(0, beam.source_effect, Some(&data), false);
    }
}

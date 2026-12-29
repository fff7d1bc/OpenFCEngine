//! Rank by attenuation first. Only the sources that survive selection
//! need the rotation into listener space.
use super::{CENTER, Mix, Mixer, Records};
use crate::{
    actors::Actor,
    geometry::{Vec3, distance2, product, sincos},
    mission::level::ROLE,
};

pub(super) type Point = [i32; 2];
const RADIUS: i32 = 0x20000;

#[derive(Clone, Copy)]
pub(super) struct Emitter {
    pub point: Point,
    pub actor: u32,
    pub private: bool,
}
impl Emitter {
    pub fn new(point: Point, actor: u32) -> Self {
        Self {
            point,
            actor,
            private: false,
        }
    }
}

pub(super) fn player(r: Records<'_>, slot: usize) -> u32 {
    r.player_key(slot as u32)
}
pub(super) fn side(r: Records<'_>, actor: u32) -> usize {
    Actor::at(actor).map_or(2, |a| usize::from(a.player_slot(r)))
}
pub(super) fn position(r: Records<'_>, actor: u32) -> Point {
    if actor == 0 {
        return [0, 0];
    }
    [r.u32(actor + 80) as i32, r.u32(actor + 88) as i32]
}
pub(super) fn selected(r: Records<'_>) -> Option<usize> {
    (r.u8(crate::mission::phase::SPLIT) == 0 && r.u32(crate::actors::PLAYER_COUNT) == 2)
        .then(|| (r.u32(ROLE) & 1) as usize)
}
pub(super) fn opposite(r: Records<'_>, actor: u32) -> bool {
    actor != 0 && selected(r).is_some_and(|slot| side(r, actor) != slot)
}
pub(super) fn origin(r: Records<'_>, actor: u32) -> Point {
    if opposite(r, actor) {
        position(r, actor)
    } else {
        [0, 0]
    }
}

fn attenuation(distance: i32, master: u8, split: bool) -> u8 {
    // The product wraps as a 32-bit word before the signed shift.
    let distance = if split {
        distance.clamp(0, RADIUS)
    } else {
        distance
    };
    let master = i32::from(master);
    (master - (distance.wrapping_mul(master) >> 17)).clamp(0, master) as u8
}
fn half_pan(x: i32) -> i32 {
    (32 + (x >> 11)).clamp(0, 64)
}

#[derive(Clone, Copy, Default)]
struct Pose {
    point: Point,
    heading: u16,
}
impl Pose {
    fn delta(self, [x, z]: Point) -> Point {
        [x.wrapping_sub(self.point[0]), z.wrapping_sub(self.point[1])]
    }
    fn rotate(self, r: Records<'_>, [x, z]: Point) -> i32 {
        let (s, c) = sincos(r, self.heading);
        product(x, c).wrapping_sub(product(z, s))
    }
}

#[derive(Clone, Copy)]
pub(super) struct Levels {
    pub gain: u8,
    pub pan: u8,
    delta: Option<[Point; 2]>,
}

/// A voice keeps the output choice through speech ducking. A hidden voice
/// must stay silent even when the device's ordinary minimum gain is audible.
#[derive(Clone, Copy)]
pub(super) enum Output {
    Shared { gain: u8, pan: u8 },
    Local { gain: u8, pan: u8 },
    Silent,
}
impl Output {
    pub fn send(self, mixer: &impl Mixer, buffer: u32, duck: bool, start: Option<bool>) -> bool {
        let adjust = |gain: u8| (gain >> u32::from(duck)) as i8;
        match self {
            Self::Shared { gain, pan } => {
                if let Some(looped) = start
                    && !mixer.play(buffer, looped)
                {
                    return false;
                }
                mixer.levels(buffer, adjust(gain), pan as i8);
                true
            }
            Self::Local { gain, pan } => {
                mixer.focused(buffer, start, Some((adjust(gain), pan as i8)))
            }
            Self::Silent => mixer.focused(buffer, start, None),
        }
    }
}

pub(super) struct Listeners {
    pub count: u32,
    poses: [Pose; 2],
    pub effects: u8,
}
impl Listeners {
    pub const fn new() -> Self {
        Self {
            count: 0,
            poses: [Pose {
                point: [0, 0],
                heading: 0,
            }; 2],
            effects: 0,
        }
    }
    pub fn set(&mut self, slot: u32, [x, _, z]: Vec3, heading: u32) {
        if let Some(pose) = self.poses.get_mut(slot as usize) {
            // Rotation consumes only the low 12 bits of the signed remainder.
            *pose = Pose {
                point: [x, z],
                heading: heading as u16,
            };
        }
    }
    pub fn prepare(&self, r: Records<'_>, point: Point, actor: u32) -> Option<Levels> {
        let view = selected(r);
        let count = if view.is_some() { 1 } else { self.count };
        let mut levels = Levels {
            gain: self.effects,
            pan: CENTER,
            delta: None,
        };
        if point == [0, 0] {
            if count == 2 && actor != 0 {
                levels.pan = match side(r, actor) {
                    0 => 0,
                    1 => 127,
                    _ => CENTER,
                };
            }
            return Some(levels);
        }
        if !(1..=2).contains(&count) {
            return Some(levels);
        }
        let first = self.poses[view.unwrap_or(0)].delta(point);
        let distance = distance2(first[0], first[1]);
        let mut second = [0, 0];
        let split = count == 2;
        let other = if split {
            second = self.poses[1].delta(point);
            distance2(second[0], second[1])
        } else {
            RADIUS
        };
        if distance >= RADIUS && other >= RADIUS {
            return None;
        }
        levels.gain = attenuation(distance, self.effects, split);
        if split {
            levels.gain = levels.gain.max(attenuation(other, self.effects, true));
        }
        levels.delta = Some([first, second]);
        Some(levels)
    }
    fn single(&self, r: Records<'_>, view: usize, delta: Point) -> Output {
        let distance = distance2(delta[0], delta[1]);
        if distance >= RADIUS {
            return Output::Silent;
        }
        let x = self.poses[view].rotate(r, delta);
        Output::Local {
            gain: attenuation(distance, self.effects, false),
            pan: ((x >> 10) + 64).clamp(0, 127) as u8,
        }
    }
    pub fn at_actor(&self, r: Records<'_>, view: usize, actor: u32) -> Output {
        if actor == 0 || view >= self.count as usize {
            return Output::Silent;
        }
        let delta = self.poses[view].delta(position(r, actor));
        self.single(r, view, delta)
    }
    // Admission and source ranking always use the full mission's levels.
    // Only the device mix follows the local pilot in a paired visit.
    pub fn output(&self, r: Records<'_>, levels: Levels, source: Emitter) -> Output {
        if source.actor != 0
            && let Some(view) = r.focused()
        {
            if side(r, source.actor) == view as usize {
                return Output::Local {
                    gain: self.effects,
                    pan: CENTER,
                };
            }
            if source.private {
                return Output::Silent;
            }
            return self.at_actor(r, view as usize, source.actor);
        }
        self.pan(r, levels)
    }
    pub fn pan(&self, r: Records<'_>, mut levels: Levels) -> Output {
        if let Some([first, second]) = levels.delta.take() {
            let view = selected(r);
            if view.is_none()
                && self.count == 2
                && let Some(local) = r.focused()
            {
                let i = local as usize;
                return self.single(r, i, [first, second][i]);
            }
            let x = self.poses[view.unwrap_or(0)].rotate(r, first);
            let pan = if view.is_none() && self.count == 2 {
                half_pan(x) + half_pan(self.poses[1].rotate(r, second))
            } else {
                (x >> 10) + 64
            };
            levels.pan = pan.clamp(0, 127) as u8;
        }
        let Levels { gain, pan, .. } = levels;
        Output::Shared { gain, pan }
    }
    pub fn speech(&self, cx: &Mix<'_, impl Mixer>, actor: u32, duck: bool) -> Output {
        let mut output = if let Some(view) = cx.r.focused() {
            self.at_actor(cx.r, view as usize, actor)
        } else {
            let Some(levels) = self.prepare(cx.r, position(cx.r, actor), 0) else {
                return Output::Shared {
                    gain: 0,
                    pan: CENTER,
                };
            };
            self.pan(cx.r, levels)
        };
        if let Output::Shared { gain, .. } | Output::Local { gain, .. } = &mut output {
            let limit = if duck { 63 } else { 127 };
            *gain = (*gain + (*gain >> 2) + (*gain >> 1)).min(limit);
        }
        output
    }
}

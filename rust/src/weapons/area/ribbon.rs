//! Point shots test each leaf. Chains clip the entire segment, then keep
//! the first ten distinct actor keys for the lifetime of the request.
use super::{
    CHAIN_FLAGS, CHAINS, Effects, Impact, MINE, PLAYER, POINT_FLAGS, POINTS, RELEASE, SHOT, SOURCE,
    SPLIT, TARGET, delta, half, radius, store,
};
use crate::{
    actors::{
        Actor,
        active::{self, Extent},
    },
    contacts::vector,
    geometry::{self, Vec3, dot, folded_length, product, root_q16},
    records::Records,
    weapons::{
        MOTION, PLAYER_DATA, PLAYER_INDEX, SPEED,
        impact::{self, PROXY},
    },
};
use core::array::from_fn;

mod chain;

use crate::actors::PLAYER_COUNT;
use crate::effects::MODES;
pub(crate) const PENDING: u32 = 0x4a2cb4;
const FLOW: u32 = 0x4a2c60;

const REMAINING: u32 = 24;
const AMOUNT: u32 = 28;
const EFFECT: u32 = 30;
const HANDLER: u32 = 32;
const ORIGIN: u32 = 44;
const POINT_FLOW: u32 = 40;
const WALL_WAIT: u32 = 41;
const TARGET_COUNT: u32 = 42;
const TARGETS: u32 = 56;
const ENDING: u8 = 2;
const STOP_ON_HIT: u8 = 4;
const SKIP: u8 = 8;
const POINT_DURATION: u32 = 50;

const FX_FLAGS: u32 = 15;
const FX_MODE: u32 = 16;
const ATTACHMENT: u32 = 28;
const DEFINITION: u32 = 32;
const FX_METHOD: u32 = 36;
const FIRST_LEAF: u32 = 104;
const FLAGS: u32 = 142;
const SPACING: u32 = 144;
const VELOCITY: u32 = 154;
const POSITION: u32 = 4;
const RADIUS: u32 = 16;
const LIFE: u32 = 18;
const LEAF_FLAGS: u32 = 24;

pub trait Host: Effects {
    fn center(&mut self, r: Records<'_>, player: u32) -> Vec3;
    fn take(&mut self, r: Records<'_>, pool: u32) -> u32;
    fn request(
        &mut self,
        source: u32,
        code: u8,
        placement: Option<&[u32; 19]>,
        bank: bool,
        handler: u32,
    ) -> u32;
    fn timeout(&mut self, r: Records<'_>, handler: u32, owner: u32);
    fn trace(&mut self, r: Records<'_>, from: Vec3, to: Vec3) -> Option<Vec3>;
}

fn mark(r: Records<'_>, key: u32, flags: u8) {
    r.set_u8(key, r.u8(key) | flags);
}

fn square(v: Vec3) -> i32 {
    dot(v, v)
}

fn radius_square(radius: i32) -> i32 {
    radius.wrapping_mul(radius) >> 8
}

fn bank(r: Records<'_>, source: u32) -> bool {
    Actor::at(source).is_some_and(|actor| impact::player_bank(r, actor))
}

fn mode(r: Records<'_>, player: bool, code: u32) -> u32 {
    MODES + 4 * (256 * u32::from(player) + u32::from(r.u8(code)))
}

fn set_target(r: Records<'_>, node: u32, target: u32) {
    r.set_u32(node + TARGET, target);
    if let Some(target) = Actor::at(target) {
        r.set_u32(node + 16, target.id(r));
    }
}

pub struct Shot {
    pub source: u32,
    pub parent: u32,
    pub target: u32,
    pub model: u32,
    pub socket: u8,
    pub amount: u32,
}

impl Shot {
    pub fn start(self, r: Records<'_>, host: &mut impl Host) {
        let Self {
            source,
            parent,
            target,
            model,
            socket,
            amount,
        } = self;
        // The visibility callback runs for every view, even on a forced shot.
        let mut visible = socket != 0;
        let mut i = 0i32;
        while i < r.u32(PLAYER_COUNT) as i32 {
            let center = host.center(r, i as u32);
            let [x, y, z] = delta(vector(r, model + 52), center);
            visible |= folded_length([x, y, z]) < 2 * 65536;
            i += 1;
        }
        if !visible {
            return;
        }
        let mut node = r.u32(POINTS + 4);
        while node != 0 {
            if r.u32(node + SOURCE) == source && r.u8(node + POINT_FLAGS) & ENDING == 0 {
                r.set_u32(node + REMAINING, POINT_DURATION);
                set_target(r, node, target);
                return;
            }
            node = r.u32(node);
        }
        let node = host.take(r, POINTS);
        if node == 0 {
            return;
        }
        r.set_u32(node + 12, parent);
        r.set_u32(node + SOURCE, source);
        set_target(r, node, target);
        if let Some(source) = Actor::at(source) {
            r.set_u32(node + 20, source.id(r));
        }

        let mut place = [0u32; 19];
        if model != 0 {
            place[17] = model;
            place[18] = 64 << 8;
        }
        if (socket as i8) >= 0 {
            place[18] |= (32 << 8) | u32::from(socket);
            store(
                r,
                node + ORIGIN,
                crate::contacts::Shape::at(model).socket(r, socket.into()),
            );
        }
        let player = bank(r, source);
        let mode = mode(r, player, amount + 15);
        r.set_u8(mode, r.u8(mode) & !4);
        r.set_u32(node + 36, 8); // point attachment
        r.set_u32(node + HANDLER, node);
        r.set_u32(node + REMAINING, POINT_DURATION);
        let overrides = (place[18] != 0).then_some(&place);
        if host.request(source, r.u8(amount + 15), overrides, player, node + HANDLER) != 0 {
            r.set_u16(node + AMOUNT, r.u16(amount));
            r.set_u8(node + EFFECT, r.u8(amount + 14));
            r.set_u8(node + POINT_FLAGS, 0);
        } else {
            r.set_u8(node + POINT_FLAGS, RELEASE);
        }
    }
}

fn nearby(r: Records<'_>, actor: Actor, source: Actor) -> bool {
    let kind = actor.class(r);
    // Class 25 bypasses all exclusions except roster activity and box range.
    if kind != 25
        && (actor.number(r) == source.number(r)
            || actor.flags(r) & 0x80 != 0
            || actor.team(r) == source.team(r)
            || matches!(kind, SHOT | SPLIT | MINE))
    {
        return false;
    }
    delta(actor.shape().center(r), source.shape().center(r))
        .iter()
        .all(|x| x.wrapping_abs() < 0x10000)
}

fn project(dot: i32, scale: i32) -> i32 {
    (dot >> 4).wrapping_mul(scale) >> 12
}

fn flow(r: Records<'_>, owner: u32, origin: u32) -> u32 {
    let link = r.u32(owner + ATTACHMENT);
    let node = r.u32(r.u32(link + 72));
    let basis = if link == 0 { 0 } else { r.u32(link + 52) };
    let source = r.u32(node + SOURCE);
    if source == 0 || basis == 0 {
        r.set_u16(FLOW, 0);
        r.set_u16(FLOW + 2, 0);
        r.set_u16(FLOW + 4, r.u16(node + POINT_FLOW));
        return FLOW;
    }
    let speed = (r.u32(source + SPEED) << 4) as i32;
    let forward = || {
        project(
            dot(
                vector(r, r.u32(node + SOURCE) + MOTION),
                vector(r, basis + 28),
            ),
            speed,
        )
    };
    if let Some(target) = Actor::at(r.u32(node + TARGET)) {
        let direction = geometry::normalize(r, delta(target.shape().center(r), vector(r, origin)));
        for i in (0..3).rev() {
            let axis = vector(r, basis + 4 + 12 * i);
            let component = project(dot(direction, axis), half(r, node + POINT_FLOW));
            r.set_u16(FLOW + 2 * i, component as u16);
        }
        r.set_u16(FLOW + 4, r.u16(FLOW + 4).wrapping_add(forward() as u16));
    } else {
        let inherited = forward() as u16;
        r.set_u16(FLOW + 4, inherited);
        r.set_u16(FLOW + 2, 0);
        r.set_u16(FLOW, 0);
        r.set_u16(FLOW + 4, inherited.wrapping_add(r.u16(node + POINT_FLOW)));
    }
    FLOW
}

struct Request<'a> {
    r: Records<'a>,
    node: u32,
}

impl Request<'_> {
    fn source(&self) -> u32 {
        self.r.u32(self.node + SOURCE)
    }

    fn expire(&self, elapsed: u32) -> bool {
        let cell = self.node + REMAINING;
        let remaining = self.r.u32(cell) as i32;
        if remaining < 0 {
            return false;
        }
        let next = remaining.wrapping_sub(elapsed as i32);
        self.r.set_u32(cell, next as u32);
        next < 0
    }

    fn issue(&self, host: &mut impl Host, leaf: u32, point: Vec3) -> u32 {
        let mut place = [0u32; 19];
        place[0] = (half(self.r, leaf + RADIUS) << 4) as u32;
        place[4..7].copy_from_slice(&point.map(|x| x as u32));
        place[18] = 5 << 8;
        let player = bank(self.r, self.source());
        host.request(0, self.r.u8(self.node + EFFECT), Some(&place), player, 0)
    }

    fn point_contact(&self, host: &mut impl Host, actor: Actor, leaf: u32) {
        let r = self.r;
        let offset = delta(vector(r, leaf + POSITION), actor.shape().center(r));
        let reach = half(r, leaf + RADIUS) + radius(r, actor);
        if square(offset) >= radius_square(reach) {
            return;
        }
        let source = Actor::at(self.source()).expect("point source");
        host.impact(
            actor.handler(r),
            actor,
            Impact {
                id: u32::from(source.number(r)),
                source: source.key(),
                amount: r.u16(self.node + AMOUNT),
                kind: 2,
            },
        );
        // The recipient can change the request. Stop applies from the next leaf.
        r.set_u8(leaf + LIFE, 10);
        let flags = self.node + POINT_FLAGS;
        if r.u8(flags) & STOP_ON_HIT != 0 {
            mark(r, flags, SKIP);
        }
    }

    fn point_step(&self, host: &mut impl Host, owner: u32) {
        let r = self.r;
        let mut from = self.node + ORIGIN;
        let mut leaf = r.u32(owner + FIRST_LEAF);
        while leaf != 0 {
            if r.u8(self.node + POINT_FLAGS) & SKIP == 0 && (r.u8(leaf + LIFE) as i8) <= 0 {
                // A named target in the roster can be hit twice on this leaf.
                if let Some(target) = Actor::at(r.u32(self.node + TARGET)) {
                    self.point_contact(host, target, leaf);
                }
                for actor in active::participants(r, Extent::Live) {
                    let source = Actor::at(self.source()).expect("point source");
                    if nearby(r, actor, source) {
                        self.point_contact(host, actor, leaf);
                    }
                }
            }
            if let Some(hit) = host.trace(r, vector(r, from), vector(r, leaf + POSITION)) {
                mark(r, leaf + LEAF_FLAGS, 1);
                self.issue(host, leaf, hit);
                break;
            }
            from = leaf + POSITION;
            leaf = r.u32(leaf);
        }
    }

    fn remember(&self, actor: Actor) -> bool {
        let r = self.r;
        let count = r.u8(self.node + TARGET_COUNT);
        let slot = |i| self.node + TARGETS + 4 * u32::from(i);
        if count >= 10 || (0..count).any(|i| r.u32(slot(i)) == actor.key()) {
            return false;
        }
        r.set_u32(slot(count), actor.key());
        r.set_u8(self.node + TARGET_COUNT, count + 1);
        true
    }

    fn chain_effect(&self, host: &mut impl Host, leaf: u32, point: Vec3) {
        let r = self.r;
        r.set_u32(PENDING, self.source());
        let effect = self.issue(host, leaf, point);
        // Creation can replace the source. Use its current player's side.
        if effect != 0
            && let Some(source) = Actor::at(self.source())
        {
            let owner = match source.class(r) {
                PLAYER => Some(source),
                PROXY => Actor::at(r.u32(source.key() + crate::actors::pilots::OWNER)),
                _ => None,
            };
            if let Some(owner) = owner {
                let player = r.u32(owner.key() + PLAYER_DATA);
                if player != 0 {
                    mark(
                        r,
                        effect + FX_MODE,
                        if r.u8(player + PLAYER_INDEX) == 0 {
                            8
                        } else {
                            16
                        },
                    );
                }
            }
        }
        r.set_u32(PENDING, 0);
    }

    fn wall(&self, host: &mut impl Host, head: u32, point: Vec3) {
        let key = self.node + WALL_WAIT;
        let next = self.r.u8(key).wrapping_sub(1);
        self.r.set_u8(key, next);
        if (next as i8) < 0 {
            self.chain_effect(host, head, point);
            // Allocation failure also consumes this attempt.
            self.r.set_u8(key, 5);
        }
    }

    fn clip(&self, host: &mut impl Host, owner: u32, head: u32, tail: u32) -> Option<u32> {
        let r = self.r;
        let origin = self.node + ORIGIN;
        let Some(hit) = host.trace(r, vector(r, origin), vector(r, tail + POSITION)) else {
            return Some(tail);
        };
        let ending = r.u8(self.node + CHAIN_FLAGS) & ENDING != 0;
        if head == tail {
            if ending {
                mark(r, head + LEAF_FLAGS, 1);
            } else {
                store(r, head + POSITION, hit);
            }
            self.wall(host, head, hit);
            return None;
        }
        let start = vector(r, origin);
        let distance = |point| (root_q16(square(delta(point, start)) as u32) >> 4) as i32;
        let mut left = distance(hit) - distance(vector(r, head + POSITION));
        if left < 0 {
            if ending {
                mark(r, head + LEAF_FLAGS, 1);
            } else {
                store(r, head + POSITION, hit);
                mark(r, r.u32(head) + LEAF_FLAGS, 1);
                self.wall(host, head, hit);
            }
            return None;
        }
        let mut leaf = head;
        while leaf != 0 && left >= 0 {
            leaf = r.u32(leaf);
            left = left.wrapping_sub(half(r, owner + SPACING));
        }
        if leaf == 0 {
            return Some(tail);
        }
        let next = r.u32(leaf);
        if next != 0 {
            mark(r, next + LEAF_FLAGS, 1);
            self.wall(host, head, hit);
        }
        store(r, leaf + POSITION, hit);
        Some(leaf)
    }

    fn chain_step(&self, host: &mut impl Host, owner: u32) {
        let r = self.r;
        let head = r.u32(owner + FIRST_LEAF);
        if head == 0 {
            return;
        }
        let mut tail = head;
        while r.u32(tail) != 0 {
            tail = r.u32(tail);
        }
        let Some(tail) = self.clip(host, owner, head, tail) else {
            return;
        };
        if tail == head || r.u8(self.node + CHAIN_FLAGS) & SKIP != 0 {
            return;
        }
        for actor in active::slots(r, Extent::Live) {
            let source = self.source();
            let id = Actor::at(source).map_or(u32::MAX, |a| u32::from(a.number(r)));
            if u32::from(actor.number(r)) == id || actor.id(r) as i32 <= 0 {
                continue;
            }
            let Some(point) = nearest(r, actor, head, tail) else {
                continue;
            };
            if !self.remember(actor) {
                continue;
            }
            host.impact(
                actor.handler(r),
                actor,
                Impact {
                    id,
                    source,
                    amount: r.u16(self.node + AMOUNT),
                    kind: r.u8(self.node + 43),
                },
            );
            self.chain_effect(host, tail, point);
        }
    }
}

fn nearest(r: Records<'_>, actor: Actor, head: u32, tail: u32) -> Option<Vec3> {
    let first = vector(r, head + POSITION);
    let last = vector(r, tail + POSITION);
    let segment = delta(last, first);
    if segment.iter().any(|x| x.wrapping_abs() >= 0x14000) {
        return None;
    }
    let direction = geometry::normalize(r, segment);
    let center = actor.shape().center(r);
    let projection = dot(delta(center, last), direction);
    // The tail is included. Only points strictly past the head project
    // onto the interior. Project from the tail to preserve rounding.
    let point = if projection >= 0 {
        last
    } else {
        if dot(delta(center, first), direction) <= 0 {
            return None;
        }
        from_fn(|i| last[i].wrapping_add(product(direction[i], projection)))
    };
    let reach = radius(r, actor) + half(r, tail + RADIUS);
    (square(delta(center, point)) < radius_square(reach)).then_some(point)
}

#[derive(Clone, Copy, Eq, PartialEq)]
pub enum Kind {
    Point,
    Chain,
}

impl Kind {
    pub fn call(
        self,
        r: Records<'_>,
        host: &mut impl Host,
        owner: u32,
        method: u32,
        argument: u32,
        extra: u32,
    ) -> u32 {
        let flags = match self {
            Self::Point => POINT_FLAGS,
            Self::Chain => CHAIN_FLAGS,
        };
        let ribbon = || r.u8(r.u32(owner + DEFINITION) + 4) == 0x57;
        let node = || r.u32(r.u32(r.u32(owner + ATTACHMENT) + 72));
        match method {
            1 if ribbon() => {
                let request = Request { r, node: node() };
                if request.expire(argument) {
                    mark(r, request.node + flags, ENDING);
                    host.timeout(r, r.u32(owner + FX_METHOD), owner);
                    if self == Self::Point {
                        return 0;
                    }
                }
                if request.source() == 0 {
                    mark(r, request.node + flags, ENDING);
                    mark(r, owner + FX_FLAGS, 1);
                    if self == Self::Point {
                        return 0;
                    }
                }
                if self == Self::Point {
                    request.point_step(host, owner);
                }
                // A chain still clips against the wall after a nested final
                // notification, provided the owner is still a ribbon.
                else if ribbon() {
                    request.chain_step(host, owner);
                }
            }
            2 => mark(r, node() + flags, RELEASE),
            3 => {
                if ribbon() {
                    let current = r.u16(owner + FLAGS);
                    if self == Self::Point {
                        r.set_u8(owner + FX_MODE, r.u8(owner + FX_MODE) & !4);
                    }
                    r.set_u16(owner + FLAGS, (current & !8) | 1);
                    if self == Self::Point {
                        let square = (0..3).fold(0i32, |sum, i| {
                            sum.wrapping_add(radius_square(half(r, owner + VELOCITY + 2 * i)))
                        });
                        r.set_u16(node() + POINT_FLOW, (root_q16(square as u32) >> 4) as u16);
                    }
                }
                if self == Self::Chain {
                    mark(r, owner + FX_MODE, 1);
                }
            }
            4 if self == Self::Point && extra == 1 => return flow(r, owner, argument),
            _ => {}
        }
        0
    }
}

#[cfg(test)]
mod tests;

//! A trail has a fixed budget of forty leaves. Emission prepends every
//! sample at this tick's tip before any leaf ages. A marked leaf takes
//! the rest of the tail with it, even if the later leaves still have color.
#![forbid(unsafe_code)]
use super::{
    ATTACHMENT, DEFER, FLAGS, METHOD, POLICY, POSE, REMOVE, RecordPool, SELECTOR, WIDTH, pose,
};
use crate::{
    contacts::{Shape, basis, packed, store_vector, vector},
    geometry::{Pose, Vec3, distance3, model_vector, world_axes},
    records::Records,
};
use core::array::from_fn;
pub(crate) mod leaf;
#[cfg(test)]
mod tests;

const OWNER_BYTES: u32 = 160;
const LEAVES: u32 = 40;
const LEAF_BYTES: u32 = 48;
const RIBBON: u32 = 7;
const OFFSET: u32 = 40;
const ORIGIN: u32 = POSE + 36;
const POOL: u32 = 100;
const FIRST: u32 = POOL + 4;
const WIDTH_RATE: u32 = 112;
pub(crate) const TEXTURE: u32 = 114;
const RED: u32 = 115;
const RATE: u32 = 124;
pub(crate) const BEHAVIOR: u32 = 142;
const SPACING: u32 = 144;
const JITTER: u32 = 148;
const ACCELERATION: u32 = 150;
const DRAG: u32 = 152;
const FLOW: u32 = 154;
const SOURCE: u32 = 52;
const HANDLER: u32 = 72;

pub(crate) const LOCAL: u16 = 0x100;
const RETIRE_EMPTY: u16 = 1;
pub(crate) const SPRITES: u16 = 2;
pub(crate) const SPLIT: u16 = 4;
const CHECK_FLOOR: u16 = 8;
const FIXED: u16 = 16;
pub(crate) const NO_EMISSION: u16 = 0x2000;
const SWEPT: u16 = 0x4000;
const MOVING: u16 = 0x8000;
const STAGES: u8 = 3;

// A fixed trail keeps its basis through notifications. Other trails
// observe the attachment again after every call, including initial launch.
#[derive(Clone, Copy)]
enum Parent {
    Live(u32),
    Fixed(crate::geometry::Basis),
}
impl Parent {
    fn axes(self, r: Records<'_>) -> crate::geometry::Basis {
        match self {
            Self::Live(key) => basis(r, key),
            Self::Fixed(axes) => axes,
        }
    }
}

pub trait Services {
    fn allocate(&self, bytes: u32) -> u32;
    fn release(&self, block: u32);
    fn draw(&self) -> u32;
    fn notify(&self, handler: u32, owner: u32, method: u32, argument: u32, extra: u32) -> u32;
    fn floor(&self, r: Records<'_>, point: u32) -> i32;
    fn spawn_sprite(&self, r: Records<'_>, leaf: u32);
    fn move_sprite(&self, r: Records<'_>, leaf: u32);
    fn release_sprite(&self, r: Records<'_>, leaf: u32);
}

fn signed(r: Records<'_>, address: u32) -> i32 {
    i32::from(r.u16(address) as i16)
}
fn axis(value: i32, speed: i32) -> i32 {
    (value >> 4).wrapping_mul(speed) >> 12
}
fn rate(change: i32, ticks: i32) -> i32 {
    if ticks < 16 {
        0
    } else {
        (change << 12) / ticks
    }
}

#[derive(Clone, Copy)]
pub struct Trail<'a> {
    r: Records<'a>,
    owner: u32,
}

impl<'a> Trail<'a> {
    pub fn at(r: Records<'a>, owner: u32) -> Self {
        Self { r, owner }
    }
    pub(crate) fn has(self, flag: u16) -> bool {
        self.r.u16(self.owner + BEHAVIOR) & flag != 0
    }
    pub(crate) fn local(self) -> bool {
        self.r.u16(self.owner + POLICY) & LOCAL != 0
    }
    fn pool(self) -> RecordPool {
        RecordPool(self.owner + POOL)
    }
    pub(crate) fn head(self) -> u32 {
        self.r.u32(self.owner + FIRST)
    }
    fn retire(self) {
        let key = self.owner + FLAGS;
        self.r.set_u8(key, self.r.u8(key) | REMOVE);
    }
    pub(crate) fn color(self, stage: u8, channel: u32) -> u32 {
        self.owner + RED + 3 * channel + u32::from(stage)
    }
    fn slope(self, stage: u8, channel: u32) -> u32 {
        self.owner + RATE + 6 * channel + 2 * u32::from(stage)
    }

    // Mission colors are stored by stage. The live record groups them by
    // channel, with a final transition to black. Only width uses a narrow sum.
    fn colors(self, definition: u32) -> i32 {
        let r = self.r;
        let mut total = 0;
        for stage in 0..STAGES {
            let ticks = signed(r, definition + 66 + 2 * u32::from(stage));
            total += ticks;
            for channel in 0..3 {
                let src = definition + 56 + 3 * u32::from(stage) + channel;
                let from = r.u8(src);
                let next = if stage + 1 == STAGES {
                    0
                } else {
                    r.u8(src + 3)
                };
                r.set_u8(self.color(stage, channel), from);
                r.set_u16(
                    self.slope(stage, channel),
                    rate(i32::from(next) - i32::from(from), ticks) as u16,
                );
            }
        }
        let growth = signed(r, definition + 54);
        let width = (growth << 12)
            .checked_div(i32::from(total as i16))
            .unwrap_or_default();
        r.set_u16(self.owner + WIDTH_RATE, width as u16);
        total
    }
    pub fn create(r: Records<'a>, def: u32, host: &impl Services) -> u32 {
        let owner = host.allocate(OWNER_BYTES);
        if owner == 0 {
            return 0;
        }
        let trail = Self::at(r, owner);
        if !trail
            .pool()
            .create(r, LEAF_BYTES, LEAVES, |bytes| host.allocate(bytes))
        {
            host.release(owner);
            return 0;
        }
        pose::initialize(r, owner, def);
        r.set_u32(owner + METHOD, RIBBON);
        r.set_u8(owner + TEXTURE, r.u8(def + 65));
        r.set_u16(owner + WIDTH, r.u16(def + 52));
        let spacing = signed(r, def + 72);
        let jitter = signed(r, def + 80);
        let acceleration = signed(r, def + 82);
        r.set_u16(owner + SPACING, spacing as u16);
        r.set_u16(owner + JITTER, jitter as u16);
        r.set_u16(owner + ACCELERATION, acceleration as u16);
        r.set_u16(owner + DRAG, r.u16(def + 84));
        let angle = |field| {
            let v = signed(r, def + field);
            if v < 0 {
                (host.draw() % v.unsigned_abs()) as i32
            } else {
                v
            }
        };
        let forward = world_axes(r, angle(74), -angle(76), 0)[2];
        let speed = signed(r, def + 78);
        for (i, direction) in forward.into_iter().enumerate() {
            r.set_u16(owner + FLOW + 2 * i as u32, axis(direction, speed) as u16);
        }
        let duration = trail.colors(def);
        let mut flags = r.u16(def + 86);
        if speed != 0 || jitter != 0 || acceleration != 0 {
            flags |= MOVING;
        }
        if (duration.wrapping_mul(speed) >> 12) > spacing {
            flags |= SWEPT;
        }
        r.set_u16(owner + BEHAVIOR, flags);
        r.set_u16(owner + 10, 10);
        r.set_u16(owner + 8, 0);
        owner
    }
    fn notify(self, host: &impl Services, method: u32, argument: u32, extra: u32) -> u32 {
        let link = self.r.u32(self.owner + ATTACHMENT);
        if link == 0 {
            return 0;
        }
        let handler = self.r.u32(link + HANDLER);
        if handler == 0 {
            return 0;
        }
        host.notify(self.r.u32(handler + 4), self.owner, method, argument, extra)
    }
    fn place(self, pose: u32) {
        let Self { r, owner } = self;
        let policy = r.u16(owner + POLICY);
        let link = r.u32(owner + ATTACHMENT);
        let source = if link == 0 { 0 } else { r.u32(link + SOURCE) };
        if policy & LOCAL != 0 {
            pose::anchor(r, source, policy.into(), true, link, owner + POSE);
        } else {
            let socket = r.u8(owner + SELECTOR);
            let origin = vector(r, pose + 36);
            let point = if source != 0 && socket <= 3 {
                Shape::at(source).socket(r, socket.into())
            } else {
                origin
            };
            let offset = if self.has(FIXED) {
                point
            } else {
                from_fn(|i| point[i].wrapping_sub(origin[i]))
            };
            store_vector(r, owner + OFFSET, offset);
        }
    }
    pub(crate) fn tip(self, parent: Pose) -> Vec3 {
        if self.local() {
            // These leaves stay in the model's space. The draw step applies
            // the parent origin exactly once, including for the first leaf.
            return crate::geometry::rotate(&parent.basis, vector(self.r, self.owner + ORIGIN));
        }
        let offset = vector(self.r, self.owner + OFFSET);
        if self.has(FIXED) {
            offset
        } else {
            from_fn(|i| offset[i].wrapping_add(parent.origin[i]))
        }
    }
    pub(crate) fn pose(self, key: u32) -> Pose {
        Pose {
            basis: basis(self.r, key),
            origin: vector(self.r, key + 36),
        }
    }
    fn start(self, host: &impl Services) {
        let key = pose::source_pose(self.r, self.owner);
        self.place(key);
        self.notify(host, 3, 0, 0);
        let leaf = self.pool().take(self.r);
        if leaf != 0 {
            let parent = self.pose(key);
            self.spawn(host, leaf, self.tip(parent), Parent::Live(key));
        }
    }
    fn release(self, host: &impl Services) {
        self.notify(host, 2, 0, 0);
        if self.has(SPRITES) {
            let mut node = self.head();
            while node != 0 {
                host.release_sprite(self.r, node);
                node = self.r.u32(node);
            }
        }
        self.pool().release(self.r, |block| host.release(block));
        host.release(self.owner);
    }
    pub fn message(self, host: &impl Services, method: u32) -> Option<u32> {
        match method {
            0 => {
                self.start(host);
                Some(1)
            }
            1 | 9 => Some(0),
            6 => Some(1),
            7 | 8 => {
                // Both requests drain the tail. Only an explicit stop removes a
                // swept trail immediately and acknowledges the request.
                let flags = self.owner + BEHAVIOR;
                self.r
                    .set_u16(flags, self.r.u16(flags) | RETIRE_EMPTY | NO_EMISSION);
                if method == 7 && self.has(SWEPT) {
                    self.retire();
                }
                Some((method == 7).into())
            }
            10 => {
                self.release(host);
                Some(0)
            }
            _ => None,
        }
    }
    fn extend(self, host: &impl Services) {
        let Self { r, owner } = self;
        let key = pose::source_pose(r, owner);
        let source = if self.has(FIXED) {
            None
        } else {
            self.place(key);
            Some(key)
        };
        if self.has(NO_EMISSION) {
            return;
        }
        let parent = source.map_or_else(
            || Pose {
                basis: basis(r, owner + POSE),
                origin: vector(r, owner + OFFSET),
            },
            |p| self.pose(p),
        );
        let tip = self.tip(parent);
        let frame = source.map_or(Parent::Fixed(parent.basis), Parent::Live);
        let head = vector(r, self.head() + 4);
        let mut remaining = (distance3(from_fn(|i| tip[i].wrapping_sub(head[i]))) >> 4) as u16;
        loop {
            // Distance and spacing compare as signed halfwords. Allocation is
            // bounded by the leaf pool even for negative authored spacing.
            let spacing = r.u16(owner + SPACING);
            if spacing == 0 || (remaining as i16) < (spacing as i16) {
                break;
            }
            remaining = remaining.wrapping_sub(spacing);
            let leaf = self.pool().take(r);
            if leaf == 0 {
                break;
            }
            self.spawn(host, leaf, tip, frame);
        }
    }
    pub fn update(r: Records<'a>, mut owner: u32, ticks: u32, host: &impl Services) {
        while owner != 0 {
            if r.u8(owner + FLAGS) & DEFER == 0 {
                let trail = Self::at(r, owner);
                if trail.head() != 0 {
                    let rate = signed(r, owner + WIDTH_RATE);
                    trail.extend(host);
                    trail.age(host, ticks, rate.wrapping_mul((ticks << 4) as i32) >> 12);
                } else if trail.has(RETIRE_EMPTY) {
                    trail.retire();
                }
            }
            owner = r.u32(owner);
        }
    }
}

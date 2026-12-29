//! A moving effect owns a separate entry in the sprite grid. Its launch
//! transform rotates velocity once. A moving parent contributes only its
//! translation after that, even if its model turns.
use crate::effects::{
    ATTACHMENT, AUXILIARY as HANDLE, DURATION, FINAL_TIMER as TIMER, FLAGS, METHOD, POLICY, POSE,
    WIDTH as RADIUS, links, pose,
};
#[cfg(test)]
mod tests;
use super::{RED, Records, Template, place, remove, vector};
use crate::{
    contacts::{ORIGIN, basis, packed},
    geometry::{model_vector, world_axes},
};

pub(crate) const ACTIVE: u32 = 0x4a13e0;
const LAST_ACCEPTED: u32 = 350;
const BYTES: u32 = 152;
const POSITION: u32 = POSE + 36;
const TYPE: u32 = 100;
const STYLE: u32 = 102;
const MOVING: u32 = 104;
const VELOCITY: u32 = 112;
const GROWTH: u32 = 118;
const INTERVAL: u32 = 120;
const YAW: u32 = 122;
const SPIN: u32 = 126;
const ACCELERATION: u32 = 130;
const START: u32 = 135;
const TARGET: u32 = 139;
const RATE: u32 = 142;
const FADE: u32 = 148;

const SHARED: u16 = 0x100;
const TINT: u16 = 0x30;
const PROTECTED: u8 = 0x40;

pub trait Services {
    fn allocate(&self, size: u32) -> u32;
    fn release(&self, key: u32);
    fn draw(&self) -> u32;
}

fn diameter(radius: i32) -> i32 {
    2 * radius.max(40)
}
fn angle(draw: u32, value: i32) -> i32 {
    ((draw & 4095) as i32 * -value) >> 12
}
fn half(r: Records<'_>, at: u32) -> i32 {
    i32::from(r.u16(at) as i16)
}
fn rate(value: i32, duration: i32) -> i16 {
    if duration < 16 {
        0
    } else {
        ((value << 12) / duration) as i16
    }
}
fn interval(frequency: i32) -> i16 {
    if frequency == 0 {
        -1
    } else {
        (300 / frequency) as i16
    }
}
fn approach(value: u8, goal: u8, delta: i32) -> u8 {
    let next = i32::from(value).wrapping_add(delta);
    let goal = i32::from(goal);
    if delta > 0 {
        next.min(goal) as u8
    } else if delta < 0 {
        next.max(goal) as u8
    } else {
        value
    }
}

#[derive(Clone, Copy)]
pub struct Owner<'a> {
    r: Records<'a>,
    key: u32,
}

impl<'a> Owner<'a> {
    pub fn at(r: Records<'a>, key: u32) -> Self {
        Self { r, key }
    }
    fn field(self, off: u32) -> i32 {
        half(self.r, self.key + off)
    }
    fn diameter(self) -> i32 {
        diameter(self.field(RADIUS))
    }
    fn tint(self, off: u32) -> [u8; 3] {
        core::array::from_fn(|i| self.r.u8(self.key + off + i as u32))
    }

    fn slopes(self) {
        let start = self.tint(START).map(i32::from);
        let target = self.tint(TARGET).map(i32::from);
        let shared = self.r.u16(self.key + STYLE) & SHARED != 0;
        let duration = self.field(FADE);
        for i in 0..3 {
            let change = if shared {
                start.iter().sum()
            } else {
                target[i] - start[i]
            };
            self.r.set_u16(
                self.key + RATE + 2 * i as u32,
                rate(change, duration) as u16,
            );
        }
    }

    pub fn create(r: Records<'a>, source: u32, host: &impl Services) -> u32 {
        if (r.u32(ACTIVE) as i32) > LAST_ACCEPTED as i32 {
            return 0;
        }
        let key = host.allocate(BYTES);
        if key == 0 {
            return 0;
        }
        pose::initialize(r, key, source);
        let read = |off| half(r, source + off);
        r.set_u8(key + TYPE, r.u8(source + 52));
        r.set_u16(key + RADIUS, r.u16(source + 54));
        // Direction and image angles are independent. The third basis
        // column is the forward direction in world coordinates.
        let forward = world_axes(r, read(56), -read(58), 0)[2];
        for (i, d) in forward.into_iter().enumerate() {
            r.set_u16(
                key + VELOCITY + 2 * i as u32,
                ((d >> 4).wrapping_mul(read(60)) >> 12) as u16,
            );
        }
        for (dst, src) in [(ACCELERATION, 62), (GROWTH, 74), (STYLE, 86), (FADE, 72)] {
            r.set_u16(key + dst, r.u16(source + src));
        }
        r.set_u32(key + METHOD, 3);
        r.copy(source + 78, key + YAW, 8);
        r.set_u16(key + INTERVAL, interval(read(76)) as u16);
        r.set_u32(key + HANDLE, 0);
        r.copy(source + 65, key + START, 3);
        r.copy(source + 69, key + TARGET, 3);
        r.set_u8(key + MOVING, u8::from(read(60) != 0 || read(62) != 0));
        r.set_u16(key + 8, 0);
        r.set_u16(key + 10, 1);
        r.set_u32(ACTIVE, r.u32(ACTIVE).wrapping_add(1));
        Self::at(r, key).slopes();
        key
    }

    pub fn start(self, host: &impl Services) -> bool {
        let Self { r, key } = self;
        let link = r.u32(key + ATTACHMENT);
        let source = links::model(r, link);
        let anchor = pose::anchor(
            r,
            source,
            r.u16(key + POLICY).into(),
            true,
            link,
            key + POSE,
        );
        if r.u8(key + POLICY) & 4 != 0 {
            let velocity = model_vector(&basis(r, anchor), packed(r, key + VELOCITY));
            for (i, v) in velocity.into_iter().enumerate() {
                r.set_u16(key + VELOCITY + 2 * i as u32, v as u16);
            }
        }
        for axis in [YAW, YAW + 2] {
            if self.field(axis) < 0 {
                let draw = host.draw();
                r.set_u16(key + axis, angle(draw, self.field(axis)) as u16);
            }
        }
        let diameter = self.diameter() as i16;
        let position = vector(r, anchor + 36);
        let request = Template {
            position,
            width: diameter,
            height: diameter,
            floor: -1,
            elevation: (position[1] >> 4) as i16,
            flags: r.u8(key + STYLE) | PROTECTED,
            yaw: self.field(YAW) as i16,
            pitch: self.field(YAW + 2) as i16,
            interval: self.field(INTERVAL) as i16,
            color: self.tint(START),
            ..Template::default()
        };
        let sprite = request.spawn(r, i32::from(r.u8(key + TYPE) as i8));
        r.set_u32(key + HANDLE, sprite.node);
        if sprite.node == 0 {
            r.set_u8(key + FLAGS, r.u8(key + FLAGS) | 1);
            return false;
        }
        if r.u16(key + DURATION) == 0 {
            r.set_u16(key + TIMER, sprite.duration as u16);
            r.set_u16(key + DURATION, sprite.duration as u16);
        }
        true
    }

    pub fn release(self, host: &impl Services) {
        let Self { r, key } = self;
        r.set_u32(ACTIVE, r.u32(ACTIVE).wrapping_sub(1));
        let node = r.u32(key + HANDLE);
        if node != 0 {
            remove(r, node);
            r.set_u32(key + HANDLE, 0);
        }
        host.release(key);
    }

    fn motion(self, elapsed: i32) {
        let Self { r, key } = self;
        let velocity = key + VELOCITY + 2;
        let accelerate = self.field(ACCELERATION).wrapping_mul(elapsed) >> 12;
        r.set_u16(velocity, r.u16(velocity).wrapping_add(accelerate as u16));
        if r.u8(key + MOVING) & 1 != 0 {
            for i in 0..3 {
                let delta = self.field(VELOCITY + 2 * i).wrapping_mul(elapsed) >> 8;
                let axis = key + POSITION + 4 * i;
                r.set_u32(axis, r.u32(axis).wrapping_add_signed(delta));
            }
        }
        let growth = self.field(GROWTH).wrapping_mul(elapsed) >> 12;
        r.set_u16(
            key + RADIUS,
            r.u16(key + RADIUS).wrapping_add(growth as u16),
        );
    }

    fn fade(self, node: u32, ticks: i32, style: u16) {
        if style & TINT == 0 || self.field(FADE) <= 0 {
            return;
        }
        let r = self.r;
        let amount = |i| self.field(RATE + 2 * i).wrapping_mul(ticks) >> 8;
        if style & SHARED != 0 {
            // Red gates the shared fade. Consume blue first, then green and red.
            if r.u8(node + RED) == 0 {
                return;
            }
            let mut delta = amount(0);
            for i in (0..3).rev() {
                let at = node + RED + i;
                let current = i32::from(r.u8(at));
                if current == 0 {
                    continue;
                }
                if delta <= current {
                    r.set_u8(at, (current - delta) as u8);
                    break;
                }
                delta -= current;
                r.set_u8(at, 0);
            }
        } else {
            for i in 0..3 {
                let at = node + RED + i;
                let value = approach(r.u8(at), r.u8(self.key + TARGET + i), amount(i));
                r.set_u8(at, value);
            }
        }
    }

    fn advance(self, ticks: i32) {
        let Self { r, key } = self;
        if r.u8(key + FLAGS) & 8 != 0 {
            return;
        }
        let node = r.u32(key + HANDLE);
        if node == 0 {
            return;
        }
        self.motion(ticks << 4);
        let style = r.u16(key + STYLE);
        for offset in [0, 2] {
            let rate = self.field(SPIN + offset);
            if style & 4 != 0 && (offset != 0 || rate == 0) {
                continue;
            }
            let at = key + YAW + offset;
            let turn = rate.wrapping_mul(ticks) >> 8;
            r.set_u16(at, r.u16(at).wrapping_add(turn as u16));
        }
        self.fade(node, ticks, style);
        let mut origin = vector(r, key + POSITION);
        let link = r.u32(key + ATTACHMENT);
        if link != 0 && r.u8(key + POLICY + 1) & 1 != 0 {
            let source = links::model(r, link);
            let parent = if source == 0 { link } else { source };
            for (coord, delta) in origin.iter_mut().zip(vector(r, parent + ORIGIN)) {
                *coord = coord.wrapping_add(delta);
            }
        }
        place(
            r,
            node,
            origin,
            [self.diameter() << 4; 2],
            [self.field(YAW), self.field(YAW + 2), 0],
        );
    }

    pub fn update(r: Records<'a>, mut first: u32, ticks: u32) {
        while first != 0 {
            Self::at(r, first).advance(ticks as i32);
            first = r.u32(first);
        }
    }
}

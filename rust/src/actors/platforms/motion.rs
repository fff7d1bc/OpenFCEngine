//! Class 25. The direction byte selects an endpoint. A movement attempt
//! starts the loop even when the displacement rounds to zero.
use super::*;
use crate::geometry::product;

const THIRD: u32 = BASIS + 24;
const LAST_AXIS: u32 = 120;
const MODE: u32 = 160;
const DIRECTION: u32 = 161;
const FLAGS: u32 = 162;
const LOOP: u32 = 163;
const STOP: u32 = 164;
const SPEED: u32 = 168;
const FROM: u32 = 172;
const TO: u32 = 184;
// A rotation reuses the start position for the initial angle, current
// angle and fixed heading. Its end angle occupies the target X word.
const ANGLE: u32 = FROM + 4;
const HEADING: u32 = FROM + 8;
const START_FAR: u8 = 1;
const BOUNCE: u8 = 2;
const FLOOR: u8 = 4;
const REVERSE_START: u8 = 8;
const SELECT: u8 = 80;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub(super) enum Mode {
    Yaw,
    SlideFirst,
    SlideThird,
    Rise,
    Pitch,
    Roll,
    Unknown,
}
use Mode::*;

impl From<u8> for Mode {
    fn from(value: u8) -> Self {
        match value {
            0 => Yaw,
            1 => SlideFirst,
            2 => SlideThird,
            3 => Rise,
            4 => Pitch,
            5 => Roll,
            _ => Unknown,
        }
    }
}

impl Mode {
    pub(super) fn end_angle(self, heading: i32, travel: i32) -> i32 {
        let start = if self == Yaw { heading } else { 0 };
        start.wrapping_add(travel >> 16) & 4095
    }

    pub(super) fn angles(self, heading: i32, angle: i32) -> Vec3 {
        match self {
            Pitch => [heading, angle, 0],
            Roll => [heading, 0, angle],
            _ => [angle, 0, 0],
        }
    }

    fn rotate(self, r: Records<'_>, actor: Actor, angle: i32) {
        let heading = if self == Yaw {
            0
        } else {
            r.u32(actor.key() + HEADING) as i32
        };
        let [yaw, pitch, roll] = self.angles(heading, angle);
        actor.shape().set_basis(r, world_axes(r, yaw, pitch, roll));
    }

    fn axis(self) -> u32 {
        if self == SlideThird { THIRD } else { BASIS }
    }
}

pub(super) fn supports(r: Records<'_>, actor: Actor) -> bool {
    r.u8(actor.key() + FLAGS) & FLOOR != 0
}

pub(super) fn rate(value: i32) -> i32 {
    value / 300
}

pub(super) fn initialize(r: Records<'_>, host: &impl Services, actor: Actor, definition: u32) {
    let key = actor.key();
    let rank = terrain::layer_rank(r.u8(definition + 38) as i8);
    let floor = host.ranked(r, vector(r, key + X), rank);
    let height = floor.wrapping_add(half(r, definition + 40) << 4);
    r.set_u32(key + Y, height as u32);
    let yaw = half(r, definition + 42);
    actor.shape().set_basis(r, world_axes(r, yaw, 0, 0));
    let speed = rate(r.u32(definition + 48) as i32);
    r.set_u32(key + SPEED, speed as u32);
    r.set_u8(key + MODE, r.u8(definition + 36));
    r.set_u8(key + LOOP, r.u8(key + CHANNEL));
    r.set_u8(key + STOP, r.u8(definition + 39));
    let flags = r.u8(definition + 37);
    r.set_u8(key + FLAGS, flags);
    let far = flags & START_FAR != 0;
    let mode = Mode::from(r.u8(key + MODE));
    let travel = r.u32(definition + 44) as i32;
    if matches!(mode, Yaw | Pitch | Roll) {
        let start = if mode == Yaw { yaw } else { 0 };
        r.set_u32(key + FROM, start as u32);
        if mode != Yaw {
            r.set_u32(key + HEADING, yaw as u32);
        }
        let end = mode.end_angle(yaw, travel);
        r.set_u32(key + TO, end as u32);
        r.set_u32(key + ANGLE, if far { end } else { start } as u32);
        r.set_u8(key + DIRECTION, far.into());
        if far {
            mode.rotate(r, actor, end);
        }
        actor.shape().refresh_center(r);
    } else {
        // Translation takes its sign from the travel distance. A far
        // start keeps the near center until the first actual movement.
        let speed = speed.max(0);
        r.set_u32(key + SPEED, if travel < 0 { -speed } else { speed } as u32);
        let mut target = vector(r, key + X);
        store_vector(r, key + FROM, target);
        actor.shape().refresh_center(r);
        match mode {
            Rise => {
                target[1] = target[1].wrapping_add(travel);
                store_vector(r, key + TO, target);
            }
            SlideFirst | SlideThird => {
                let axis = vector(r, key + mode.axis());
                for i in 0..3 {
                    target[i] = target[i].wrapping_add(product(axis[i], travel));
                }
                store_vector(r, key + TO, target);
            }
            _ => (),
        }
        r.set_u8(key + DIRECTION, far.into());
        if far {
            actor.shape().set_origin(r, vector(r, key + TO));
        }
    }
    if supports(r, actor) {
        terrain::register_support(r, actor, 0);
    }
    if r.u8(key + FLAGS) & REVERSE_START != 0 {
        r.set_u8(key + DIRECTION, reverse_start(r.u8(key + DIRECTION)));
    } else {
        r.set_u8(key + CHANNEL, 0);
    }
}

// Commands can supply an arbitrary byte. Startup reverses the complete
// value, whereas a bounce always selects one of the two endpoints.
pub(super) fn reverse_start(direction: u8) -> u8 {
    1u8.wrapping_sub(direction)
}
pub(super) fn bounce(direction: u8) -> u8 {
    (direction & 1) ^ 1
}
pub(super) fn velocity(speed: i32, direction: u8) -> i32 {
    if direction == 0 {
        speed.wrapping_neg()
    } else {
        speed
    }
}

/// Turn along the short arc. Half turns go forward. A tiny negative
/// movement advances one unit because the signed shift precedes abs.
pub(super) fn advance(angle: i32, target: i32, movement: i32) -> i32 {
    let gap = target.wrapping_sub(angle) & 4095;
    let arc = if gap > 2048 { gap - 4096 } else { gap };
    let step = (movement >> 16).abs();
    angle.wrapping_add(arc.clamp(-step, step)) & 4095
}

// A zero slide uses the same crossing test as a negative slide.
pub(super) fn passed(point: i32, target: i32, step: i32) -> bool {
    if step > 0 {
        point > target
    } else {
        point < target
    }
}

pub(super) fn rise(point: i32, target: i32, speed: i32, elapsed: u32) -> i32 {
    let next = point.wrapping_add(speed.wrapping_mul(elapsed as i32));
    let gap = next.wrapping_sub(target);
    if (gap > 0 && speed > 0) || (gap < 0 && speed < 0) {
        target
    } else {
        next
    }
}

fn move_toward(r: Records<'_>, actor: Actor, elapsed: u32) -> bool {
    let key = actor.key();
    let direction = r.u8(key + DIRECTION);
    let speed = velocity(r.u32(key + SPEED) as i32, direction);
    let mode = Mode::from(r.u8(key + MODE));
    let target = key + if direction == 0 { FROM } else { TO };
    let movement = speed.wrapping_mul(elapsed as i32);
    let reached = match mode {
        Yaw | Pitch | Roll => {
            let angle = r.u32(key + ANGLE) as i32;
            let end = r.u32(target) as i32;
            if angle == end {
                return false;
            }
            let next = advance(angle, end, movement);
            if next == angle {
                return true;
            }
            r.set_u32(key + ANGLE, next as u32);
            mode.rotate(r, actor, next);
            next == end
        }
        SlideFirst | SlideThird => {
            let goal = [r.u32(target), r.u32(target + 8)];
            if [r.u32(key + X), r.u32(key + Z)] == goal {
                return false;
            }
            let axis = key + mode.axis();
            for offset in [0, 8] {
                let step = product(movement, r.u32(axis + offset) as i32);
                let at = key + X + offset;
                let point = r.u32(at).wrapping_add_signed(step);
                r.set_u32(at, point);
                let end = r.u32(target + offset);
                if passed(point as i32, end as i32, step) {
                    r.set_u32(at, end);
                }
            }
            [r.u32(key + X), r.u32(key + Z)] == goal
        }
        Rise => {
            let height = r.u32(key + Y) as i32;
            let end = r.u32(target + 4) as i32;
            if height == end {
                return false;
            }
            let next = rise(height, end, speed, elapsed);
            if next == height {
                return true;
            }
            r.set_u32(key + Y, next as u32);
            next == end
        }
        // Unrecognized modes retained the actor key's low byte as the
        // loop gate without updating any pose.
        Unknown => return key as u8 != 0,
    };
    if reached && r.u8(key + FLAGS) & BOUNCE != 0 {
        r.set_u8(key + DIRECTION, bounce(direction));
    }
    actor.shape().refresh_center(r);
    true
}

pub(super) fn tick(r: Records<'_>, host: &impl Services, actor: Actor, elapsed: u32) {
    let key = actor.key();
    messages::consume(r, actor, |message| {
        if message.command != SELECT {
            return false;
        }
        r.set_u8(key + DIRECTION, message.value(r));
        true
    });
    if move_toward(r, actor, elapsed) {
        if actor.flags(r) & CHANNEL_ACTIVE == 0 && r.u8(key + CHANNEL) == 0 {
            r.set_u8(key + CHANNEL, r.u8(key + LOOP));
        }
        store_vector(r, key + LAST_AXIS, vector(r, key + THIRD));
    } else {
        r.set_u8(key + CHANNEL, 0);
        if actor.flags(r) & CHANNEL_ACTIVE != 0 {
            stop_loop(r, host, actor);
            arrival(r, host, actor, STOP);
        }
    }
}

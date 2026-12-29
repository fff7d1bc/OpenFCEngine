//! Loose faces are selected without replacement and published in command
//! order. Child effects can consume more free-list nodes during the walk.
use super::*;

const LIMIT: u32 = 200;
const QUOTA: u32 = 122;
const MAXIMUM: u32 = 125;
const LINKS: u32 = 36;
pub(super) const STYLE: u32 = 41;
pub(super) const MATERIAL: u32 = 42;
pub(super) const NORMAL: u32 = 32;

pub(super) fn budget(commands: u32, limit: i8, live: u32) -> u32 {
    let count = if limit > 0 && commands as i32 > i32::from(limit) {
        limit as u32
    } else {
        commands
    };
    if count.wrapping_add(live) as i32 > LIMIT as i32 {
        LIMIT.wrapping_sub(live)
    } else {
        count
    }
}

fn quantity(count: u32, crowded: bool) -> u32 {
    if crowded {
        ((count as i32) >> 1) as u32
    } else {
        count
    }
}

pub(super) fn quota(limit: u8, requested: u32, crowded: bool) -> i32 {
    let count = if limit == 255 {
        requested
    } else {
        limit as i8 as u32
    };
    quantity(count, crowded) as i32
}

// The first candidate has eight bits. At most 199 prior picks can
// displace it. The complement branch has fewer than 400 commands.
const WORDS: usize = (256 + LIMIT as usize).div_ceil(32);
pub(super) struct Selection {
    bits: [u32; WORDS],
    include: bool,
}

impl Selection {
    pub(super) fn pick(commands: u32, requested: u32, mut draw: impl FnMut() -> u32) -> Self {
        let include = requested <= commands / 2;
        let picks = if include {
            requested
        } else {
            commands.wrapping_sub(requested)
        };
        let mut bits = [0; WORDS];
        // Selecting everything still consumes the initial draw. Each
        // successful pick consumes another, including the last one.
        let mut value = draw();
        for _ in 0..picks as i32 {
            let mut index = value & 255;
            while index >= commands && index != 0 {
                index >>= 1;
            }
            loop {
                let word = &mut bits[(index >> 5) as usize];
                let bit = 1 << (31 - (index & 31));
                if *word & bit == 0 {
                    *word |= bit;
                    break;
                }
                index += 1;
                if index >= commands {
                    index = 0;
                }
            }
            value = draw();
        }
        Self { bits, include }
    }

    pub(super) fn has(&self, index: u32) -> bool {
        let bit = 1 << (31 - (index & 31));
        (self.bits[(index >> 5) as usize] & bit != 0) == self.include
    }
}

fn take(r: Records<'_>) -> Option<u32> {
    let part = r.u32(FREE);
    if part == 0 {
        return None;
    }
    let next = r.u32(part + NEXT);
    // The terminal node always remains on the free list.
    if next == 0 {
        return None;
    }
    r.set_u32(FREE, next);
    Some(part)
}

fn copy(r: Records<'_>, owner: u32, part: u32, model: u32, command: u32, attached: bool) -> u8 {
    let word = r.u32(command);
    let corners = shape(word);
    r.set_u8(part + KIND, corners | if attached { ATTACHED } else { 0 });
    r.set_u16(part + MATERIAL, (word >> 16) as u16);
    r.set_u8(part + STYLE, word as u8);
    let block = |field| r.u32(r.u32(model + field) + 4) + 4;
    let vertices = block(28);
    let normals = block(32);
    let copy_point = |dst, src| {
        r.set_u32(dst, r.u32(src));
        r.set_u32(dst + 4, r.u32(src + 4));
    };
    for i in 0..4 {
        let offset = if i == 3 && corners != 4 { 0 } else { i };
        copy_point(
            part + 8 * i,
            vertices + 8 * u32::from(r.u8(command + 4 + offset)),
        );
    }
    copy_point(part + NORMAL, normals + 8 * u32::from(r.u8(command + 8)));
    let basis = basis(r, owner + POSE);
    for i in 0..5 {
        let point = part + 8 * i;
        let vector = model_vector(&basis, packed(r, point));
        for j in 0..3 {
            r.set_u16(point + 2 * j, vector[j as usize] as u16);
        }
    }
    corners
}

pub(super) fn center(r: Records<'_>, part: u32, corners: u8) -> Vec3 {
    // The duplicate first vertex contributes to the sum but is never
    // recentered. Narrow the sum before averaging, even on overflow.
    let center: Vec3 = from_fn(|j| {
        let i = 2 * j as u32;
        let total = (0..4).fold(0u16, |sum, n| sum.wrapping_add(r.u16(part + 8 * n + i)));
        i32::from(total as i16) >> 2
    });
    for i in (0..u32::from(corners)).rev() {
        for j in 0..3 {
            let field = part + 8 * i + 2 * j;
            r.set_u16(field, r.u16(field).wrapping_sub(center[j as usize] as u16));
        }
    }
    let lengths = packed(r, part).map(i32::abs);
    let longest = lengths.into_iter().max().unwrap();
    let radius = (lengths.into_iter().sum::<i32>() + 3 * longest) >> 2;
    r.set_u16(radius_field(r, part), radius as u16);
    center.map(|axis| axis << 4)
}

pub(super) fn radius_field(r: Records<'_>, part: u32) -> u32 {
    if r.u8(part + KIND) & ATTACHED != 0 {
        r.u32(part + POSITION) + 60
    } else {
        part + RADIUS
    }
}

impl<H: Events> World<'_, H> {
    fn attach(&self, part: u32) -> bool {
        let link = self.host.attach();
        if link == 0 {
            return false;
        }
        self.r.set_u32(part + POSITION, link);
        self.r
            .set_u16(link + 58, self.r.u16(link + 58).wrapping_add(1));
        true
    }

    fn launch(&self, owner: u32, part: u32, corners: u8, base: Vec3) {
        let r = self.r;
        let center = center(r, part, corners);
        let origin = vector(r, owner + POSE + 36);
        store_vector(
            r,
            position(r, part),
            from_fn(|i| origin[i].wrapping_add(center[i])),
        );
        r.set_u16(part + PITCH, 0);
        r.set_u16(part + YAW, 0);
        let motion = self.motion(owner, center, base);
        r.set_u16(part + PITCH_RATE, motion.angles[0] as u16);
        r.set_u16(part + YAW_RATE, motion.angles[1] as u16);
        r.set_u32(part + GRAVITY, motion.gravity as u32);
        store_vector(r, part + VELOCITY, motion.velocity);
    }

    fn publish(&self, owner: u32, part: u32, attached: bool) {
        let r = self.r;
        let lifetime = if r.u16(owner + DURATION) == 0 {
            0
        } else {
            let extra = self.host.draw() as u8;
            r.u16(owner + DURATION).wrapping_add(extra.into())
        };
        r.set_u16(part + LIFETIME, lifetime);
        r.set_u32(COUNT, r.u32(COUNT).wrapping_add(1));
        r.set_u32(part + NEXT, r.u32(owner + HEAD));
        r.set_u32(owner + HEAD, part);
        if attached {
            let code = r.u8(owner + CHILD);
            if code != 0 {
                self.host
                    .spawn(r.u32(part + POSITION), code.into(), None, bank(r, owner));
            }
        }
    }

    pub(super) fn faces(&self, owner: u32, impulse: Option<Impulse>) -> bool {
        let r = self.r;
        let shape_key = links::model(r, r.u32(owner + ATTACHMENT));
        r.set_u32(owner + HEAD, 0);
        if shape_key == 0 {
            return false;
        }
        let model = r.u32(shape_key);
        if model == 0 {
            return false;
        }
        r.set_u32(owner + MODEL_STATE, r.u32(model + 40));
        let commands = r.u32(r.u32(model + LINKS));
        let allowed = budget(commands, r.u8(owner + MAXIMUM) as i8, r.u32(COUNT));
        let crowded = self.host.crowded();
        let requested = quantity(allowed, crowded);
        if requested == 0 || (commands as i32) <= 0 || requested > LIMIT {
            return false;
        }
        let selected = Selection::pick(commands, requested, || self.host.draw());
        let base = launch::inherited(r, owner, impulse);
        let limit = r.u8(owner + QUOTA);
        for i in (0..48).step_by(4) {
            r.set_u32(owner + POSE + i, r.u32(shape_key + 4 + i));
        }
        let attached = quota(limit, requested, crowded);
        let mut ordinal = 0;
        for i in 0..commands {
            if ordinal >= requested {
                break;
            }
            if !selected.has(i) {
                continue;
            }
            let command = r.u32(model + LINKS) + 4 + i * COMMAND_BYTES;
            // Unsupported commands consume their attachment ordinal
            // without taking a node from the free list.
            let eligible = (ordinal as i32) < attached;
            ordinal += 1;
            if !matches!(shape(r.u32(command)), 3 | 4) {
                continue;
            }
            let Some(part) = take(r) else {
                break;
            };
            let linked = eligible && r.u8(owner + CHILD) != 0 && self.attach(part);
            let corners = copy(r, owner, part, model, command, linked);
            self.launch(owner, part, corners, base);
            self.publish(owner, part, linked);
        }
        let first = r.u32(owner + HEAD);
        r.set_u16(owner + FINAL_TIMER, 0);
        r.set_u16(owner + DURATION, 0);
        if first == 0 {
            finish(r, owner);
        }
        first != 0
    }
}

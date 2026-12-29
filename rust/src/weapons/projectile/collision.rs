//! Contact routing uses installed handlers, while owner exclusions inspect
//! authored classes. The two identities need not agree.
use super::{
    Actor, FIELD_SHOT, HEALTH, MODE, OPTIONS, POSITION, POWER, PROXY, PROXY_OWNER, RANGE,
    REACQUIRE, Records, SHELL_SOURCE, SHELL_TARGET, SHELL_TARGET_ID, SOURCE, SUBTYPE, TEAM, half,
    handler, linked, spawn, vector,
};
use crate::damage::{
    Packet,
    area::{Blast, Pattern},
};
use crate::geometry::{dot, product, root_q16};
use crate::weapons::separation;
use core::array::from_fn;

const MINE_BLAST: u32 = 188;
const SHELL_BLAST: u32 = 176;
const SHOT_BLAST: u32 = 208;
const CLEARANCE: u32 = 104;

pub fn accepts(r: Records<'_>, handler: u32, actor: Actor, other: Actor) -> bool {
    let a = actor.key();
    match handler {
        handler::SPLIT => {
            actor.number(r) != other.number(r) && r.u32(a + SHELL_SOURCE) != other.key()
        }
        handler::MINE => {
            let owner = Actor::at(r.u32(a + SOURCE));
            owner.is_none_or(|o| o.number(r) != other.number(r)) && other.class(r) != 15
        }
        handler::SHOT => {
            let source = Actor::at(r.u32(a + SOURCE));
            if let Some(owner) = source {
                let parent = match owner.class(r) {
                    PROXY => r.u32(owner.key() + PROXY_OWNER),
                    21 => r.u32(owner.key() + 236),
                    _ => 0,
                };
                if parent == other.key() {
                    return false;
                }
            }
            if other.class(r) == 2 && r.u8(other.key() + TEAM) == r.u8(a + TEAM) {
                return false;
            }
            // The final comparison is against the original source, not its parent.
            source.is_none_or(|s| (other.number(r) ^ s.number(r)) & 0x3fff != 0 && s != other)
        }
        _ => unreachable!("unexpected projectile query"),
    }
}

pub fn packet_allowed(r: Records<'_>, actor: Actor, packet: Packet) -> bool {
    Actor::at(packet.source)
        .is_some_and(|s| packet.flags & 1 == 0 || r.u8(s.key() + TEAM) != r.u8(actor.key() + TEAM))
}

pub fn contact(r: Records<'_>, handler: u32, actor: Actor, other: Actor) {
    let a = actor.key();
    if handler == handler::SHOT {
        if other.class(r) == 14 && r.u8(other.key() + 160) & 8 != 0 {
            return;
        }
        if r.u8(a + SUBTYPE) == FIELD_SHOT {
            let cost = other
                .health(r)
                .max(r.u16(other.key() + POWER) as i16)
                .max(2);
            r.set_u32(a + MODE, REACQUIRE);
            r.set_u16(a + HEALTH, actor.health(r).wrapping_sub(cost) as u16);
            return;
        }
    }
    r.set_u16(a + HEALTH, u16::MAX);
}

fn strength(r: Records<'_>, actor: Actor) -> i16 {
    let a = actor.key();
    let amount = r.u16(a + POWER) as i16;
    if r.u8(a + OPTIONS) & 1 == 0 {
        return amount;
    }
    let start = spawn(r, actor);
    let point = vector(r, a + POSITION);
    let delta = from_fn(|i| start[i].wrapping_sub(point[i]));
    let distance = root_q16(dot(delta, delta) as u32);
    // Multiply the sign-extended amount with wrap, then divide unsigned.
    // Malformed zero ranges cause no loss.
    let scaled = (distance >> 8).wrapping_mul(amount as u32);
    let loss = scaled.checked_div(half(r, a + RANGE) as u32).unwrap_or(0);
    amount.wrapping_sub(loss as i16)
}

pub trait Explosions {
    fn blast(&self, r: Records<'_>, origin: Actor, blast: Blast);
    fn direct(&self, r: Records<'_>, shell: Actor, target: Actor, extra: u32);
}

// A wrapped separation can be smaller than a nonpositive blast radius.
// This exceptional case sends a query and, if accepted, a contact.
fn direct(r: Records<'_>, host: &impl Explosions, shell: Actor, radius: i32, extra: u32) {
    let Some(target) = linked(r, shell, SHELL_TARGET, SHELL_TARGET_ID) else {
        return;
    };
    let a = shell.key();
    let distance = separation(target.shape().center(r), vector(r, a + POSITION));
    if distance >= radius {
        return;
    }
    let factor = 0x8000_0000u32
        .checked_div((radius >> 1) as u32)
        .unwrap_or(0);
    let scale = product(factor as i32, radius.wrapping_sub(distance));
    let power = scale.wrapping_mul(half(r, a + POWER));
    r.set_u16(a + POWER, (power >> 16) as u16);
    host.direct(r, shell, target, extra);
}

pub fn detonate(r: Records<'_>, host: &impl Explosions, handler: u32, actor: Actor, extra: u32) {
    let a = actor.key();
    let (radius, power, owner) = match handler {
        handler::SHOT => {
            let radius = half(r, a + SHOT_BLAST) << 8;
            if radius <= 0 {
                return;
            }
            let amount = strength(r, actor);
            if amount <= 0 {
                return;
            }
            (radius, amount as u32, SOURCE)
        }
        handler::MINE => (
            r.u32(a + MINE_BLAST) as i32,
            half(r, a + POWER) as u32,
            SOURCE,
        ),
        handler::SPLIT => {
            let radius = r.u32(a + SHELL_BLAST) as i32;
            if radius <= 0 {
                return direct(r, host, actor, radius, extra);
            }
            (radius, half(r, a + POWER) as u32, SHELL_SOURCE)
        }
        _ => unreachable!("unexpected projectile death"),
    };
    let blast = Blast {
        power,
        radius,
        source: Actor::at(r.u32(a + owner)),
        pattern: Pattern::Circle,
    };
    host.blast(r, actor, blast);
    if handler == handler::MINE {
        // The blast may have run a script that replaced the radius.
        r.set_u32(a + CLEARANCE, (r.u32(a + MINE_BLAST) as i32 >> 1) as u32);
    }
}

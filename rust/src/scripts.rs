//! Mission expressions use a shared eight-word stack. A variable can
//! point into that stack and callbacks can run another program. Keep only
//! the cursor, depth and already consumed arguments local to each call.
#![forbid(unsafe_code)]

use crate::{actors::SESSION, records::Records, schedule::TIMERS};

mod banks;
#[cfg(test)]
mod tests;

pub use banks::initialize;

pub(crate) const SAMPLES: u32 = 0x511f84;
pub(crate) const USERS: u32 = 0x511e48;
pub(crate) const BYTES: u32 = 0x511e60;
const EMPTY: u32 = 0x4a3e34;
const STACK: u32 = EMPTY + 4;
const CAPACITY: u32 = 8;
const INHIBIT: u32 = STACK + 4 * CAPACITY;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Recipient {
    Owner(u32),
    Number(u32),
    Group(u32),
    Team(u32),
    Graph(u32),
    Spawn(u32),
    SpawnGroup(u32),
    Prop(u32),
}

pub trait Services {
    fn draw(&self) -> u32;
    fn speech(&self, key: u32, owner: Option<u32>, priority: bool) -> u32;
    fn query(&self, number: u32, owner: u32, field: u32) -> u32;
    fn send(&self, to: Recipient, command: u32, value: u32);
}

pub fn stop(r: Records<'_>) {
    r.set_u8(INHIBIT, 1);
}

struct Frame<'a> {
    r: Records<'a>,
    cursor: u32,
    depth: u32,
}

impl Frame<'_> {
    fn next(&mut self) -> u32 {
        let byte = self.r.u8(self.cursor);
        self.cursor = self.cursor.wrapping_add(1);
        byte.into()
    }

    fn push(&mut self, value: u32) -> Option<()> {
        if self.depth == CAPACITY {
            return None;
        }
        self.r.set_u32(STACK + self.depth * 4, value);
        self.depth += 1;
        Some(())
    }

    fn pop(&mut self) -> Option<u32> {
        self.depth = self.depth.checked_sub(1)?;
        Some(self.r.u32(STACK + self.depth * 4))
    }

    fn immediate(&mut self, opcode: u32) -> u32 {
        match opcode {
            1 => !self.next(),
            2 => self.next() + 128,
            3 => ((self.next() << 8 | self.next()) as i16 as i32) as u32,
            _ => (0..4).fold(0, |value, _| (value << 8) | self.next()),
        }
    }

    fn random(&self, host: &impl Services, arg: u32) -> Option<u32> {
        if arg as i32 >= 0 {
            let samples = self.r.u32(SAMPLES);
            Some(self.r.u32(samples.wrapping_add((arg & 31) * 4)))
        } else {
            // INT_MIN remains negative after wrapping_abs. Remainder
            // by -1 in that case faults, just like signed division.
            let draw = (host.draw() as i32).wrapping_abs();
            draw.checked_rem(arg as i32).map(|v| v as u32)
        }
    }

    fn evaluate(&mut self, host: &impl Services, event: u32, owner: u32) -> Option<u32> {
        loop {
            let op = self.next();
            // The compact literals bypass the argument decoder. Reserved
            // three-argument commands still consume their operands.
            let mut args = |first| {
                if (first..128).contains(&op) {
                    self.pop()
                } else {
                    Some(0)
                }
            };
            let right = args(0x09)?;
            let left = args(0x1d)?;
            let key = args(0x38)?;
            let result = match op {
                0 => return None,
                1..=4 => Some(self.immediate(op)),
                5 => Some(event),
                0x08 | 0x14 => {
                    // Relative to the offset byte. A true condition
                    // falls through without reading that byte.
                    let skip = if op == 0x14 && right != 0 {
                        1
                    } else {
                        self.r.u8(self.cursor).into()
                    };
                    self.cursor = self.cursor.wrapping_add(skip);
                    None
                }
                0x09 => Some((right == 0).into()),
                0x0a => Some(self.r.u8(BYTES.wrapping_add(right)) as i8 as u32),
                0x0b => Some(self.random(host, right)?),
                0x0c..=0x0f => {
                    let source = (op >= 0x0e).then_some(owner);
                    let accepted = host.speech(right, source, op & 1 != 0);
                    source.map(|_| accepted)
                }
                0x10..=0x13 | 0x15..=0x20 | 0x30..=0x37 => banks::access(self.r, op, left, right),
                0x21..=0x2d => Some(calculate(op, left, right)?),
                0x2e => {
                    if left == 0 {
                        return Some(right);
                    }
                    None
                }
                0x2f => Some(host.query(left, owner, right)),
                0x38..=0x3e => {
                    let to = match op {
                        0x38 if key == 0 => Recipient::Owner(owner),
                        0x38 => Recipient::Number(key),
                        0x39 => Recipient::Group(key),
                        0x3a => Recipient::Team(key),
                        0x3b => Recipient::Graph(key),
                        0x3c => Recipient::Spawn(key),
                        0x3d => Recipient::SpawnGroup(key),
                        _ => Recipient::Prop(key),
                    };
                    host.send(to, left, right);
                    None
                }
                128.. => Some(op & 127),
                _ => None,
            };
            if let Some(value) = result {
                self.push(value)?;
            }
            if self.r.u8(self.cursor) == 0 {
                // A command may have consumed the initial sentinel.
                return Some(self.r.u32(EMPTY + 4 * self.depth));
            }
        }
    }
}

fn calculate(op: u32, a: u32, b: u32) -> Option<u32> {
    let (x, y) = (a as i32, b as i32);
    Some(match op {
        0x21 => (x == y).into(),
        0x22 => (x != y).into(),
        0x23 => (x > y).into(),
        0x24 => (x >= y).into(),
        0x25 => (x < y).into(),
        0x26 => (x <= y).into(),
        0x27 => a.wrapping_add(b),
        0x28 => a.wrapping_sub(b),
        0x29 => a.wrapping_mul(b),
        0x2a => x.checked_div(y)? as u32,
        0x2b => x.checked_rem(y)? as u32,
        0x2c => (a != 0 && b != 0).into(),
        0x2d => (a != 0 || b != 0).into(),
        _ => return None,
    })
}

pub fn run(
    r: Records<'_>,
    host: &impl Services,
    program: u32,
    event: u32,
    initial: u32,
    owner: u32,
) -> u32 {
    if r.u8(program) == 0 {
        return 1;
    }
    if r.u8(INHIBIT) != 0 {
        return 0;
    }
    r.set_u32(STACK, 1);
    let supplied = initial as i32 >= 0;
    if supplied {
        r.set_u32(STACK + 4, initial);
    }
    Frame {
        r,
        cursor: program,
        depth: 1 + u32::from(supplied),
    }
    .evaluate(host, event, owner)
    .unwrap_or(0)
}

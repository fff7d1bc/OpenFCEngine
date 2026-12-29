//! References use two distinct operations. Reads and assignments
//! follow the stored pointer. Arithmetic updates the pointer itself.
use super::{INHIBIT, Records, SAMPLES, SESSION, TIMERS, USERS};

const REFERENCES: u32 = 0xe4;
const BINDINGS: [u32; 4] = [
    crate::actors::CLOCK, // mission clock
    0x511f5c,
    crate::mission::phase::COUNTDOWN,
    crate::stream::portrait::PENDING, // pending HUD sound
];

fn slot(r: Records<'_>, bank: u32, index: u32) -> u32 {
    r.u32(bank).wrapping_add(index.wrapping_mul(4))
}

pub fn initialize(r: Records<'_>, mut draw: impl FnMut() -> u32) {
    // Every store can redirect the next, even within a single array.
    for (bank, first, count) in [(SESSION, 6, 4), (SAMPLES, 0, 32)] {
        for index in first..first + count {
            let value = draw() % 1000;
            r.set_u32(slot(r, bank, index), value);
        }
    }
    for i in 0..100 {
        r.set_u32(slot(r, USERS, i), 0);
    }
    for i in 0..32 {
        r.set_u32(slot(r, TIMERS, i), (-10i32) as u32);
    }
    for (i, key) in BINDINGS.into_iter().enumerate() {
        r.set_u32(slot(r, SESSION, i as u32).wrapping_add(REFERENCES), key);
    }
    r.set_u8(INHIBIT, 0);
}

#[derive(Clone, Copy)]
enum Change {
    Read,
    Increment,
    Decrement,
    Assign,
    Add,
    Subtract,
}

pub(super) fn access(r: Records<'_>, op: u32, left: u32, index: u32) -> Option<u32> {
    use Change::*;
    let (base, change) = match op {
        0x10..=0x13 => (0x10, Read),
        0x15..=0x18 => (0x15, Increment),
        0x19..=0x1c => (0x19, Decrement),
        0x1d..=0x20 => (0x1d, Assign),
        0x30..=0x33 => (0x30, Add),
        0x34..=0x37 => (0x34, Subtract),
        _ => unreachable!(),
    };
    let (key, unit) = match op - base {
        0 => (slot(r, SESSION, index), 1),
        1 => {
            let link = slot(r, SESSION, index).wrapping_add(REFERENCES);
            (
                if matches!(change, Read | Assign) {
                    r.u32(link)
                } else {
                    link
                },
                1,
            )
        }
        2 => (slot(r, TIMERS, index), 5),
        _ => (slot(r, USERS, index), 1),
    };
    let value = match change {
        Read => return Some((r.u32(key) as i32 / unit) as u32),
        Increment => r.u32(key).wrapping_add(unit as u32),
        Decrement => r.u32(key).wrapping_sub(unit as u32),
        Assign => left.wrapping_mul(unit as u32),
        Add => r.u32(key).wrapping_add(left.wrapping_mul(unit as u32)),
        Subtract => r.u32(key).wrapping_sub(left.wrapping_mul(unit as u32)),
    };
    r.set_u32(key, value);
    (!matches!(change, Assign)).then_some(index)
}

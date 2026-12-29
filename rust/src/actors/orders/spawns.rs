//! A purchase and a spawn are separate decisions. The mission program
//! requests a place at a spawn point, then the end-of-turn pass attempts
//! queued requests before checking the point's periodic timer.
use super::{DESCRIPTOR, KIND, LIVE, PERIOD, REMAINING, Records, TEMPLATE, TIME, entries};

#[cfg(test)]
mod tests;

const LIMIT: u32 = 14;
const FLAGS: u32 = 16;
const INHIBITED: u16 = 1;
const SET_ENABLED: u32 = 70;
const REQUEST: u32 = 71;
const FIRST: u32 = 8;
const SECOND: u32 = 12;
const QUEUE: u16 = 15;

#[derive(Clone, Copy)]
pub enum Selection {
    Id(u32),
    Group(u32),
}

pub fn select(
    r: Records<'_>,
    selection: Selection,
    method: u32,
    value: u32,
    mut selected: impl FnMut(u32),
) {
    for entry in entries(r) {
        let template = r.u32(r.u32(entry + DESCRIPTOR) + TEMPLATE);
        let matches = match selection {
            Selection::Id(id) => r.u32(template) == id,
            Selection::Group(group) => u32::from(r.u8(template + KIND)) == group,
        };
        if !matches {
            continue;
        }
        // A caller observing selection can replace the descriptor.
        selected(entry);
        change(r, r.u32(entry + DESCRIPTOR), method, value);
        if matches!(selection, Selection::Id(_)) {
            break;
        }
    }
}

fn available(r: Records<'_>, point: u32) -> bool {
    (r.u16(point + LIVE) as i16) < r.u16(point + LIMIT) as i16 && r.u16(point + REMAINING) != 0
}

fn change(r: Records<'_>, point: u32, method: u32, value: u32) {
    let field = point + FLAGS;
    match method {
        SET_ENABLED if value == 0 => r.set_u8(field, r.u8(field) | INHIBITED as u8),
        SET_ENABLED => {
            let flags = r.u16(field);
            if flags & INHIBITED != 0 {
                r.set_u16(point + TIME, 0);
                r.set_u16(field, flags & !INHIBITED);
            }
        }
        REQUEST if available(r, point) => {
            // A zero payload, including a PA Dreadnought request, uses
            // queue two. Increment the selected nibble alone. At 15 the
            // first queue sets the low bit of the second, even if set.
            let shift = if value == 0 { SECOND } else { FIRST };
            let flags = r.u16(field);
            let next = ((flags >> shift) & QUEUE) + 1;
            r.set_u16(field, (flags & !(QUEUE << shift)) | (next << shift));
        }
        _ => {}
    }
}

/// Process both paid and periodic orders at the end of one update.
/// Scripts run on either side of construction, with the original order
/// bound before the first script.
pub fn end_turn(
    r: Records<'_>,
    elapsed: u32,
    mut script: impl FnMut(u32) -> u32,
    mut create: impl FnMut(u32),
) {
    service(r, elapsed, |entry| {
        super::request(r, entry, &mut script, &mut create);
    });
}

pub fn service(r: Records<'_>, elapsed: u32, mut request: impl FnMut(u32)) {
    for entry in entries(r) {
        let point = r.u32(entry + DESCRIPTOR);
        // Keep this descriptor for the whole visit. Each attempt resolves
        // the entry anew, even when an earlier attempt filled the point.
        // Changes to the second queue take effect after the first drains.
        for shift in [FIRST, SECOND] {
            let count = (r.u16(point + FLAGS) >> shift) & QUEUE;
            for _ in 0..count {
                request(entry);
            }
        }
        let flags = r.u16(point + FLAGS) & 255;
        r.set_u16(point + FLAGS, flags);
        if !available(r, point) || flags & INHIBITED != 0 {
            continue;
        }
        // Exact expiry waits one more turn. Carry a negative remainder
        // into the next period and attempt at most once, even on a long turn.
        let due = r.u16(point + TIME).wrapping_sub(elapsed as u16);
        r.set_u16(point + TIME, due);
        if (due as i16) < 0 {
            r.set_u16(point + TIME, due.wrapping_add(r.u16(point + PERIOD)));
            request(entry);
        }
    }
}

//! One cell owns a front list of timed entries followed by permanent
//! decals in insertion order. The first protected entry also ends a sweep.
use super::{CELL, CLOCK, EXPIRY, FLAGS, GRID, POOL, ROWS, Records, STRIDE};
use crate::{cells::cell_index, pool};

pub(super) const NEXT: u32 = 64;
pub(super) const PROTECTED: u8 = 0x40;

/// Return the address of the link that leads to the wanted sprite.
/// The last link always leads to zero and is the insertion point for a decal.
fn link(r: Records<'_>, cell: u32, wanted: u32) -> u32 {
    let mut at = r.u32(GRID).wrapping_add(cell.wrapping_mul(4));
    loop {
        let node = r.u32(at);
        if node == 0 || node == wanted {
            return at;
        }
        at = node + NEXT;
    }
}

fn detach(r: Records<'_>, node: u32, old: i16) {
    if old >= 0 {
        let at = link(r, old as u32, node);
        if r.u32(at) == node {
            r.set_u32(at, r.u32(node + NEXT));
        }
    }
}

pub(super) fn relocate(r: Records<'_>, node: u32, x: i32, z: i32) {
    let cell = cell_index(x, z, r.u32(STRIDE));
    let old = r.u16(node + CELL) as i16;
    // A stored cell is only sixteen bits. Compare before narrowing.
    if old as u32 == cell {
        return;
    }
    detach(r, node, old);
    r.set_u16(node + CELL, cell as u16);
    let at = if (r.u32(node + EXPIRY) as i32) < 0 {
        link(r, cell, 0)
    } else {
        r.u32(GRID).wrapping_add(cell.wrapping_mul(4))
    };
    r.set_u32(node + NEXT, r.u32(at));
    r.set_u32(at, node);
}

pub fn remove(r: Records<'_>, node: u32) {
    detach(r, node, r.u16(node + CELL) as i16);
    pool::give_back(r, r.u32(POOL), node);
}

pub fn collect(r: Records<'_>) {
    let grid = r.u32(GRID);
    if grid == 0 {
        return;
    }
    let count = r.u32(ROWS).wrapping_mul(r.u32(STRIDE));
    if count.wrapping_sub(1) > i32::MAX as u32 {
        return;
    }
    // Reverse cell order determines which slot the next effect receives.
    for cell in (0..count).rev() {
        let mut at = grid + 4 * cell;
        loop {
            let node = r.u32(at);
            if node == 0 {
                break;
            }
            let end = r.u32(node + EXPIRY) as i32;
            if end < 0 || r.u8(node + FLAGS) & PROTECTED != 0 {
                break;
            }
            if (r.u32(CLOCK) as i32) < end {
                at = node + NEXT;
            } else {
                r.set_u32(at, r.u32(node + NEXT));
                pool::give_back(r, r.u32(POOL), node);
            }
        }
    }
}

pub(super) fn allocate(r: Records<'_>) -> u32 {
    let pool = r.u32(POOL);
    let first = pool::take(r, pool);
    if first != 0 {
        return first;
    }
    collect(r);
    pool::take(r, pool)
}

//! Game-thread lifetime. Returning to the menu preserves the profile and
//! the shared records. A nested exit can claim their cleanup only once.
#![forbid(unsafe_code)]
use crate::{
    actors::{PLAYER_COUNT, SESSION},
    input::window::{DISPLAY, MENU_ACTIVE},
    mainmenu::{CARD, layout::PATH},
    menu::{RESTORE, RUNNING, VISIT_PLAYERS},
    mission::{
        level::ROLE,
        loadout::{self, VISIT_OPTIONS},
        phase::{self, PHASE},
    },
    records::Records,
    render::{
        RENDERER,
        display::{FULL, GLIDE, HEIGHT, THRASH, WIDTH},
    },
    schedule::TIMERS,
    scripts::{SAMPLES, USERS},
};
use core::sync::atomic::{AtomicBool, Ordering};

#[cfg(test)]
mod tests;

pub const CLOSING: u32 = 0x4c988c;
const STARTED: u32 = 0x4c987c;
const DEFAULT_NAME: u32 = 0x48c95c;
const INITIAL_ARCHIVE: u32 = 0x48c91c;
pub(crate) const DEBUG_TEXT: u32 = 0x511e50;
const NAMES: u32 = 0x512000;
const LABELS: u32 = 0x48706c;
const FIELDS: [(u32, u32); 4] = [(SESSION, 244), (USERS, 400), (TIMERS, 128), (SAMPLES, 128)];

pub struct Cleanup(AtomicBool);
impl Cleanup {
    pub const fn idle() -> Self {
        Self(AtomicBool::new(false))
    }
    pub fn begin(&self) {
        self.0.store(true, Ordering::Relaxed);
    }
    pub fn take(&self) -> bool {
        self.0.swap(false, Ordering::Relaxed)
    }
}

pub fn prepare(r: Records<'_>) {
    r.copy(LABELS + 8, NAMES, 8);
    r.copy(LABELS, NAMES + 31, 8);
    r.set_u32(ROLE, u32::MAX);
    r.copy(INITIAL_ARCHIVE, PATH, 5);
}

pub fn allocate(r: Records<'_>, reserve: impl Fn(u32) -> u32) -> bool {
    r.set_u32(PLAYER_COUNT, 1);
    // Finish the four allocation attempts even when an earlier one failed.
    // Cleanup sees each original result, including zero.
    for (field, bytes) in FIELDS {
        r.set_u32(field, reserve(bytes));
    }
    r.set_u8(DEBUG_TEXT, 1);
    FIELDS.iter().all(|&(key, _)| r.u32(key) != 0)
}

pub fn release(r: Records<'_>, free: impl Fn(u32)) {
    for (key, _) in FIELDS {
        free(r.u32(key));
    }
}

pub fn software(r: Records<'_>) {
    if r.u32(RENDERER) != 0 {
        r.set_u32(RENDERER, 0);
    }
    for field in [GLIDE, THRASH] {
        if r.u8(field) != 0 {
            r.set_u8(field, 0);
        }
    }
}

pub fn dimensions(r: Records<'_>) {
    if r.u32(RENDERER) as i32 > 0 {
        r.set_u8(RESTORE, 1);
    }
    r.set_u32(WIDTH, 640);
    r.set_u32(HEIGHT, 480);
}

// One local profile per launch. These draws are independent of gameplay RNG.
fn draw(seed: &mut u32) -> u32 {
    *seed = seed.wrapping_mul(214_013).wrapping_add(2_531_011);
    (*seed >> 16) & 0x7fff
}

pub fn defaults(r: Records<'_>) {
    let visit = r.u32(SESSION);
    r.set_u32(visit, 3);
    for offset in [4, VISIT_OPTIONS[0], VISIT_OPTIONS[1]] {
        r.set_u32(visit + offset, 0);
    }
    r.set_u32(visit + 16, 4);
    let mut seed = 1;
    for i in 0..4 {
        r.set_u32(visit + 24 + 4 * i, draw(&mut seed) % 1000);
    }
    for seat in 0..2 {
        for (group, id) in (0..).zip(loadout::defaults()) {
            r.set_u32(visit + loadout::weapon(seat, group), u32::from(id));
        }
    }
    for (i, value) in [0, 0, 0, 0, 0, DEFAULT_NAME, 0].into_iter().enumerate() {
        r.set_u32(visit + phase::RESULT_A + 4 * i as u32, value);
    }
    for offset in [140, 144, 148, 92, 96, 20] {
        r.set_u32(visit + offset, 0);
    }
    r.set_u32(visit + VISIT_OPTIONS[0], 0);
    r.set_u32(visit + VISIT_PLAYERS, 1);
}

pub fn missions(
    r: Records<'_>,
    mut visit: impl FnMut(u32),
    mut result: impl FnMut() -> bool,
    mut menu: impl FnMut() -> u32,
) {
    r.set_u8(STARTED, 1);
    while r.u8(RUNNING) != 0 {
        if r.u8(PATH) != 0 {
            visit(PATH);
        }
        // A replay can clear the queued archive during a PA reload.
        if !result() && r.u8(PATH) != 0 {
            continue;
        }
        r.set_u32(PHASE, 0);
        if menu() == phase::LEAVE {
            r.set_u8(RUNNING, 0);
        }
    }
}

pub fn credits(r: Records<'_>) -> Option<u8> {
    r.set_u32(PHASE, phase::LEAVE);
    r.set_u8(MENU_ACTIVE, 1);
    let current = r.u8(RESTORE);
    let saved = r.u8(FULL);
    if r.u32(WIDTH) != 640 || r.u32(HEIGHT) != 480 {
        Some(saved)
    } else if current != saved {
        Some(current)
    } else {
        None
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Redraw {
    Card(u32),
    Picture(u32),
    Menu,
    Clear,
}
pub fn redraw(r: Records<'_>) -> Redraw {
    let surface = r.u32(CARD);
    let picture = r.u32(DISPLAY) as i32;
    if surface != 0 {
        Redraw::Card(surface)
    } else if picture > 0 {
        Redraw::Picture(picture as u32)
    } else if picture < 0 && r.u32(PHASE) != phase::LEAVE && r.u8(MENU_ACTIVE) != 0 {
        Redraw::Menu
    } else {
        Redraw::Clear
    }
}

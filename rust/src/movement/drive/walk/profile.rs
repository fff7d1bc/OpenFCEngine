//! A travel mode selects thrust and a clip, but jump launches also
//! advance the mode before the current force and animation are evaluated.
use super::super::BOX;
use super::{AIRBORNE, CLIP, CLIP_INDEX, Driver, Mode, REDUCE_LIFT, Request, USING};

const DELAY: u32 = 194;
const IDLE_TIME: u32 = 195;

#[derive(Default)]
pub(in super::super) struct Profile {
    pub clip: u8,
    pub thrust: i32,
    pub brake: bool,
    pub lateral: bool,
    pub lift: [i32; 2],
}

impl Profile {
    pub fn for_mode(mode: Mode) -> Self {
        let (clip, thrust) = match mode {
            Mode::SLOW_FORWARD => (6, 0xa000),
            Mode::SLOW_BACK => (7, -0xa000),
            Mode::FORWARD => (8, 0x18000),
            Mode::BACK => (9, -0x18000),
            Mode::SLOW_LEFT => (1, -0xa000),
            Mode::SLOW_RIGHT => (2, 0xa000),
            Mode::LEFT => (10, -0x10000),
            Mode::RIGHT => (11, 0x10000),
            Mode::USE_JUMP => (3, 0),
            Mode::PREPARE | Mode::LAUNCH => (4, 0),
            Mode::RUN_LAUNCH => (8, 0x18000),
            Mode::RUN_RISE => (8, 0),
            Mode::FAST_LAUNCH => (17, 0x40000),
            Mode::FAST_PREPARE | Mode::FAST_RISE => (17, 0),
            Mode::HARD_LANDING => (5, 0),
            _ => (0, 0),
        };
        let lift = match mode {
            Mode::LAUNCH => [0x78000, 0xa0000],
            Mode::RUN_LAUNCH => [0x64000, 0x85555],
            Mode::FAST_LAUNCH => [0x58000, 0x75555],
            _ => [0, 0],
        };
        Self {
            clip,
            thrust,
            lift,
            brake: matches!(mode, Mode::IDLE | Mode::USE_JUMP | Mode::HARD_LANDING),
            lateral: mode.lateral(),
        }
    }
}

fn stance(driver: Driver<'_>, using: bool) {
    // Operating equipment lowers the box while leaving its base fixed.
    let part = driver.r.u32(driver.live() + BOX) + 8;
    let height = if using { 204 } else { 294 };
    driver.r.set_u16(part + 2, height + 25);
    driver.r.set_u16(part + 8, height - 25);
}

fn idle_clip(driver: Driver<'_>, request: Request, turn_clip: u8) -> u8 {
    let r = driver.r;
    let actor = driver.body.key();
    let idle = actor + IDLE_TIME;
    if !request.still() {
        r.set_u8(idle, 0);
        return turn_clip;
    }
    let elapsed = r.u8(idle).wrapping_add(1);
    let continuing = r.u8(actor + CLIP_INDEX) != 0 && r.u8(actor + CLIP) == 16;
    if elapsed == 0 || continuing {
        r.set_u8(idle, 0);
        16
    } else {
        r.set_u8(idle, elapsed);
        turn_clip
    }
}

pub(super) fn choose(driver: Driver<'_>, request: Request, turn_clip: u8) -> Profile {
    let r = driver.r;
    let key = driver.body.key();
    let delay = r.u8(key + DELAY).saturating_sub(1);
    r.set_u8(key + DELAY, delay);
    let mode = driver.mode();
    if driver.flags() & USING != 0 && mode != Mode::USE_JUMP {
        stance(driver, false);
        driver.set_flags(driver.flags() & !USING);
    }
    let flags = driver.flags();
    if flags & AIRBORNE != 0 {
        let mut air = Profile {
            clip: r.u8(key + CLIP),
            ..Profile::default()
        };
        if delay == 1 && mode == Mode::RISE {
            if flags & REDUCE_LIFT == 0 {
                air.thrust = 0x1cccc;
            }
            driver.set_flags(flags & !REDUCE_LIFT);
        }
        return air;
    }

    let mut profile = Profile::for_mode(mode);
    match mode {
        Mode::IDLE => profile.clip = idle_clip(driver, request, turn_clip),
        Mode::LAUNCH => {
            r.set_u8(key + DELAY, 10);
            driver.set_mode(Mode::RISE);
        }
        Mode::RUN_LAUNCH => driver.set_mode(Mode::RUN_RISE),
        Mode::FAST_LAUNCH => driver.set_mode(Mode::FAST_RISE),
        Mode::USE_JUMP => {
            if flags & USING == 0 {
                stance(driver, true);
            }
            driver.set_flags(driver.flags() | USING);
        }
        _ if profile.clip == 0 => profile.clip = turn_clip,
        _ => {}
    }
    profile
}

//! Hover uses elapsed ticks to build steering on every movement step.
//! Ground thrust and ground velocity project onto the same plane but
//! use different multiplication precision.
use super::{
    AIRBORNE, Actions, Driver, HEIGHT, HOVER_IDLE, LANDED, Mode, NORMAL, POSITION, STEERING,
    Services, TURN, VELOCITY,
    controls::{Request, Turn},
    ground::probe,
    resolve, store_vector,
};
use crate::geometry::{coarse_cross, cross};

fn steer(driver: Driver<'_>, elapsed: u32, request: Request) -> i32 {
    let r = driver.r;
    let key = driver.pilot + STEERING;
    let old = r.u16(key) as i16;
    let ticks = elapsed as i16;
    let rate = match request.turn {
        Turn::Neither => 0,
        Turn::Right => old.max(0).wrapping_add(ticks),
        Turn::Left => old.min(0).wrapping_sub(ticks),
    }
    .clamp(-96, 96);
    r.set_u16(key, rate as u16);
    let queued = r.u8(driver.body.key() + TURN) != 0;
    let step = i32::from(rate) >> if queued { 3 } else { 1 };
    driver.turn(step, request.mode, false);
    if queued {
        return 0x6000;
    }
    // Drag ramps up only during the last 256 idle ticks.
    let idle = i32::from(r.u16(driver.pilot + HOVER_IDLE) as i16);
    0xccc + (((idle - 0x700).max(0) * 0x5334) >> 8)
}

fn accelerate(driver: Driver<'_>, actions: Actions, drag: i32) {
    let mode = driver.mode();
    let speed = match mode {
        Mode::SLOW_FORWARD => 0x3333,
        Mode::SLOW_BACK => -0x3333,
        Mode::FORWARD => 0x6666,
        Mode::BACK => -0x6666,
        Mode::SLOW_LEFT => -0x1000,
        Mode::SLOW_RIGHT => 0x1000,
        Mode::LEFT => -0x2000,
        Mode::RIGHT => 0x2000,
        _ => 0,
    };
    let airborne = driver.flags() & AIRBORNE != 0;
    let drag = if mode == Mode::HOVER_JUMP && !airborne {
        0x2666
    } else {
        drag
    };
    let diagonal = if mode.longitudinal() {
        actions.strafe()
    } else {
        Turn::Neither
    };
    let force = driver.thrust(speed, mode.lateral(), diagonal);
    let normal = driver.normal();
    let along_ground = coarse_cross(coarse_cross(normal, force), normal);
    let force = driver.hover_force(along_ground, drag, airborne);
    driver.integrate(force, mode == Mode::IDLE && !airborne, true);
}

fn land(driver: Driver<'_>, world: &mut impl Services) -> u32 {
    let previous = driver.advance();
    let mut normal = driver.normal();
    let ground = world.floor(probe(driver.position()), Some(&mut normal), true);
    let r = driver.r;
    store_vector(r, driver.pilot + NORMAL, normal);
    let actor = driver.body.key();
    let floor = ground
        .height
        .wrapping_add(i32::from(r.u16(actor + HEIGHT) as i16));
    driver.support(world, &ground);
    let height = driver.position()[1];
    let mut damage = 0;
    if floor > height {
        let flags = driver.flags();
        if flags & AIRBORNE != 0 {
            driver.set_flags((flags & !AIRBORNE) | LANDED);
            let vertical = driver.velocity()[1];
            if vertical < 0 {
                r.set_u32(driver.pilot + VELOCITY + 4, 0);
            }
            let impact = vertical.wrapping_neg();
            if impact > 0x50000 {
                driver.set_mode(Mode::HARD_LANDING);
                damage = driver.landing_damage(impact);
            }
        }
    } else if height.wrapping_sub(floor) >= 0xcc {
        if matches!(driver.mode(), Mode::SLOW_FORWARD | Mode::SLOW_BACK) {
            driver.set_mode(Mode::IDLE);
            let retry = world.floor(probe(previous), None, true);
            // The second test still measures against the original floor.
            let now = driver.position()[1];
            if retry.height > now || now.wrapping_sub(floor) < 0x333 {
                driver.retry(world, previous, retry.material);
                return 0;
            }
        }
        driver.set_flags(driver.flags() | AIRBORNE);
        return 0;
    }
    r.set_u32(actor + POSITION + 4, floor as u32);
    damage
}

pub(super) fn update(
    driver: Driver<'_>,
    world: &mut impl Services,
    elapsed: u32,
    steps: i32,
    actions: Actions,
) -> u32 {
    let request = actions.request(true);
    driver.set_mode(request.mode);
    let counter = driver.pilot + HOVER_IDLE;
    let idle = if request.mode == Mode::IDLE {
        (driver.r.u16(counter) as i16)
            .wrapping_add(elapsed as i16)
            .min(2048)
    } else {
        0
    };
    driver.r.set_u16(counter, idle as u16);
    world.follow(driver.body, request.sound());

    let mut damage = 0u32;
    for _ in 0..steps {
        let drag = steer(driver, elapsed, request);
        accelerate(driver, actions, drag);
        damage = damage.wrapping_add(land(driver, world));
        if driver.flags() & AIRBORNE == 0 {
            let normal = driver.normal();
            let velocity = cross(cross(normal, driver.velocity()), normal);
            store_vector(driver.r, driver.pilot + VELOCITY, velocity);
        }
        resolve(driver.r, world, driver.body);
    }
    driver.publish();
    damage
}

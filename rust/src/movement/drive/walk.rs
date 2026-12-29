//! A walk command is shared across substeps. Each step can ask the
//! animation for a transition. A later clip can then release a jump.
use super::{
    AIRBORNE, Actions, Driver, JUMP_FLAGS, LANDED, LOST, Mode, NORMAL, POSITION, REDUCE_LIFT,
    SPEED, STEEP, Selection, Services, Track, Transition, USING, VELOCITY, Vec3,
    controls::{Request, Turn},
    ground::probe,
    resolve, store_vector,
};
use crate::geometry::{dot, normalize, planar, root_q16, smooth};
use Transition::{Continue, EndClip, StartJump};
mod profile;
pub(super) use profile::Profile;

const CLIP: u32 = 186;
const DESCRIPTOR: u32 = 204;
const CLIP_INDEX: u32 = 217;
const OPTIONS: u32 = 3;
const WAIT_FOR_CLIP: u8 = 16;
const WAIT_FOR_JUMP: u8 = 32;

fn options(driver: Driver<'_>) -> u8 {
    driver
        .r
        .u8(driver.r.u32(driver.body.key() + DESCRIPTOR) + OPTIONS)
}

fn intent(driver: Driver<'_>, world: &mut impl Services, actions: Actions) -> Request {
    let running = matches!(
        driver.mode(),
        Mode::FORWARD | Mode::RUN_LAUNCH | Mode::RUN_RISE
    );
    if !actions.jump() || actions.using() || running || driver.flags() & STEEP != 0 {
        return actions.request(false);
    }
    // A step just ahead changes launch height and preparation time.
    let mut point = driver.position();
    let facing = crate::contacts::vector(driver.r, driver.body.key() + super::FACING);
    point[0] = point[0].wrapping_add(facing[0] >> 3);
    point[1] = point[1].wrapping_add(65536);
    point[2] = point[2].wrapping_add(facing[2] >> 3);
    let floor = world.floor(point, None, false);
    let rise = floor.height.wrapping_sub(driver.position()[1]);
    let mode = if rise <= 0xae1 {
        Mode::FAST_PREPARE
    } else {
        if rise > 0x2333 && driver.r.u8(driver.pilot + JUMP_FLAGS) & 1 == 0 {
            driver.set_flags(driver.flags() | REDUCE_LIFT);
        }
        Mode::PREPARE
    };
    Request {
        mode,
        turn: Turn::Neither,
    }
}

fn admit(driver: Driver<'_>, request: Request, actions: Actions) -> Transition {
    let mut mode = driver.mode();
    let mut flags = driver.flags();
    if flags & AIRBORNE == 0 && (mode.travel() || mode == Mode::RUN_RISE) && request.still() {
        mode = Mode::IDLE;
        driver.set_mode(mode);
    }
    if flags & (AIRBORNE | STEEP) != 0 {
        flags &= !WAIT_FOR_JUMP;
    }
    if mode == Mode::IDLE && request.mode == Mode::IDLE {
        flags &= !(WAIT_FOR_CLIP | WAIT_FOR_JUMP | LANDED);
    }
    driver.set_flags(flags);
    let mut transition = if flags & WAIT_FOR_CLIP != 0 {
        EndClip
    } else if flags & WAIT_FOR_JUMP != 0 {
        StartJump
    } else if actions.jump() && mode == Mode::FORWARD {
        return StartJump;
    } else {
        Continue
    };
    let landed = flags & LANDED != 0;
    let held = driver.r.u8(driver.body.key() + CLIP_INDEX) != 0;
    let (consume, commit) = change(mode, request.mode, landed, options(driver) & 2 != 0, held);
    if consume {
        transition = EndClip;
        driver.set_flags(flags & !LANDED);
    }
    if commit {
        driver.set_mode(request.mode);
    }
    transition
}

// Consuming a landing and adopting the command are independent decisions.
fn change(mode: Mode, request: Mode, landed: bool, locked: bool, held: bool) -> (bool, bool) {
    if locked {
        (landed, landed && request != Mode::IDLE)
    } else if request == mode || (!held && !landed) {
        (false, true)
    } else {
        (true, false)
    }
}

fn steer(driver: Driver<'_>, request: Request) -> u8 {
    driver.set_flags(driver.flags() & !LANDED);
    let mut amount = 0;
    let mut clip = 0;
    if driver.flags() & AIRBORNE == 0 && request.turn != Turn::Neither {
        let turn = if request.turn == Turn::Right { 32 } else { -32 };
        let speed = driver.r.u32(driver.body.key() + SPEED) as i32;
        amount = turn - (speed.wrapping_mul(turn) >> 9);
        clip = if amount > 0 { 15 } else { 14 };
    }
    driver.turn(amount, request.mode, true);
    clip
}

fn accelerate(driver: Driver<'_>, actions: Actions, profile: &Profile) {
    let diagonal = if driver.mode().longitudinal() && !actions.jump() {
        actions.strafe()
    } else {
        Turn::Neither
    };
    let mut force = driver.thrust(profile.thrust, profile.lateral, diagonal);
    let boost = driver.r.u8(driver.pilot + JUMP_FLAGS) & 1;
    force[1] = profile.lift[usize::from(boost)];
    driver.integrate(driver.walk_force(force), profile.brake, false);
}

fn advance(driver: Driver<'_>, world: &mut impl Services) -> Vec3 {
    let previous = driver.advance();
    if driver.velocity()[1] > 16 {
        // Only a rising unit needs a sweep at the top of the walker.
        let top = |mut point: Vec3| {
            point[1] = point[1].wrapping_add(0x24c0);
            point
        };
        if world.ceiling(top(previous), top(driver.position())) {
            let [x, _, z] = driver.velocity();
            store_vector(driver.r, driver.pilot + VELOCITY, [x / 2, 0, z / 2]);
        }
    }
    previous
}

fn above(height: i32, floor: i32) -> bool {
    floor <= height && height.wrapping_sub(floor) >= 0x333
}

fn ledge(driver: Driver<'_>, world: &mut impl Services, previous: Vec3, clip: &mut u8) -> bool {
    if !matches!(
        driver.mode(),
        Mode::SLOW_FORWARD | Mode::SLOW_BACK | Mode::SLOW_LEFT
    ) || driver.flags() & STEEP != 0
        || driver.r.u8(driver.live() + LOST) != 0
    {
        return false;
    }
    driver.set_mode(Mode::IDLE);
    *clip = 0;
    let retry = world.floor(probe(previous), None, true);
    if above(driver.position()[1], retry.height) {
        return false;
    }
    driver.retry(world, previous, retry.material);
    true
}

fn land(
    driver: Driver<'_>,
    world: &mut impl Services,
    previous: Vec3,
    clip: &mut u8,
) -> (u32, Vec3) {
    let mut normal = [0; 3];
    let ground = world.floor(probe(driver.position()), Some(&mut normal), true);
    let mut floor = ground.height;
    let pilot = driver.live();
    if driver.r.u8(pilot + LOST) != 0 {
        driver.r.set_u32(pilot + VELOCITY + 4, 0);
        floor = driver.position()[1].wrapping_sub(192);
    }
    driver.support(world, &ground);
    // Future acceleration uses the smoothed normal. This step's jump
    // decision still uses the original normal, even after a ledge retry.
    let history = normalize(driver.r, smooth(driver.normal(), normal));
    store_vector(driver.r, driver.pilot + NORMAL, history);
    let height = driver.position()[1];
    let mut damage = 0;
    if floor > height {
        let flags = driver.flags();
        let vertical = driver.velocity()[1];
        if flags & AIRBORNE != 0 {
            driver.set_flags((flags & !AIRBORNE) | LANDED);
            driver.r.set_u32(driver.pilot + VELOCITY + 4, 0);
            let impact = vertical.wrapping_neg();
            let limit = if options(driver) & 16 != 0 {
                0x80000
            } else {
                0x50000
            };
            if impact > limit {
                driver.set_mode(Mode::HARD_LANDING);
                damage = driver.landing_damage(impact);
            }
        } else if driver.mode() == Mode::RISE && vertical < -64 {
            driver.r.set_u32(driver.pilot + VELOCITY + 4, 0);
        }
    } else if above(height, floor) {
        if !ledge(driver, world, previous, clip) {
            driver.set_flags(driver.flags() | AIRBORNE);
        }
        return (0, normal);
    }
    driver
        .r
        .set_u32(driver.body.key() + POSITION + 4, floor as u32);
    (damage, normal)
}

fn contact(driver: Driver<'_>, world: &mut impl Services, clip: u8) {
    if driver.mode() == Mode::RUN_RISE && driver.flags() & LANDED == 0 {
        driver.set_flags(driver.flags() | AIRBORNE);
    }
    resolve(driver.r, world, driver.body);
    let key = driver.body.key();
    if clip != driver.r.u8(key + CLIP) || (clip != 0 && driver.r.u8(key + CLIP_INDEX) == 0) {
        world.select(Track::Body(driver.body), clip, Selection::Movement);
        driver.r.set_u8(key + CLIP, clip);
    }
}

fn rate(driver: Driver<'_>) -> u32 {
    let mode = driver.mode();
    if matches!(
        mode,
        Mode::USE_JUMP
            | Mode::PREPARE
            | Mode::LAUNCH
            | Mode::RISE
            | Mode::FAST_PREPARE
            | Mode::FAST_RISE
            | Mode::HARD_LANDING
    ) {
        return 160;
    }
    let velocity = driver.velocity();
    let speed = root_q16(dot(velocity, velocity) as u32) as i32;
    let mut rate = speed >> 8;
    let material = driver.traction();
    if material != 0 {
        rate = rate.wrapping_mul(4 - material);
    }
    let minimum = if mode == Mode::RUN_RISE {
        0x300
    } else if mode.longitudinal() {
        0x100
    } else {
        30
    };
    rate.max(minimum) as u32
}

fn slope(
    driver: Driver<'_>,
    world: &mut impl Services,
    normal: Vec3,
    transition: Transition,
) -> Transition {
    let mut flags = driver.flags() & !STEEP;
    if planar([normal[0], normal[2]]).0 > 0xa000 {
        flags |= STEEP;
    }
    driver.set_flags(flags);
    if transition != StartJump || flags & AIRBORNE != 0 {
        return transition;
    }
    if flags & STEEP == 0 {
        // The leading foot selects one of two running-jump clips.
        let frame = Track::Body(driver.body).frame(driver.r);
        let clip = if matches!(frame, 2..=5 | 18..=31) {
            55
        } else {
            54
        };
        world.select(Track::Body(driver.body), clip, Selection::Movement);
        driver.set_mode(Mode::RUN_LAUNCH);
        driver.set_flags(driver.flags() & !(WAIT_FOR_CLIP | WAIT_FOR_JUMP));
    }
    Continue
}

fn animate(driver: Driver<'_>, world: &mut impl Services, rate: u32, transition: Transition) {
    let result = world.advance(driver.body, Track::Body(driver.body), rate, transition);
    let done = result & 1 != 0;
    if done {
        driver.set_flags(driver.flags() & !WAIT_FOR_CLIP);
    } else if transition != Continue {
        let wait = if transition == StartJump {
            WAIT_FOR_JUMP
        } else {
            WAIT_FOR_CLIP
        };
        driver.set_flags(driver.flags() | wait);
    }
    // Six-bit sounds follow the completion bit, low ID first. A zero
    // between two sound events must reach the audio service as well.
    let mut events = result >> 1;
    while events != 0 {
        world.sound(driver.body, events & 63);
        events >>= 6;
    }
    if options(driver) & 4 != 0 {
        match driver.mode() {
            Mode::PREPARE => driver.set_mode(Mode::LAUNCH),
            Mode::FAST_PREPARE => driver.set_mode(Mode::FAST_LAUNCH),
            _ => {}
        }
    }
    if driver.r.u8(driver.body.key() + CLIP_INDEX) == 0 && done {
        driver.set_mode(Mode::IDLE);
        world.sound(driver.body, 39);
    }
}

pub(super) fn update(
    driver: Driver<'_>,
    world: &mut impl Services,
    steps: i32,
    actions: Actions,
) -> u32 {
    let request = intent(driver, world, actions);
    let mut damage = 0u32;
    for _ in 0..steps {
        let transition = admit(driver, request, actions);
        let turn_clip = steer(driver, request);
        let profile = profile::choose(driver, request, turn_clip);
        accelerate(driver, actions, &profile);
        let previous = advance(driver, world);
        let mut clip = profile.clip;
        let (impact, normal) = land(driver, world, previous, &mut clip);
        damage = damage.wrapping_add(impact);
        contact(driver, world, clip);
        let rate = rate(driver);
        let transition = slope(driver, world, normal, transition);
        animate(driver, world, rate, transition);
    }
    driver.publish();
    world.bounds(driver.body, Track::Body(driver.body).frame(driver.r));
    damage
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn movement_profiles_are_independent_of_clip_numbers() {
        let clips = [0, 6, 7, 8, 9, 1, 2, 10, 11, 3, 4, 4, 0, 8, 8, 17, 17, 17, 5];
        let thrust = [
            0, 40960, -40960, 98304, -98304, -40960, 40960, -65536, 65536, 0, 0, 0, 0, 98304, 0, 0,
            262144, 0, 0,
        ];
        for mode in 0..=255 {
            let profile = Profile::for_mode(Mode(mode));
            assert_eq!(profile.clip, *clips.get(mode as usize).unwrap_or(&0));
            assert_eq!(profile.thrust, *thrust.get(mode as usize).unwrap_or(&0));
            assert_eq!(profile.brake, matches!(mode, 0 | 9 | 18));
            assert_eq!(profile.lateral, (5..=8).contains(&mode));
            let lift = match mode {
                11 => [491520, 655360],
                13 => [409600, 546133],
                16 => [360448, 480597],
                _ => [0, 0],
            };
            assert_eq!(profile.lift, lift);
        }
    }

    #[test]
    fn a_landing_can_end_the_clip_without_changing_the_request() {
        for mode in 0..=255 {
            for request in 0..32 {
                for bits in 0..8 {
                    let landed = bits & 1 != 0;
                    let locked = bits & 2 != 0;
                    let held = bits & 4 != 0;
                    let mut expected = (false, false);
                    if locked {
                        if landed {
                            expected = (true, request != 0);
                        }
                    } else if request == mode {
                        expected = (false, true);
                    } else if held || landed {
                        expected = (true, false);
                    } else {
                        expected = (false, true);
                    }
                    assert_eq!(
                        change(Mode(mode), Mode(request), landed, locked, held),
                        expected
                    );
                }
            }
        }
        let levels = [
            i32::MIN,
            i32::MIN + 819,
            -1000,
            -819,
            -1,
            0,
            1,
            818,
            819,
            820,
            i32::MAX - 819,
            i32::MAX,
        ];
        for height in levels {
            for floor in levels {
                let gap = i64::from(height) - i64::from(floor);
                assert_eq!(
                    above(height, floor),
                    (819..=i64::from(i32::MAX)).contains(&gap)
                );
            }
        }
    }
}

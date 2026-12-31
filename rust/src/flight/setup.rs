//! Aircraft spawn from a shared definition. The captain modifies its aim
//! records by difficulty, then allocates a separate strategy and HUD record.
use super::{
    ANIMATION, Aircraft, Airspace, BANK, CADENCE, CAPTAIN_ACTOR, COUNTDOWN, DEFEND, DIRECTION,
    EVENT, FIRST_GUN, GOAL, HEIGHT, HOME, HOME_INTERVAL, LEVEL, LIMIT_X, LIMIT_Z, LOWER,
    LOWER_SCALE, METER, MODE, MOVEMENT, MOVEMENT_TIMER, NORMAL, OPTIONS, ORIGIN, OTHER_TEAM,
    POLICY, POSITION, PROXIMITY, PURSUIT_INTERVAL, RETREAT, RETURNING, RISING, SAVED_MOVEMENT,
    SAVED_SPEED, SAVED_STEERING, SEARCH_FIELD, SEARCH_MODE, SEARCH_RANGE, SEARCH_TIMER,
    SEARCH_VALUE, SECOND_GUN, SPEED, STATE, STEERING, TARGET, UPPER, UPPER_SCALE,
    playback::{Playback, Start},
    store_vector, vector, vitals,
};
use crate::{
    geometry::{facing, sincos},
    mission::assault::{Account, Force, POST_OWNERS, Scorecard},
    weapons::cadence,
};

const FIRST_AIM: u32 = 36;
const SECOND_AIM: u32 = 88;
const THIRD_AIM: u32 = 104;
const SPAWN_AT_GOAL: u8 = 1;
const HIGH: u8 = 2;
const GROUNDED: u8 = 4;
const OVERRIDE_XZ: u8 = 8;
const CPU_MODE: u32 = 156;

fn reciprocal(span: i32) -> u32 {
    0x8000_0000u32.checked_div((span << 3) as u32).unwrap_or(0)
}

// Keep current and maximum health independent on levels six and seven.
fn scaled_health(level: i32, maximum: i32) -> Option<u16> {
    let value = match level {
        ..=5 => {
            let steps = 7i32.wrapping_sub(level) >> 1;
            maximum.wrapping_sub(steps.wrapping_mul(maximum >> 2))
        }
        6 | 7 => return None,
        _ => maximum + ((level - 7) & 0xffff) * (maximum >> 3),
    };
    Some(value as u16)
}

fn home_forces(level: u32, draw: u32) -> (u32, Option<u32>) {
    if level == 0 {
        return (0, Some(0));
    }
    let ground = 9 - level.min(9) + (draw & 3);
    if ground >= 10 {
        (10, None)
    } else {
        (ground, Some(10 - ground))
    }
}

impl Aircraft<'_> {
    fn properties(self, source: u32) {
        let (r, a) = (self.r, self.key());
        let signed = |offset| i32::from(r.u16(source + offset) as i16);
        let mode = r.u8(source + 56);
        r.set_u8(a + MOVEMENT, if mode == 2 { RETURNING } else { mode });
        r.set_u8(a + OPTIONS, r.u8(source + 57));
        let interval = |offset| ((signed(offset) * 300) >> 8) as u16;
        r.set_u16(a + PURSUIT_INTERVAL, interval(76));
        let home = interval(78);
        r.set_u16(a + HOME_INTERVAL, home);
        let first = if self.movement() == NORMAL {
            r.u16(a + PURSUIT_INTERVAL)
        } else {
            home
        };
        r.set_u16(a + MOVEMENT_TIMER, first);
        r.set_u16(a + SEARCH_TIMER, u16::MAX);
        r.set_u16(a + RETREAT, u16::MAX);
        r.set_u32(a + TARGET, 0);
        r.set_u8(a + SEARCH_MODE, r.u8(source + 52));
        r.set_u8(a + SEARCH_FIELD, r.u8(source + 53));
        r.set_u16(a + SEARCH_VALUE, r.u16(source + 54));
        r.set_u16(a + PROXIMITY, r.u16(source + 60));
        r.set_u16(a + SEARCH_RANGE, r.u16(source + 58));
        r.set_u16(a + LIMIT_Z, (signed(72) >> 5) as u16);
        r.set_u16(a + LIMIT_X, (signed(74) >> 5) as u16);
        r.set_u16(a + LOWER, r.u16(source + 62));
        r.set_u16(a + HEIGHT, r.u16(source + 64));
        r.set_u16(a + UPPER, r.u16(source + 66));
        r.set_u16(a + STEERING, r.u16(source + 68));
        let speed = (signed(70) << 12) / 300;
        let options = r.u8(a + OPTIONS);
        r.set_u32(a + SPEED, speed as u32);
        r.set_u32(a + 132, (speed >> 8) as u32);
        if options & OVERRIDE_XZ != 0 {
            r.set_u32(a + POSITION + 8, (signed(80) << 9) as u32);
            r.set_u32(a + POSITION, (signed(82) << 9) as u32);
        }
    }

    fn support(self, world: &impl Airspace) -> i32 {
        let floor = world.floor(self.key() + POSITION);
        let altitude = floor.wrapping_add(self.half(HEIGHT) << 4);
        self.r.set_u32(self.key() + POSITION + 4, altitude as u32);
        floor
    }

    fn spawn(self, world: &impl Airspace) {
        let (r, a) = (self.r, self.key());
        let mut floor = self.support(world);
        self.store(ORIGIN, self.point(POSITION));
        if r.u8(a + OPTIONS) & SPAWN_AT_GOAL != 0 {
            self.home(world);
            self.store(POSITION, self.point(GOAL));
            floor = self.support(world);
        }
        // High wins if both bits are set.
        let options = r.u8(a + OPTIONS);
        let y = a + POSITION + 4;
        if options & HIGH != 0 {
            r.set_u32(y, r.u32(y).wrapping_add(0x20000));
        } else if options & GROUNDED != 0 {
            r.set_u8(a + MOVEMENT, RISING);
            r.set_u32(y, floor.wrapping_add(self.half(108) << 4) as u32);
        }
    }

    pub(super) fn heading(self, draw: u32) {
        let (sine, cosine) = sincos(self.r, draw as u16);
        let forward = [sine, 0, cosine];
        self.store(DIRECTION, forward);
        let side = [cosine, 0, -sine];
        self.actor
            .shape()
            .set_basis(self.r, facing(self.r, forward, side));
    }

    pub fn initialize(self, world: &impl Airspace, source: u32) {
        let (r, a) = (self.r, self.key());
        world.arm(source + FIRST_AIM, a + CADENCE);
        self.properties(source);
        self.spawn(world);
        // Heading lies between two home choices for a spawn at goal.
        self.store(BANK, [0; 3]);
        self.heading(world.draw());
        self.home(world);
        let middle = self.half(HEIGHT);
        r.set_u32(a + UPPER_SCALE, reciprocal(self.half(UPPER) - middle));
        r.set_u32(a + LOWER_SCALE, reciprocal(middle - self.half(LOWER)));
        let clips = self.clips();
        if clips != 0 {
            Playback(a + ANIMATION).initialize(r, clips, Start::Forward, 0);
        }
    }

    fn configure(self, flags: u32, bits: u16) {
        self.r
            .set_u16(flags, (self.r.u16(flags) & !7) | 0x20 | bits);
    }

    fn difficulty(self, state: u32) {
        let (r, a) = (self.r, self.key());
        let level = self.amount(LEVEL);
        let delta = level
            .wrapping_sub(3)
            .wrapping_mul(if level < 3 { 2048 } else { 1056 });
        let speed = self.word(SPEED).wrapping_add(delta);
        r.set_u32(a + SPEED, speed as u32);
        r.set_u32(state + SAVED_SPEED, speed as u32);
        r.set_u16(state + SAVED_STEERING, r.u16(a + STEERING));
        if let Some(health) = scaled_health(level, self.half(30)) {
            r.set_u16(a + 30, health);
            r.set_u16(a + 28, health);
        }
    }

    fn defaults(self, world: &impl Airspace, state: u32, source: u32) {
        let r = self.r;
        let draw = world.draw();
        self.threshold(state, draw);
        let other = r.u8(source + 84);
        r.set_u8(state + OTHER_TEAM, other);
        r.set_u8(state + SAVED_MOVEMENT, self.movement());
        r.set_u8(state + MODE, DEFEND);
        r.set_u32(self.session() + CPU_MODE, DEFEND.into());
        r.set_u16(state + COUNTDOWN, 0);
        let second = state + SECOND_GUN;
        let first = state + FIRST_GUN;
        let main = self.key() + CADENCE;
        for controller in [second, first, main] {
            r.set_u8(controller + cadence::FIELD, 4);
        }
        let value = cadence::VALUE;
        r.set_u16(second + value, other.into());
        r.set_u16(first + value, r.u16(second + value));
        r.set_u16(main + value, r.u16(first + value));
        r.set_u8(state + POLICY, (world.draw() & 1) as u8);
    }

    fn forces(self, world: &impl Airspace) {
        let r = self.r;
        r.clear(self.session() + POST_OWNERS, (EVENT - POST_OWNERS) as usize);
        let draw = if self.amount(LEVEL) > 0 {
            world.draw()
        } else {
            0
        };
        let session = self.session();
        let (ground, air) = home_forces(self.field(LEVEL), draw);
        r.set_u32(session + Force::Ground.home_queue(), ground);
        r.set_u32(session + Force::Ground.reserved(1), ground);
        // Saturating the ground queue preserves the previous air budget.
        if let Some(air) = air {
            r.set_u32(session + Force::Air.home_queue(), air);
            r.set_u32(session + Force::Air.reserved(1), air);
        }
        r.set_u32(session + Account::Funds.offset(1), 0);
    }

    pub fn initialize_captain(
        self,
        world: &impl Airspace,
        source: u32,
        initialize: impl FnOnce(),
        allocate: impl FnOnce() -> u32,
    ) -> Result<(), ()> {
        let (r, a) = (self.r, self.key());
        self.event(0);
        let level = self.amount(LEVEL).clamp(0, 9);
        r.set_u32(self.session() + LEVEL, level as u32);
        self.configure(source + FIRST_AIM + 2, if level < 1 { 6 } else { 2 });
        initialize();
        let state = allocate();
        if state == 0 {
            return Err(());
        }
        r.set_u32(a + STATE, state);
        // The common initializer can replace the difficulty and equipment.
        let bits = match self.amount(LEVEL) {
            ..=2 => 6,
            3..=6 => 2,
            _ => 0,
        };
        self.configure(source + SECOND_AIM + 2, bits);
        world.arm(source + SECOND_AIM, state + FIRST_GUN);
        world.arm(source + THIRD_AIM, self.state() + SECOND_GUN);
        let state = self.state();
        self.difficulty(state);
        self.defaults(world, state, source);
        self.forces(world);
        let player = r.player_key(0);
        store_vector(r, state + HOME, self.point(POSITION));
        store_vector(r, state, vector(r, player + POSITION));
        // Reservations are still present at the first strategy goal.
        #[cfg(all(feature = "module-tests", not(test)))]
        crate::module_tests::flight::initial_goal(self.actor);
        self.refresh_goal();
        let state = self.state();
        let start = Scorecard::CAPTAIN_OFFSET;
        r.clear(state + start, (FIRST_GUN - start) as usize);
        r.set_u32(CAPTAIN_ACTOR, a);
        vitals::reset(r, state + METER);
        vitals::initialize(r, self.state() + METER, self.half(28), self.half(30));
        Ok(())
    }
}

#[cfg(test)]
mod tests;

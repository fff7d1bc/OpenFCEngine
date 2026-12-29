//! Obstruction tests for follow views and temporary transformation views.
use super::{
    ACTIVE, ALTERNATE, CHANGING, GRANT, Host, OVERRIDE, Orbit, RETRY, Records, SESSION, Target,
    Vec3, byte, preset, reset,
};

const CEILING: i32 = 0x8000;
const BOUNDARY: u32 = 0x8000;
const RETRY_DELAY: i16 = 120;

fn blocked(host: &mut impl Host, origin: Vec3, mut eye: Vec3) -> bool {
    // Halve the whole segment until its midpoint is below the ceiling.
    // The test starts at the shortened end rather than the midpoint.
    if origin[1] < CEILING {
        while (eye[1].wrapping_add(origin[1]) >> 1) > CEILING {
            eye = core::array::from_fn(|i| eye[i].wrapping_add(origin[i]) >> 1);
        }
    }
    let mut hit = [0; 3];
    let surface = host.ray(eye, origin, Some(&mut hit));
    if surface & BOUNDARY == 0 {
        return surface != 0;
    }
    let reverse = host.ray(origin, hit, None);
    reverse != 0 && reverse & BOUNDARY == 0
}

impl Target {
    fn choose(&self, r: Records<'_>, host: &mut impl Host) -> u8 {
        // A single draw chooses a starting point among presets 9..16.
        let first = host.random() as u8 & 7;
        for offset in 0..8 {
            let index = 9 + ((first + offset) & 7);
            let orbit = Orbit::preset(r, self.heading, preset(i32::from(index)));
            let eye = orbit.position(r, self.pilot, self.center, self.heading);
            if !blocked(host, self.center, eye) {
                return index;
            }
        }
        // Keep -1 until the form change ends. A failed search must not
        // draw a new random number on each subsequent tick.
        u8::MAX
    }

    pub(super) fn temporary(&self, r: Records<'_>, host: &mut impl Host) {
        use crate::actors::SESSION_MODE;
        use crate::mission::phase::ASSAULT;
        let field = self.pilot + OVERRIDE;
        if r.u16(self.pilot + GRANT) != 0 {
            r.set_u8(field, 17);
        } else if r.u8(self.pilot + CHANGING) != 0
            && r.u32(r.u32(SESSION) + SESSION_MODE) != ASSAULT
        {
            if r.u8(field) == 0 {
                r.set_u8(field, self.choose(r, host));
            }
        } else {
            r.set_u8(field, 0);
        }
    }

    pub(super) fn retry(&self, r: Records<'_>, host: &mut impl Host, choices: u32, elapsed: i32) {
        let mut obstructed = |index: i32| {
            let entry = preset(byte(r, choices.wrapping_add_signed(index)));
            let orbit = Orbit::preset(r, self.heading, entry);
            let eye = orbit.position(r, self.pilot, self.anchor, self.heading);
            blocked(host, self.center, eye)
        };
        let active = self.pilot + ACTIVE;
        let retry = self.pilot + RETRY;
        let blocked = obstructed(byte(r, active));
        if !blocked && r.u8(active) == 1 {
            r.set_u16(retry, 0);
            return;
        }
        let wait = (r.u16(retry) as i16).wrapping_add(elapsed as i16);
        r.set_u16(retry, wait as u16);
        if wait <= RETRY_DELAY {
            return;
        }
        r.set_u16(retry, 0);
        // Prefer the original view. Keep a clear alternate if the
        // original is still blocked, even after the timer expires.
        if r.u8(active) != 1 && !obstructed(1) {
            reset(r, self.pilot);
            return;
        }
        if !blocked {
            return;
        }
        let alternate = self.pilot + ALTERNATE;
        let mut next = i32::from(r.u8(alternate).wrapping_add(1) as i8);
        if byte(r, choices.wrapping_add_signed(next)) < 0 {
            next = 2;
        }
        r.set_u8(alternate, next as u8);
        if obstructed(next) {
            r.set_u16(retry, RETRY_DELAY as u16);
        } else {
            r.set_u8(active, next as u8);
        }
    }
}

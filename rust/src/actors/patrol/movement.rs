//! Route policies and facing. A steering callback can replace the target
//! link, but the order and final clip still use this turn's chosen actor.
use super::*;
use crate::{
    contacts::{store_vector, vector},
    geometry::{folded_length, heading, world_axes},
};

const STOP: u32 = 64;

fn next_yaw(from: i32, to: i32, elapsed: u32) -> Option<i32> {
    // The dead zone tests the unwrapped difference. Only the subsequent
    // shortest turn is cyclic. A half-turn goes in the positive direction.
    let gap = to - from;
    if gap.abs() <= 64 {
        return None;
    }
    let arc = gap & 4095;
    let limit = ((elapsed.wrapping_mul(3) << 9) as i32) >> 8;
    let step = limit.min(arc.min(4096 - arc));
    Some((if arc > 2048 { from - step } else { from + step }) & 4095)
}

impl<H: Events> Patrol<'_, H> {
    pub(super) fn full_speed(&self) {
        let (r, a) = (self.r, self.key());
        let speed = r.u16(a + BASE_SPEED);
        r.set_u16(a + LIMIT, speed);
        r.set_u16(a + DESIRED, speed);
    }

    pub(super) fn cruise(&self) {
        let (r, a) = (self.r, self.key());
        if r.u8(a + OPTIONS) & 1 == 0 {
            r.set_u16(a + LIMIT, ((r.u16(a + BASE_SPEED) as i16) >> 2) as u16);
        }
        let limit = r.u16(a + LIMIT);
        if r.u16(a + DESIRED) as i16 > limit as i16 {
            r.set_u16(a + DESIRED, limit);
        }
    }

    fn pursue(&self, target: Actor, mode: u8) -> bool {
        let (r, a) = (self.r, self.key());
        if mode == 2 || self.actor.health(r) < 5 {
            return false;
        }
        let old = r.u32(a + TARGET);
        if old == 0 || (old != target.key() && mode != 1) {
            self.target(target);
            let flags = r.u32(a + FLAGS);
            if matches!((flags >> 24) & 15, 0 | 9..=14) {
                r.set_u32(a + FLAGS, command(flags, 2));
                r.set_u16(a + GOAL, target.number(r) & 0x7fff);
            }
        }
        r.set_u8(a + MODE, 1);
        self.full_speed();
        true
    }

    fn refuge(&self) -> bool {
        let (r, a) = (self.r, self.key());
        let graph = r.u32(a + ROUTE);
        let node = |i: i16| (graph + 4).wrapping_add_signed(12 * i32::from(i));
        let origin = node(r.u16(a + CURRENT) as i16);
        let xz = |key| i32::from(r.u16(key) as i16);
        // min_by_key keeps the first match. Reversing the iteration
        // selects the higher node index on a tie.
        let chosen = (0..r.u16(graph + 2) as i16)
            .rev()
            .filter(|&i| r.u8(node(i)) & 3 == 1)
            .min_by_key(|&i| {
                xz(origin + 6).abs_diff(xz(node(i) + 6))
                    + xz(origin + 10).abs_diff(xz(node(i) + 10))
            });
        let Some(index) = chosen else { return false };
        let flags = r.u32(a + FLAGS);
        r.set_u16(a + GOAL, index as u16);
        r.set_u8(a + MODE, 6);
        r.set_u32(a + FLAGS, command(flags, 6));
        self.full_speed();
        true
    }

    pub(super) fn change(&self, requested: u8, target: Option<Actor>) -> bool {
        let (r, a) = (self.r, self.key());
        let mode = self.mode();
        if matches!(mode, DYING | 8) {
            return false;
        }
        match requested {
            0 => {
                r.set_u8(a + MODE, 0);
                self.cruise();
                r.set_u32(a + FLAGS, command(r.u32(a + FLAGS), 0));
            }
            1 => return target.is_some_and(|other| self.pursue(other, mode)),
            5 => r.set_u16(a + DESIRED, 0),
            6 => return self.refuge(),
            DYING => {
                r.set_u8(a + MODE, DYING);
                self.request(58);
                let flags = self.actor.flags(r) | 1;
                let mask = self.actor.impact_channels(r);
                let selector = self.actor.effect_selector(r);
                self.actor.set_flags(r, flags);
                self.host.impact(selector, mask);
            }
            _ => {}
        }
        true
    }

    fn turn(&self, to: i32, elapsed: u32) {
        let (r, a) = (self.r, self.key());
        let from = i32::from(r.u16(a + YAW) as i16);
        let Some(yaw) = next_yaw(from, to, elapsed) else {
            return;
        };
        r.set_u16(a + YAW, yaw as u16);
        let shape = self.actor.shape();
        shape.set_basis(r, world_axes(r, yaw, 0, 0));
        shape.refresh_center(r);
        store_vector(r, a + 120, vector(r, a + 68));
        if r.u8(a + ACTION) == 0 {
            self.request(r.u8(a + TURN));
            self.host.step(elapsed);
            self.bounds();
        }
    }

    fn face(&self, target: Actor, elapsed: u32) {
        let (r, a) = (self.r, self.key());
        let [x, _, z] = self.actor.shape().center(r);
        let [tx, _, tz] = target.shape().center(r);
        let to = (heading(r, tz.wrapping_sub(z), tx.wrapping_sub(x)) >> 12) & 4095;
        let yaw = i32::from(r.u16(a + YAW) as i16);
        if to.abs_diff(yaw) > 64 {
            self.turn(to, elapsed);
        } else {
            self.request(r.u8(a + ATTACK));
        }
    }

    fn stopped(&self, target: Option<Actor>, distance: i32, elapsed: u32) {
        let (r, a) = (self.r, self.key());
        if (r.u16(a + NEXT) as i16) < -1 {
            if self.mode() != 5 {
                self.change(5, target);
            }
            if let Some(other) = target {
                self.face(other, elapsed);
            } else {
                self.request(0);
            }
            return;
        }
        if r.u16(a + DESIRED) as i16 > 0 {
            let direction = r.u16(a + ROUTE_YAW);
            if direction != r.u16(a + YAW) {
                self.turn(i32::from(direction as i16), elapsed);
                let current = r.u16(a + ROUTE_YAW);
                if (r.u16(a + YAW) as i16).abs_diff(current as i16) <= 64 {
                    r.set_u16(a + YAW, current);
                }
            } else {
                r.set_u32(a + FLAGS, r.u32(a + FLAGS) & !STOP);
                r.set_u32(a + SPEED, 0);
                self.host.pose();
                self.request(r.u8(a + SLOW));
            }
            return;
        }
        let mode = self.mode();
        if mode == 5 {
            return;
        }
        if let Some(other) = target
            && distance <= 16 * i32::from(r.u16(a + RANGE) as i16)
        {
            if r.u8(a + ACTION) != 2 {
                self.face(other, elapsed);
            }
            return;
        }
        if mode == 1 {
            self.change(0, target);
        }
        r.set_u16(a + DESIRED, r.u16(a + LIMIT));
    }

    fn running(&self, target: Option<Actor>, distance: i32, elapsed: u32) {
        let (r, a) = (self.r, self.key());
        let mode = self.mode();
        if let Some(other) = target
            && matches!(mode, 0 | 1 | 4)
            && distance <= 16 * i32::from(r.u16(a + STOP_DISTANCE) as i16)
            && r.u8(a + OPTIONS) & 128 == 0
        {
            if r.u32(a + SPEED) != 0 {
                r.set_u16(a + DESIRED, 0);
            } else {
                if mode == 0 {
                    self.change(1, target);
                }
                r.set_u32(a + FLAGS, r.u32(a + FLAGS) | STOP);
                r.set_u32(a + SPEED, 0);
                r.set_u16(a + DESIRED, 0);
                r.set_u16(a + YAW, r.u16(a + ROUTE_YAW));
                self.face(other, elapsed);
            }
        } else if r.u16(a + DESIRED) == 0 {
            r.set_u16(a + DESIRED, r.u16(a + LIMIT));
        }
    }

    fn retreat(&self) {
        let (r, a) = (self.r, self.key());
        if r.u8(a + OPTIONS) & NO_RETREAT != 0
            || self.actor.health(r) >= 5
            || matches!(self.mode(), DYING | 4 | 6)
            || self.change(6, None)
        {
            return;
        }
        let flags = r.u32(a + FLAGS);
        let code = (flags >> 24) & 15;
        if (1..=6).contains(&code) {
            r.set_u32(a + FLAGS, command(flags, code + 8));
        }
        r.set_u8(a + MODE, 2);
        self.full_speed();
    }

    fn order(&self, target: Option<Actor>) -> Option<Order> {
        let (r, a) = (self.r, self.key());
        self.retreat();
        match self.mode() {
            0 => {
                if target.is_some() {
                    self.change(1, target);
                }
                if r.u16(a + DESIRED) == 0 {
                    r.set_u16(a + DESIRED, r.u16(a + LIMIT));
                }
                return target.map(|_| Order::Pursue);
            }
            1 if target.is_none() => {}
            2 if r.u32(a + SAVED) == 0 => {}
            2 if (r.u32(a + SPEED) as i32) < i32::from(r.u16(a + BASE_SPEED) as i16) => {
                self.full_speed();
                return None;
            }
            3 => {
                let flags = r.u32(a + FLAGS);
                if flags & 0x0f00_0000 != 0 {
                    r.set_u32(a + FLAGS, command(flags, 0));
                }
                return None;
            }
            5 => {
                if target.is_some() {
                    self.change(1, target);
                    return Some(Order::Pursue);
                }
                let flags = r.u32(a + FLAGS);
                if flags & STOP == 0 {
                    if r.u32(a + SPEED) == 0 {
                        r.set_u32(a + FLAGS, flags | STOP);
                    }
                    if r.u16(a + DESIRED) != 0 {
                        r.set_u16(a + DESIRED, 0);
                    }
                }
                return None;
            }
            6 if r.u16(a + PREVIOUS) == r.u16(a + GOAL) => {
                if r.u16(a + CHARGES) as i16 >= 0 {
                    let config = r.u32(a + CADENCE);
                    r.set_u16(a + CHARGES, r.u16(config + 4));
                }
                r.set_u16(a + HEALTH, r.u16(a + MAX_HEALTH));
            }
            _ => return None,
        }
        self.change(0, None);
        Some(Order::Resume)
    }

    fn movement_clip(&self, has_target: bool) -> bool {
        let (r, a) = (self.r, self.key());
        let desired = if r.u8(a + FLAGS) & STOP as u8 != 0 {
            if r.u8(a + REQUESTED) == r.u8(a + TURN) {
                return false;
            }
            if has_target { r.u8(a + ATTACK) } else { 0 }
        } else {
            let fast = r.u8(a + OPTIONS) & 1 != 0
                || r.u32(a + SPEED) as i32 > (i32::from(r.u16(a + BASE_SPEED) as i16) >> 2) + 2;
            r.u8(a + if fast { FAST } else { SLOW })
        };
        self.request(desired)
    }

    pub(super) fn travel(&self, elapsed: u32) -> Option<Order> {
        let (r, a) = (self.r, self.key());
        self.host.drive(elapsed);
        if self.mode() != 6 && r.u16(a + CHARGES) == 0 {
            self.change(6, None);
        }
        let target =
            Actor::at(r.u32(a + TARGET)).filter(|other| other.id(r) == r.u32(a + TARGET_ID));
        let distance = target.map_or(0, |other| {
            let origin = self.actor.shape();
            let remote = other.shape();
            let (p, q) = (origin.center(r), remote.center(r));
            // Patrols measure XY first. Folding Z into that result can
            // cross the braking threshold a turn before a direct 3D test.
            let [x, y, z] = from_fn(|i| q[i].wrapping_sub(p[i]));
            folded_length([x, y, z])
                .wrapping_sub(remote.volume_radius(r))
                .wrapping_sub(origin.volume_radius(r))
        });
        if r.u32(a + FLAGS) & STOP != 0 {
            self.stopped(target, distance, elapsed);
        } else {
            self.running(target, distance, elapsed);
        }
        let order = self.order(target);
        // A later clip supersedes the force-field limit of that order.
        if self.movement_clip(target.is_some()) {
            None
        } else {
            order
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn turning_dead_zone_is_unwrapped_and_half_turn_is_positive() {
        assert_eq!(next_yaw(4095, 0, 1), Some(0));
        assert_eq!(next_yaw(0, 4095, 1), Some(4095));
        assert_eq!(next_yaw(0, 2048, 1), Some(6));
        assert_eq!(next_yaw(127, 191, 1), None);
        assert_eq!(next_yaw(127, 192, 1), Some(133));
    }
}

//! Movement on the simulation tick. A single tick may cross several
//! links. An exact landing advances history and skips interpolation.
use super::*;
use crate::actors::fields;

impl Graph {
    pub(super) fn occupy(self, r: Records<'_>, index: i32, entering: bool) {
        if index < 0 || index >= self.count(r) {
            return;
        }
        let slot = self.node(index) + TAIL;
        let users = r.u8(slot) & 15;
        if (entering && users == 15) || (!entering && users == 0) {
            return;
        }
        let changed = if entering { users + 1 } else { users - 1 };
        r.set_u8(slot, (r.u8(slot) & 0xf0) | changed);
    }
}

impl Route<'_> {
    fn commands(self) {
        let r = self.r;
        messages::consume(r, self.actor, |message| {
            let code = message.command;
            let value = i32::from(message.value(r));
            match code {
                1..=7 | 10..=15 => {
                    self.set_flags((self.flags() & 0xf0ff_ffff) | (u32::from(code - 1) << 24));
                    self.set(SELECTOR, value);
                }
                19 if value == 0 => {
                    self.set_flags(self.flags() | STOP);
                    self.set_speed(0);
                }
                19 => {
                    self.set(TARGET_SPEED, self.get(LIMIT));
                    self.set_flags(self.flags() & !STOP);
                }
                20 | 21 => {
                    let slot = self.graph().node(value);
                    let flags = r.u8(slot);
                    r.set_u8(
                        slot,
                        if code == 21 {
                            flags | CLOSED
                        } else {
                            flags & !CLOSED
                        },
                    );
                }
                22 => self.set(LIMIT, (value * 41 * 256 / 300) >> 4),
                _ => return false,
            }
            true
        });
    }

    fn rise(self, elapsed: u32) {
        let factor = product(reciprocal(self.get(LENGTH) << 7), self.progress());
        let elevation = (self.get(ALTITUDE) + (self.get(ORIGIN + 2) << 4)) << 4;
        let target = elevation.wrapping_add(product(factor, self.get(DELTA + 2) << 8));
        let key = self.actor.key() + fields::Y;
        let mut y = self.r.u32(key) as i32;
        if y < target {
            y = y.wrapping_add(self.get(LIMIT).wrapping_mul(elapsed as i32) >> 1);
        }
        if y < target {
            self.r.set_u32(key, y as u32);
        } else {
            // Completion signals the controller without snapping Y.
            self.set(TIMER, 0);
            self.set_flags(self.flags() & !ASCEND);
            self.set(TARGET_SPEED, self.get(LIMIT));
            self.set_speed(1);
        }
    }
    fn descend(self, host: &impl Services, elapsed: u32) {
        let r = self.r;
        let point = self.actor.position(r);
        let mut y = point[1];
        let mut floor = host.floor(r, point);
        let shape = self.actor.shape();
        if r.u32(shape.key()) != 0 {
            // Place the bottom of the current frame's first box on the floor.
            let bounds = shape.frame_box(r, shape.box_table(r));
            floor = floor.wrapping_add((half(r, bounds + 8) - half(r, bounds + 2)) << 4);
        }
        if y > floor {
            y = y.wrapping_sub(self.get(LIMIT).wrapping_mul(elapsed as i32) >> 1);
        }
        if y <= floor {
            y = floor;
            self.set_flags(self.flags() | ASCEND);
        }
        r.set_u32(self.actor.key() + fields::Y, y as u32);
    }

    pub fn update(self, host: &impl Services, elapsed: u32) -> u32 {
        self.commands();
        match self.flags() & (ASCEND | STOP) {
            0 => self.drive(host, elapsed),
            ASCEND if self.get(ALTITUDE) > 0 => {
                self.rise(elapsed);
                MOVED
            }
            STOP if self.get(ALTITUDE) > 0 => {
                self.descend(host, elapsed);
                MOVED
            }
            _ => 0,
        }
    }

    fn drive(self, host: &impl Services, elapsed: u32) -> u32 {
        if self.actor.handler(self.r) == handler::CARRIER {
            host.wreckage_motion(0);
        }
        let distance = self.distance(elapsed);
        if distance <= 0 {
            return 0;
        }
        self.set_progress(self.progress().wrapping_add(distance));
        let mut changes = 0;
        while self.progress() >> 8 >= self.get(LENGTH) {
            if !self.refresh(host, &mut changes) {
                if self.get(NEXT) == NO_SUCCESSOR && self.flags() & RETIRE_AT_END != 0 {
                    host.retire(self.r, self.actor);
                } else {
                    self.set_flags(self.flags() | STOP);
                    self.set_speed(0);
                    self.set_progress(self.get(LENGTH) << 8);
                }
                return 0;
            }
            changes |= self.advance(host);
            if self.progress() == 0 {
                self.corner_speed();
                return changes;
            }
        }
        self.position(host);
        changes |= MOVED;
        changes |= if self.flags() & TURN == DEPART {
            self.depart(host)
        } else {
            self.approach(host)
        };
        self.corner_speed();
        changes
    }

    // Ordinary animated vehicles clear the sample only when planning
    // or changing facing. Patrols leave their last fractional step.
    fn maneuver(self, host: &impl Services) {
        if self.actor.handler(self.r) == handler::ANIMATED {
            host.wreckage_motion(0);
        }
    }

    fn refresh(self, host: &impl Services, changes: &mut u32) -> bool {
        if self.get(NEXT) < 0 {
            self.maneuver(host);
            self.plan(host, false);
            if self.get(NEXT) < 0 {
                return false;
            }
            *changes |= FACED;
            return true;
        }
        if self.flags() & SNAP != 0 {
            if self.get(NEXT_PITCH) != self.get(PITCH) && self.flags() & LOCK_PITCH == 0 {
                self.set_pitch();
                self.pitch_vector();
                *changes |= FACED;
            }
            if self.get(NEXT_YAW) != self.get(YAW) && self.flags() & LOCK_YAW == 0 {
                self.set_yaw();
                self.yaw_vector();
                *changes |= FACED;
            }
            if *changes & FACED != 0 {
                self.maneuver(host);
            }
        }
        let flags = self.flags();
        if flags & TURN == APPROACH {
            self.set_flags((flags & !APPROACH) | DEPART);
        }
        true
    }

    fn reverse(self, host: &impl Services) {
        let r = self.r;
        let shape = self.actor.shape();
        let yaw = (self.get(NEXT_YAW) - 2048) & 4095;
        shape.set_basis(r, world_axes(r, yaw, 0, 0));
        shape.refresh_center(r);
        host.pose(r, self.actor);
        if self.flags() & LOCK_YAW == 0 {
            let [x, _, z] = vector(r, self.actor.key() + DIRECTION);
            self.set(NEXT_YAW, (heading(r, z, x) >> 12) & 4095);
            self.set_yaw();
        }
    }

    fn advance(self, host: &impl Services) -> u32 {
        let r = self.r;
        for axis in [0, 2, 4] {
            self.set(
                ORIGIN + axis,
                self.get(ORIGIN + axis) + self.get(DELTA + axis),
            );
        }
        store_vector(
            r,
            self.actor.key() + DIRECTION,
            vector(r, self.base + NEXT_VECTOR),
        );
        for axis in [0, 2, 4] {
            self.set(DELTA + axis, self.get(NEXT_DELTA + axis));
        }
        let mut changes = 0;
        if self.reversing() {
            self.reverse(host);
            changes = MOVED | FACED;
        }
        // A pose callback can change the pending link. Leave and enter
        // separately even for the same node, then roll the history.
        self.graph().occupy(r, self.get(CURRENT), false);
        self.graph().occupy(r, self.get(NEXT), true);
        let prior = self.get(PREVIOUS);
        self.set(PREVIOUS, self.get(CURRENT));
        self.set(OLDER, prior);
        let carry = self.progress().wrapping_sub(self.get(LENGTH) << 8);
        self.set(CURRENT, self.get(NEXT));
        self.set(NEXT, PENDING);
        self.set(LENGTH, self.get(NEXT_LENGTH));
        self.set_progress(0);
        if carry > 0 && self.flags() & STOP == 0 {
            self.set_progress(carry);
        }
        changes
    }

    fn position(self, host: &impl Services) {
        let fraction = product(reciprocal(self.get(LENGTH) >> 1), self.progress());
        if self.actor.handler(self.r) == handler::RIG {
            host.wreckage_motion(fraction);
        }
        for axis in 0..3 {
            let delta = product(fraction, self.get(DELTA + 2 * axis));
            let mut position = (self.get(ORIGIN + 2 * axis) << 8).wrapping_add(delta);
            if axis == 1 && self.flags() & ASCEND == 0 {
                position = position.wrapping_add(self.get(ALTITUDE) << 4);
            }
            self.r.set_u32(
                self.actor.key() + fields::POSITION + 4 * axis,
                position as u32,
            );
        }
    }

    fn depart(self, host: &impl Services) -> u32 {
        let flags = self.flags();
        let mut changes = 0;
        if self.progress() >> 8 >= self.get(EXTENT) {
            if flags & SNAP == 0 {
                if flags & LOCK_YAW == 0 {
                    self.set_yaw();
                }
                if flags & LOCK_PITCH == 0 {
                    self.set_pitch();
                }
            }
            self.set_flags(flags & !TURN);
            if flags & ENABLE_BANK != 0 {
                self.clear_bank();
            }
        } else {
            changes = MOVED | FACED;
            if flags & SNAP == 0 {
                self.sample(self.progress());
            }
        }
        let flags = self.flags();
        if flags & SNAP == 0 {
            if changes != 0 || flags & LOCK_PITCH == 0 || flags & LOCK_YAW == 0 {
                self.maneuver(host);
            }
            if flags & LOCK_PITCH == 0 {
                self.pitch_vector();
            }
            if flags & LOCK_YAW == 0 {
                self.yaw_vector();
            }
        }
        changes
    }

    fn approach(self, host: &impl Services) -> u32 {
        let gap = remaining(self.r, self.base);
        if self.flags() & TURN == APPROACH && gap >> 8 < self.get(EXTENT) {
            if self.flags() & SNAP != 0 {
                return 0;
            }
            self.maneuver(host);
            self.sample(gap.wrapping_neg());
            // Only on approach, yaw lock freezes both heading components.
            if self.flags() & LOCK_YAW == 0 {
                self.pitch_vector();
                self.yaw_vector();
            }
            return MOVED | FACED;
        }
        if self.get(NEXT) < 0 {
            self.maneuver(host);
            self.plan(host, true);
        }
        0
    }
}

//! Actor shots can be probed before being committed. A successful probe
//! plays its sound, but only a commitment spends charges or launches a child.
use super::{
    cadence::{self as timer, SavedTarget},
    *,
};
use crate::actors::fields::FORWARD;
use crate::actors::{class, fields, pilots};
use crate::geometry::{dot, normalize};

const SEGMENT_KIND: u32 = 31;
const DESCRIPTORS: u32 = 32;
const POINT_EFFECT: u32 = 26;

pub trait Events: beam::Host {
    fn sound_at(&self, sound: u8, x: u32, z: u32);
    fn blocked(&self, r: Records<'_>, origin: Vec3, end: Vec3) -> bool;
    fn bolt(&self, r: Records<'_>, origin: Vec3, end: Vec3);
}

fn packet(mode: u16) -> u32 {
    let source = if mode & 128 != 0 { 0x80000 } else { 0 };
    source | u32::from(mode & 512) | u32::from(mode & 1024 == 0)
}

fn allowed(flags: u16, projection: i32) -> bool {
    if flags & 0x800 != 0 {
        return projection >= 62000;
    }
    let direction = if projection >= 60547 {
        1
    } else if projection <= -60547 {
        2
    } else {
        4
    };
    flags & direction == 0
}

fn target_blinking(r: Records<'_>, target: Actor) -> bool {
    let actor = match target.class(r) {
        class::PLAYER_PROXY => pilots::owner(r, target),
        class::PLAYER => target.key(),
        _ => return false,
    };
    pilots::blinking(r, r.u32(actor + PLAYER_DATA))
}

struct Shot {
    weapon: u32,
    actor: Actor,
    parent: u32,
    target: Option<Actor>,
    config: u32,
    origin: Vec3,
    direction: Vec3,
    flags: u32,
    child: u32,
    source_effect: bool,
    point_effect: Option<Vec3>,
    commit: bool,
}

fn reject(r: Records<'_>, host: &impl Events, w: u32, commit: bool) -> u8 {
    if commit {
        r.set_u16(w + timer::SHOTS, r.u16(w + timer::SHOTS).wrapping_add(1));
        r.set_u8(w + timer::PENDING, 0);
        let correction = (host.draw() as u8).wrapping_sub(56);
        r.set_u16(
            w + timer::TICKS,
            r.u16(w + timer::TICKS).wrapping_sub(correction.into()),
        );
    }
    0
}

impl Shot {
    fn recipient(&self) -> u32 {
        self.target.map_or(0, Actor::key)
    }
    fn launch(&mut self, r: Records<'_>, host: &impl Events, payload: Payload) {
        let mut launch = Launch {
            source: self.actor.key(),
            origin: self.origin,
            amount: self.config + AMOUNT,
            descriptor: self.config + DESCRIPTORS,
            flags: self.flags,
        };
        self.child = host.launch(r, &mut launch, payload);
        self.origin = launch.origin;
    }

    fn accept(self, r: Records<'_>, host: &impl Events) -> u8 {
        if self.commit {
            let charges = r.u16(self.weapon + timer::CHARGES) as i16;
            r.set_u8(self.weapon + timer::PENDING, 0);
            if charges >= 0 {
                r.set_u16(self.weapon + timer::CHARGES, (charges - 1) as u16);
            }
            if self.source_effect {
                let origin = (self.child == 0).then(|| placement(self.origin, 4));
                host.effect(
                    self.child,
                    r.u8(self.config + SOURCE_EFFECT),
                    origin.as_ref(),
                    false,
                );
            }
            if let Some(point) = self.point_effect {
                let mut data = placement(point, 5);
                data[0] = 2048;
                host.effect(0, r.u8(self.config + POINT_EFFECT), Some(&data), false);
            }
        }
        let z = r.u32(self.actor.key() + fields::Z);
        let x = r.u32(self.actor.key() + fields::POSITION);
        host.sound_at(r.u8(self.config + SOUND), x, z);
        1
    }

    fn aim(&self, r: Records<'_>, host: &impl Events, kind: u8) -> Vec3 {
        let Some(target) = self.target.filter(|_| kind != 7) else {
            return vector(r, self.actor.key() + FORWARD);
        };
        let point = target.shape().center(r);
        if kind == 2 && !target_blinking(r, target) {
            host.lead(
                r,
                Prediction {
                    origin: self.origin,
                    point,
                    direction: vector(r, target.key() + MOTION),
                    motion: r.u32(target.key() + SPEED) as i32,
                    speed: world(r.u16(self.config + RATE)),
                    reach: world(r.u16(self.config + REACH)),
                },
            )
        } else {
            normalize(
                r,
                core::array::from_fn(|i| point[i].wrapping_sub(self.origin[i])),
            )
        }
    }

    fn aligned(&mut self, r: Records<'_>, host: &impl Events) -> bool {
        let flags = self.weapon + timer::FLAGS;
        let jitter = |value: u32| (value & 8191) as i32 - 4096;
        if r.u8(flags) & 8 != 0 {
            self.direction[1] = self.direction[1].wrapping_add(jitter(host.draw()));
        }
        if r.u8(flags) & 16 != 0 {
            let draw = host.draw();
            self.direction[0] = self.direction[0].wrapping_add(jitter(draw));
            self.direction[2] = self.direction[2].wrapping_add(jitter(draw >> 16));
        }
        let checks = r.u16(flags);
        checks & 0x807 == 0
            || allowed(
                checks,
                dot(vector(r, self.actor.key() + FORWARD), self.direction),
            )
    }

    fn segment(&mut self, r: Records<'_>, host: &impl Events, target: Actor) {
        let point = match host.wall(r, self.origin, target.shape().center(r)) {
            Some(point) => point,
            None => {
                // Impact can move the target. The bolt ends at its old origin.
                let point = target.position(r);
                beam::impact(
                    r,
                    host,
                    self.actor,
                    target,
                    self.config + AMOUNT,
                    r.u8(self.config + SEGMENT_KIND),
                );
                point
            }
        };
        self.source_effect = false;
        host.bolt(r, self.origin, point);
        self.point_effect = (r.u8(self.config + POINT_EFFECT) != 0).then_some(point);
    }

    fn deliver(mut self, r: Records<'_>, host: &impl Events) -> u8 {
        // Jitter may have called a draw observer. Fetch the action again.
        let kind = r.u8(self.config + timer::ACTION);
        match kind {
            8 | 9 => {
                if self.commit {
                    if kind == 9 {
                        let Some(target) = self.target else {
                            return reject(r, host, self.weapon, true);
                        };
                        self.direction = host.arc(
                            r,
                            world(r.u16(self.config + RATE)),
                            self.origin,
                            target.shape().center(r),
                            world(r.u16(self.config + REACH)),
                        );
                    }
                    self.launch(
                        r,
                        host,
                        Payload::Mine {
                            velocity: Some(self.direction),
                            absolute: kind == 9,
                        },
                    );
                }
            }
            10 | 11 => {
                if kind == 11 {
                    self.source_effect = false;
                }
                if self.commit {
                    beam::fire(
                        r,
                        host,
                        self.weapon,
                        self.actor,
                        self.origin,
                        self.target,
                        if kind == 11 { 8 } else { 1 },
                    );
                }
            }
            12 => {
                if self.commit {
                    let Some(target) = self.target else {
                        return reject(r, host, self.weapon, true);
                    };
                    self.segment(r, host, target);
                }
            }
            13 => {
                if self.commit {
                    host.area(r, self.actor, r.u32(self.weapon) + AMOUNT, None);
                    self.source_effect = false;
                }
            }
            14 | 17 => {
                if self.commit {
                    let amount = r.u32(self.weapon) + AMOUNT;
                    let socket = r.u8(self.weapon + timer::SOCKET);
                    let model = self.actor.key() + MODEL;
                    let request = area::ribbon::Shot {
                        source: self.actor.key(),
                        parent: self.parent,
                        target: self.recipient(),
                        model,
                        socket,
                        amount,
                    };
                    if kind == 14 {
                        host.point(r, request);
                    } else {
                        host.chain(r, request);
                    }
                    self.source_effect = false;
                }
            }
            _ => {
                // Even a probe checks for a wall before accepting a projectile.
                if let Some(target) = self.target
                    && host.blocked(r, self.origin, target.shape().center(r))
                {
                    return reject(r, host, self.weapon, self.commit);
                }
                if self.commit {
                    let kind = r.u8(self.config + timer::ACTION);
                    self.launch(
                        r,
                        host,
                        Payload::Moving {
                            direction: self.direction,
                            target: if follows_target(kind) {
                                self.recipient()
                            } else {
                                0
                            },
                            kind,
                            options: u32::from((r.u16(self.weapon + timer::FLAGS) >> 12) & 3),
                            selector: r.u8(self.weapon + timer::FIELD),
                            operand: r.u16(self.weapon + timer::VALUE),
                            effect: r.u8(self.config + SOURCE_EFFECT),
                        },
                    );
                }
            }
        }
        self.accept(r, host)
    }
}

pub fn fire(
    r: Records<'_>,
    host: &impl Events,
    weapon: u32,
    actor: Actor,
    parent: u32,
    commit: bool,
) -> u8 {
    let target = match timer::saved_target(r, weapon) {
        SavedTarget::Empty => None,
        SavedTarget::Current(target) => Some(target),
        SavedTarget::Stale => return reject(r, host, weapon, commit),
    };
    let socket = r.u8(weapon + timer::SOCKET) as i8;
    let origin = host.socket(r, actor.key() + MODEL, socket as u32);
    let flags = packet(r.u16(weapon + timer::FLAGS));
    let config = r.u32(weapon);
    let effect = r.u8(config + SOURCE_EFFECT);
    let mut shot = Shot {
        weapon,
        actor,
        parent,
        target,
        origin,
        flags,
        config,
        source_effect: effect != 0,
        point_effect: None,
        commit,
        child: 0,
        direction: [0; 3],
    };
    let kind = r.u8(config + timer::ACTION);
    match kind {
        4..=6 | 20 => {
            if commit {
                let payload = match kind {
                    5 => Payload::Burst,
                    6 => Payload::Split {
                        target: shot.recipient(),
                        point: None,
                        kind: 0,
                        effect: 0,
                    },
                    _ => {
                        let Some(target) = target else {
                            return reject(r, host, weapon, true);
                        };
                        Payload::Split {
                            target: target.key(),
                            point: Some(target.shape().center(r)),
                            kind,
                            effect,
                        }
                    }
                };
                shot.launch(r, host, payload);
            }
            return shot.accept(r, host);
        }
        8 if r.u32(actor.key() + SPEED) != 0 => {
            if commit {
                shot.launch(
                    r,
                    host,
                    Payload::Mine {
                        velocity: None,
                        absolute: false,
                    },
                );
            }
            return shot.accept(r, host);
        }
        1..=3 | 7..=14 | 17..=19 | 21 => shot.direction = shot.aim(r, host, kind),
        _ => (), // No authored direction. Reuse the initial zero vector.
    }
    if !shot.aligned(r, host) {
        return reject(r, host, weapon, commit);
    }
    shot.deliver(r, host)
}

#[test]
fn every_packet_and_exclusion_bit_at_the_arc_boundaries() {
    let projections = [
        (i32::MIN, 2),
        (-60547, 2),
        (-60546, 4),
        (0, 4),
        (60546, 4),
        (60547, 1),
        (61999, 1),
        (62000, 1),
        (i32::MAX, 1),
    ];
    for flags in 0..=u16::MAX {
        let expected = ((u32::from(flags) & 0x80) << 12) + u32::from(flags & 512) + 1
            - u32::from((flags >> 10) & 1);
        assert_eq!(packet(flags), expected);
        for (dot, excluded) in projections {
            let pass = if flags & 0x800 != 0 {
                dot >= 62000
            } else {
                flags & excluded == 0
            };
            assert_eq!(allowed(flags, dot), pass);
        }
    }
}

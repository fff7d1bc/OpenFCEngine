//! A boost can expire while the sound plays. It still selects this shot's
//! variant, but the updated rounds determine the firing socket.
use super::*;
use crate::actors::fields::TEAM;
use crate::damage::{
    self,
    area::{Blast, Pattern},
};
use ammo::{Bank, Slot};

const MUZZLE: u32 = 764;

pub trait Player: Host {
    fn repeat(&self, actor: Actor, event: u8);
    fn player_wall(&self, r: Records<'_>, start: Vec3, end: Vec3) -> Option<Vec3>;
    fn blast(&self, r: Records<'_>, blast: Blast, origin: impl Fn() -> Vec3);
    fn player_bolt(
        &self,
        r: Records<'_>,
        span: u32,
        speed: u32,
        color: u32,
        start: Vec3,
        end: Vec3,
    );
}

fn link(r: Records<'_>, host: &impl Host, target: Actor, other: Actor, custom: Option<u32>) {
    let width = custom.map_or(48, |key| r.u16(key + 72));
    let head = host.attached(r, target, width);
    let end = custom.map_or(width, |key| tail_width(r, key, width));
    let tail = host.attached(r, other, end);
    let style = match custom {
        Some(key) => {
            let mut style = Style::custom(r, key);
            style.segments >>= 1;
            style
        }
        None => Style::new(6, [127, 127, 255], 1200, 32767, -6144),
    };
    host.strand(r, head, tail, style);
}

fn near(r: Records<'_>, target: Actor, other: Actor) -> bool {
    let center = |actor: Actor| actor.shape().key() + crate::contacts::CENTER;
    (0..3).all(|axis| {
        let delta = r
            .u32(center(other) + 4 * axis)
            .wrapping_sub(r.u32(center(target) + 4 * axis));
        (delta as i32).wrapping_abs() < 32768
    })
}

// Start both extra links at the first contact. The draw precedes the
// count check, and the next slot uses the live list after each impact.
fn chain(
    r: Records<'_>,
    host: &impl Host,
    actor: Actor,
    target: Actor,
    amount: u32,
    custom: Option<u32>,
) {
    let team = r.u8(actor.key() + TEAM);
    let draw = host.draw();
    let mut count = r.active().count();
    if count <= 0 {
        return;
    }
    let mut index = (draw % count as u32) as i32;
    let mut hits = 0;
    let mut visited = 0;
    while visited < count {
        if let Some(other) = r.active().get(index as u32)
            && other.id(r) as i32 > 0
            && other != target
            && r.u8(other.key() + TEAM) != team
            && other.flags(r) & 1 == 0
        {
            if near(r, target, other) {
                if hits == 2 {
                    return;
                }
                hits += 1;
                link(r, host, target, other, custom);
                impact(r, host, actor, other, amount, 8);
            }
            count = r.active().count();
        }
        index += 1;
        if index >= count {
            index = 0;
        }
        visited += 1;
    }
}

struct Special {
    actor: Actor,
    target: Option<Actor>,
    config: u32,
    boosted: bool,
    model: u32,
    parity: u8,
}

impl Special {
    fn contact(&self, r: Records<'_>, host: &impl Player, tip: Vec3, kind: u8) {
        if r.u8(self.config) == POINT {
            return;
        }
        let amount = self.config + AMOUNT;
        let spread = if self.boosted {
            r.u16(self.config + SPREAD) as i16
        } else {
            0
        };
        if spread > 0 {
            let blast = Blast {
                power: i32::from(r.u16(amount) as i16) as u32,
                radius: i32::from(spread) << 4,
                source: Some(self.actor),
                pattern: Pattern::Circle,
            };
            // A blast reads the target's position for every participant.
            host.blast(r, blast, || self.target.map_or(tip, |t| t.position(r)));
            let Some(target) = self.target else { return };
            if target.flags(r) & (0x20_0000 | damage::REJECT) != 0x20_0000 {
                return;
            }
        }
        if let Some(target) = self.target {
            impact(r, host, self.actor, target, amount, kind);
        }
    }

    fn visual(&self, r: Records<'_>, host: &impl Player, beam: &Beam, blocked: bool) {
        match r.u8(self.config) {
            STRAND => {
                beam.draw(r, host, 0);
                if self.boosted
                    && !blocked
                    && let Some(target) = self.target
                {
                    chain(
                        r,
                        host,
                        self.actor,
                        target,
                        self.config + AMOUNT,
                        beam.custom,
                    );
                }
            }
            10 => r.set_u8(r.u32(self.actor.key() + PLAYER_DATA) + MUZZLE, self.parity),
            SEGMENT => {
                let (span, base, color) = if self.boosted {
                    (768, 0x60000, 0x48c854)
                } else {
                    (512, 0x30000, 0x48c858)
                };
                let color = r.u32(color);
                let speed = base + (host.draw() & 0x1f000);
                host.player_bolt(r, span, speed, color, beam.origin, beam.point);
            }
            _ => {}
        }
    }

    fn effects(&self, r: Records<'_>, host: &impl Player, beam: &Beam) {
        // A source effect reuses the point placement, even for an empty
        // point code. With no visible hit its coordinates stay zero.
        let mut data = [0; 19];
        if beam.show_hit {
            data = placement(beam.point, 5);
            data[0] = 2048;
            let code = r.u8(self.config + POINT_EFFECT);
            if code != 0 {
                host.effect(0, code, Some(&data), true);
            }
        }
        if beam.source_effect != 0 {
            data[17] = self.model;
            data[18] = 96 << 8;
            host.effect(0, beam.source_effect, Some(&data), true);
        }
    }
}

pub fn special(r: Records<'_>, host: &impl Player, actor: Actor, index: u32, kind: u8) {
    let slot = Slot::of(r, actor, index);
    let target = Actor::at(r.u32(slot.player + TARGET));
    let Some(weapon) = slot.weapon(r) else { return };
    let bank = Bank::ready(slot.rounds(r, Bank::Boost));
    let config = bank.variant(weapon);
    host.repeat(actor, r.u8(config + SOUND));
    let parity = slot.parity(r);
    let base = slot.player + player::PLAYER_MODEL;
    let (model, custom) = if r.u8(config) == STRAND {
        (base, Source::Player.definition(r, config))
    } else {
        (base + u32::from(parity) * player::MODEL_BYTES, None)
    };
    let origin = host.socket(r, model, 0);
    let mut beam = Beam::new(r, origin, config, custom);
    beam.aim(r, host, Source::Player, config, actor, target);
    let shot = Special {
        actor,
        target,
        config,
        model,
        parity,
        boosted: bank == Bank::Boost,
    };
    let wall = host.player_wall(r, origin, beam.point);
    if let Some(point) = wall {
        beam.point = point;
        beam.show_hit = true;
    } else {
        shot.contact(r, host, beam.point, kind);
    }
    if r.u8(config) == POINT {
        host.point(
            r,
            area::ribbon::Shot {
                source: actor.key(),
                parent: actor.key(),
                target: target.map_or(0, Actor::key),
                model: base,
                socket: 0,
                amount: config + AMOUNT,
            },
        );
        return;
    }
    shot.visual(r, host, &beam, wall.is_some());
    shot.effects(r, host, &beam);
}

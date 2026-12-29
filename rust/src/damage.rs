//! Damage is delivered synchronously. A script or effect can replace the
//! current source, player proxy, partner slot or even the next recipient.
#![forbid(unsafe_code)]
use crate::actors::SESSION_MODE as MODE;
use crate::actors::fields::{
    BANDS, CONTACT_DAMAGE, DAMAGE_KIND as KIND, HEALTH, HIT_SCRIPT, KILLER, MAX_HEALTH as LIMIT,
};
use crate::actors::pilots::{BLOCK as PROFILE, PROXY};
use crate::actors::{self, Actor, PLAYER_COUNT, SESSION};
use crate::records::Records;

pub mod area;

const PUSH: u32 = 0x40;
pub const REJECT: u32 = 0x80;
pub(crate) const SKIP_BANDS: u32 = 0x40000;
const HIT: u32 = 0x0200_0000;
const IMPACT: u32 = 0x4000_0000;
const SOURCE_MASK: u32 = 0x3fff_ffff;

use crate::mission::codes::OVERRIDE;
const FEEDBACK: u32 = 162;
const EFFECT_TIME: u32 = 794;
const PROTECTION: u32 = 806;

#[derive(Clone, Copy)]
#[repr(C)]
pub struct Packet {
    pub id: u32,
    pub source: u32,
    pub amount: u16,
    pub flags: u8,
}

#[derive(Clone, Copy)]
pub enum Contact {
    Actor(Actor),
    Impact {
        source: Option<Actor>,
        number: u32,
        amount: i16,
        kind: u8,
    },
}

impl Contact {
    fn amount(self, r: Records<'_>) -> i16 {
        match self {
            Self::Actor(other) => r.u16(other.key() + CONTACT_DAMAGE) as i16,
            Self::Impact { amount, .. } => amount,
        }
    }

    fn killer(self, r: Records<'_>) -> Option<u32> {
        match self {
            Self::Actor(other) => Some(other.id(r)),
            Self::Impact { source, .. } => source.map(|a| a.id(r) | IMPACT),
        }
    }

    fn mark(self, r: Records<'_>, actor: Actor) {
        let key = actor.key() + KIND;
        match self {
            Self::Actor(_) => r.set_u8(key, r.u8(key) & 15),
            Self::Impact { kind, .. } if kind > 1 => r.set_u8(key, r.u8(key) | ((kind & !1) << 3)),
            _ => {}
        }
    }
}

#[derive(Clone, Copy)]
pub enum Recipient {
    Ordinary,
    Player,
}

pub trait Effects {
    fn protected(&mut self, r: Records<'_>, actor: Actor, target: Recipient) -> bool;
    fn injury(&mut self, r: Records<'_>, actor: Actor, previous: i16);
    fn script(&mut self, r: Records<'_>, actor: Actor, program: u32, dead: bool, number: u32);
    fn shake(&mut self, r: Records<'_>, actor: Actor, strength: u32);
    fn impact(&mut self, actor: Actor);
}

fn script(r: Records<'_>, host: &mut impl Effects, actor: Actor, number: u32) {
    let program = r.u32(actor.key() + HIT_SCRIPT);
    if program != 0 {
        host.script(r, actor, program, actor.health(r) < 0, number);
    }
}

fn injury(r: Records<'_>, host: &mut impl Effects, actor: Actor, previous: i16, flags: u32) {
    if r.u8(actor.key() + BANDS) != 0 && flags & SKIP_BANDS == 0 {
        host.injury(r, actor, previous);
    }
}

fn deduct(
    r: Records<'_>,
    host: &mut impl Effects,
    actor: Actor,
    previous: i16,
    amount: i16,
) -> i16 {
    if host.protected(r, actor, Recipient::Ordinary) {
        previous
    } else {
        previous.wrapping_sub(amount)
    }
}

/// A packet has an unsigned strength. Its source and number remain live
/// through host calls. The hit flag follows any change of injury band.
pub fn packet(
    r: Records<'_>,
    host: &mut impl Effects,
    actor: Actor,
    read: impl Fn() -> Packet,
) -> u32 {
    let amount = read().amount;
    if amount == 0 {
        return 0;
    }
    let previous = actor.health(r);
    let next = deduct(r, host, actor, previous, amount as i16);
    r.set_u16(actor.key() + HEALTH, next as u16);
    if next < 0 {
        if let Some(source) = Actor::at(read().source) {
            r.set_u32(actor.key() + KILLER, source.id(r));
        }
    } else {
        injury(r, host, actor, previous, actor.flags(r));
    }
    actor.set_flags(r, actor.flags(r) | HIT);
    script(r, host, actor, read().id & 0x7fff);
    u32::from(amount)
}

/// Contacts reject nonpositive signed halfwords. Both the hit flag and
/// damage kind are already visible when the injury callback runs.
pub fn contact(r: Records<'_>, host: &mut impl Effects, actor: Actor, hit: Contact) {
    let flags = actor.flags(r);
    if flags & REJECT != 0 {
        return;
    }
    let amount = hit.amount(r);
    if amount <= 0 {
        return;
    }
    let number = match hit {
        Contact::Actor(source) => u32::from(source.number(r)),
        Contact::Impact { number, .. } => number,
    };
    let previous = actor.health(r);
    let next = deduct(r, host, actor, previous, amount);
    actor.set_flags(r, flags | HIT);
    r.set_u16(actor.key() + HEALTH, next as u16);
    hit.mark(r, actor);
    if next < 0 {
        if let Some(id) = hit.killer(r) {
            r.set_u32(actor.key() + KILLER, id);
        }
    } else {
        injury(r, host, actor, previous, flags);
    }
    script(r, host, actor, number & 0x7fff);
}

fn feedback(amount: i32, limit: i16, previous: i16) -> (u16, u32) {
    let increment = amount.wrapping_mul(5120).wrapping_div(i32::from(limit));
    let strength = increment.wrapping_add(i32::from(previous)).max(0) as u32;
    (strength.min(450) as u16, strength.min(512))
}

fn alternate(r: Records<'_>) -> bool {
    r.u32(r.u32(SESSION) + MODE) != 0
}

fn proxy(r: Records<'_>, player: Actor) -> Actor {
    Actor::at(r.u32(player.key() + PROXY)).expect("live player proxy")
}

/// The partner gets just this step, including their own protection and
/// camera response. No script, hit flag or attribution is shared.
fn reduce(r: Records<'_>, host: &mut impl Effects, player: Actor, amount: i32) {
    if amount <= 0 {
        return;
    }
    let previous = player.health(r);
    let state = r.u32(player.key() + PROFILE);
    let slot = i32::from(player.player_slot(r) as i8);
    if r.u8(OVERRIDE.wrapping_add_signed(slot)) != 0
        || host.protected(r, player, Recipient::Player)
        || r.u16(state + PROTECTION) as i16 > 0
    {
        return;
    }

    let body = proxy(r, player);
    let remaining = (previous as u16).wrapping_sub(amount as u16);
    r.set_u16(player.key() + HEALTH, remaining);
    r.set_u16(body.key() + HEALTH, remaining);
    let limit = r.u16(player.key() + LIMIT) as i16;
    let impact = r.u32(player.key() + PROFILE) + FEEDBACK;
    let (stored, shake) = feedback(amount, limit, r.u16(impact) as i16);
    r.set_u16(impact, stored);
    host.shake(r, player, if alternate(r) { shake / 2 } else { shake });
    injury(r, host, player, previous, player.flags(r));
}

pub fn player_hit(r: Records<'_>, host: &mut impl Effects, player: Actor, amount: i32, id: u32) {
    if player.flags(r) & REJECT != 0 {
        return;
    }
    reduce(r, host, player, amount);
    if player.health(r) < 0 {
        r.set_u32(player.key() + KILLER, id);
    }
    if amount > 0 {
        let body = proxy(r, player);
        player.set_flags(r, player.flags(r) | HIT);
        body.set_flags(r, body.flags(r) | HIT);
    }
    if r.u32(player.key() + HIT_SCRIPT) != 0 {
        let number = actors::by_id(r, id & SOURCE_MASK)
            .map_or(u32::MAX, |a| u32::from(a.number(r) & 0x3fff));
        script(r, host, player, number);
    }
    if (r.u32(PLAYER_COUNT) as i32) <= 1 || alternate(r) {
        return;
    }
    for i in 0..2 {
        if u32::from(player.player_slot(r)) != i
            && let Some(partner) = Actor::at(r.player_key(i))
        {
            reduce(r, host, partner, amount);
        }
    }
}

pub fn player_contact(r: Records<'_>, host: &mut impl Effects, player: Actor, hit: Contact) {
    if let Contact::Actor(other) = hit
        && other.flags(r) & PUSH != 0
    {
        return;
    }
    let id = hit.killer(r).unwrap_or(0);
    let amount = hit.amount(r);
    if let Contact::Impact { kind: 16, .. } = hit {
        r.set_u16(r.u32(player.key() + PROFILE) + EFFECT_TIME, 600);
        host.impact(player);
    }
    hit.mark(r, player);
    if amount > 0 {
        player_hit(r, host, player, i32::from(amount), id);
    }
}

/// The common script observes temporary damage. Undo only the subtraction
/// before the player pass, preserving any script bonus and the old killer.
pub fn player_packet(
    r: Records<'_>,
    host: &mut impl Effects,
    player: Actor,
    read: impl Fn() -> Packet,
) {
    if read().source == player.key() {
        return;
    }
    let amount = packet(r, host, player, &read);
    if amount == 0 {
        return;
    }
    let body = proxy(r, player);
    body.set_flags(r, body.flags(r) | HIT);
    let restored = (player.health(r) as u16).wrapping_add(amount as u16);
    r.set_u16(player.key() + HEALTH, restored);
    let id = Actor::at(read().source).map_or(0, |source| source.id(r));
    player_hit(r, host, player, amount as i32, id);
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    const PLAYER: u32 = 0x4b0000;
    const STATE: u32 = 0x4b1000;
    const BODY: u32 = 0x4b2000;
    const SOURCE: u32 = 0x4b3000;

    struct Observer<'a> {
        records: Records<'a>,
        scripts: Vec<(bool, u32, i16)>,
        bonus: i16,
        effects: u32,
    }

    impl Effects for Observer<'_> {
        fn protected(&mut self, _: Records<'_>, _: Actor, _: Recipient) -> bool {
            false
        }
        fn injury(&mut self, _: Records<'_>, _: Actor, _: i16) {
            unreachable!()
        }
        fn shake(&mut self, _: Records<'_>, _: Actor, _: u32) {}
        fn impact(&mut self, _: Actor) {
            self.effects += 1;
        }
        fn script(&mut self, _: Records<'_>, actor: Actor, _: u32, dead: bool, number: u32) {
            let r = self.records;
            let hp = actor.health(r);
            self.scripts.push((dead, number, hp));
            if self.scripts.len() == 1 {
                r.set_u16(actor.key() + HEALTH, hp.wrapping_add(self.bonus) as u16);
            }
        }
    }

    fn world(f: impl FnOnce(Records<'_>, &mut Observer<'_>, Actor)) {
        fixture(0x4a0000, 0x80000, |r| {
            let mut observer = Observer {
                records: r,
                scripts: Vec::new(),
                bonus: 0,
                effects: 0,
            };
            r.set_u32(PLAYER + PROFILE, STATE);
            r.set_u32(PLAYER + PROXY, BODY);
            r.set_u16(PLAYER + LIMIT, 20);
            r.set_u32(SESSION, 0x4b4000);
            r.set_u32(actors::HEAD, SOURCE);
            r.set_u32(SOURCE + 8, 77);
            r.set_u16(SOURCE + 20, 0xc063);
            f(r, &mut observer, Actor::at(PLAYER).unwrap());
        });
    }

    #[test]
    fn packet_and_contact_disagree_on_signed_halfwords() {
        world(|r, host, player| {
            let other = Actor::at(SOURCE).unwrap();
            for amount in 0..=u16::MAX {
                let read = || Packet {
                    id: 1,
                    source: SOURCE,
                    amount,
                    flags: 0,
                };
                r.set_u16(PLAYER + HEALTH, 20);
                player.set_flags(r, 0);
                assert_eq!(packet(r, host, player, read), u32::from(amount));
                assert_eq!(player.health(r) as u16, 20u16.wrapping_sub(amount));
                assert_eq!(player.flags(r) & HIT != 0, amount != 0);
                r.set_u16(SOURCE + CONTACT_DAMAGE, amount);
                for hit in [
                    Contact::Actor(other),
                    Contact::Impact {
                        number: 0,
                        source: None,
                        amount: amount as i16,
                        kind: 0,
                    },
                ] {
                    r.set_u16(PLAYER + HEALTH, 20);
                    player.set_flags(r, 0);
                    contact(r, host, player, hit);
                    assert_eq!(player.flags(r) & HIT != 0, (1..=32767).contains(&amount));
                }
            }
        });
    }

    #[test]
    fn player_marks_and_starts_effects_even_without_damage() {
        world(|r, host, player| {
            for kind in 0..=u8::MAX {
                for low in 0..16 {
                    r.set_u8(PLAYER + KIND, low);
                    host.effects = 0;
                    let hit = Contact::Impact {
                        source: None,
                        number: 0,
                        amount: 0,
                        kind,
                    };
                    player_contact(r, host, player, hit);
                    let stored = r.u8(PLAYER + KIND);
                    assert_eq!(stored, (((kind / 2) % 16) * 16) | low);
                    assert_eq!((stored >> 3) & 0x1e, kind & 30);
                    assert_eq!(host.effects, u32::from(kind == 16));
                }
            }
        });
    }

    #[test]
    fn packet_reverses_only_the_original_subtraction() {
        world(|r, host, player| {
            r.set_u32(PLAYER + HIT_SCRIPT, 1);
            for (amount, bonus, shield, left) in [
                (10, 0, 0, 0),
                (11, 0, 0, -1),
                (11, 0, 1, 10),
                (11, 0, -1, -1),
                (11, 3, 0, 2),
                (11, 3, 1, 13),
            ] {
                r.set_u16(PLAYER + HEALTH, 10);
                r.set_u16(STATE + PROTECTION, shield as u16);
                host.bonus = bonus;
                host.scripts.clear();
                player_packet(r, host, player, || Packet {
                    id: 0xc005,
                    source: SOURCE,
                    amount,
                    flags: 0,
                });
                assert_eq!(
                    host.scripts,
                    [
                        (amount > 10, 0x4005, 10 - amount as i16),
                        (left < 0, 99, left)
                    ]
                );
                assert_eq!(player.health(r), left);
                assert_eq!(r.u32(BODY + 36) & HIT, HIT);
            }
        });
    }

    #[test]
    fn feedback_wraps_before_division_and_clamps_independently() {
        for amount in [0u32, 1, 7, 9, 10, 11, 100, 65535, 419431, 838861, u32::MAX] {
            for limit in [-23i16, -1, 1, 100, 600, 1250, 32767] {
                for prior in [i16::MIN, -1, 0, 1, 449, 450, 511, 512, i16::MAX] {
                    let scaled = (u64::from(amount) * 0x1400) as i32;
                    let sum = (i64::from(scaled) / i64::from(limit) + i64::from(prior)) as i32;
                    let expected = (sum.clamp(0, 450) as u16, sum.clamp(0, 512) as u32);
                    assert_eq!(feedback(amount as i32, limit, prior), expected);
                }
            }
        }
        assert_eq!(feedback(9, 100, 1), (450, 461));
    }
}

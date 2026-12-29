//! Two independent damage indicators share the health value. The HUD
//! plays an alarm on each downward transition. Actors request an effect
//! on any change of injury band, including recovery.
use crate::actors::pilots::INDEX;
use crate::{actors::Actor, records::Records};

const TEMPLATE: u32 = 0x48c550;
const METERS: u32 = 84;
const STRIDE: u32 = 20;
pub(crate) const INJURY_PENDING: u32 = 0x4000;
const EMPTY: u8 = 0;
const LOW: u8 = 1;
const HIGH: u8 = 2;

pub fn reset(r: Records<'_>, meter: u32) {
    // Includes the per-meter alarm and two bytes shared with the HUD.
    for offset in (0..STRIDE).step_by(4) {
        r.set_u32(meter + offset, r.u32(TEMPLATE + offset));
    }
}

struct Gauge {
    amount: i32,
    scale: i32,
    threshold: i32,
    band: u8,
}

impl Gauge {
    fn new(amount: i32, maximum: i32) -> Self {
        let amount = amount.max(0);
        let threshold = maximum / 3;
        let scale = (96_i32 << 16).checked_div(maximum).unwrap_or(0);
        let band = if amount > threshold {
            HIGH
        } else if amount > 0 {
            LOW
        } else {
            EMPTY
        };
        Self {
            amount,
            scale,
            threshold,
            band,
        }
    }
}

pub fn initialize(r: Records<'_>, meter: u32, current: i32, limit: i32) {
    let gauge = Gauge::new(current, limit);
    r.set_u32(meter, limit as u32);
    r.set_u32(meter + 4, gauge.amount as u32);
    r.set_u32(meter + 8, gauge.scale as u32);
    r.set_u32(meter + 12, gauge.threshold as u32);
    r.set_u8(meter + 16, gauge.band);
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Warning {
    Stable,
    Recovered,
    Drop(u8),
}

fn transition(previous: u8, current: i32, threshold: i32) -> Warning {
    // Exactly one third counts as high on update and low at creation.
    if current >= threshold {
        return Warning::Recovered;
    }
    match previous {
        HIGH => Warning::Drop(LOW),
        LOW if current == 0 => Warning::Drop(EMPTY),
        _ => Warning::Stable,
    }
}

/// Return the cue and the actor heard by this player. The caller can
/// play the alarm only after the new state has been written.
pub fn update(r: Records<'_>, block: u32, index: u32, amount: i32) -> Option<(u8, u32)> {
    let meter = block
        .wrapping_add(METERS)
        .wrapping_add(STRIDE.wrapping_mul(index));
    let current = amount.max(0);
    let threshold = r.u32(meter + 12) as i32;
    r.set_u32(meter + 4, current as u32);
    match transition(r.u8(meter + 16), current, threshold) {
        Warning::Stable => None,
        Warning::Recovered => {
            r.set_u8(meter + 16, HIGH);
            None
        }
        Warning::Drop(next) => {
            r.set_u8(meter + 16, next);
            let player = r.u8(block + INDEX) as i8 as i32;
            Some((r.u8(meter + 19), r.player_key(player as u32)))
        }
    }
}

pub(crate) fn injury_band(health: i32, maximum: i32) -> u8 {
    if health <= maximum >> 2 {
        0
    } else if health < maximum >> 1 {
        1
    } else if health < maximum.wrapping_mul(3) >> 2 {
        2
    } else {
        3
    }
}

pub fn injury(r: Records<'_>, actor: Actor, previous: i32) {
    let now = actor.health(r);
    if now < 0 {
        return;
    }
    let limit = actor.max_health(r) as i32;
    let group = crate::effects::groups::Group(actor.effect_selector(r));
    if group.installed(r) && injury_band(previous, limit) != injury_band(i32::from(now), limit) {
        actor.set_flags(r, actor.flags(r) | INJURY_PENDING);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::effects::groups::AGGREGATES as EFFECTS;
    #[test]
    fn warning_drops_one_level_per_update_and_promotes_at_equality() {
        let bar = Gauge::new(33, 100);
        assert_eq!(
            (bar.amount, bar.scale, bar.threshold, bar.band),
            (33, 62914, 33, LOW)
        );
        assert_eq!(transition(LOW, 33, 33), Warning::Recovered);
        assert_eq!(transition(LOW, 32, 33), Warning::Stable);
        assert_eq!(transition(HIGH, 0, 33), Warning::Drop(LOW));
        assert_eq!(transition(LOW, 0, 33), Warning::Drop(EMPTY));
        assert_eq!(transition(255, 0, 33), Warning::Stable);
        assert_eq!(Gauge::new(0, 0).scale, 0);
        assert_eq!(Gauge::new(0, 0).band, EMPTY);
        assert_eq!(transition(EMPTY, 0, 0), Warning::Recovered);
        assert_eq!(Gauge::new(0, -3).band, HIGH);
        for n in i16::MIN..=i16::MAX {
            let bar = Gauge::new(i32::from(n), 300);
            assert_eq!(bar.amount, i32::from(n.max(0)));
            assert_eq!(bar.band, u8::from(n > 0) + u8::from(n > 100));
            assert_eq!(
                transition(bar.band, bar.amount, bar.threshold) == Warning::Recovered,
                n >= 100
            );
        }
    }
    #[test]
    fn falling_meter_keeps_the_alarm_and_an_injury_is_pending_until_consumed() {
        crate::records::fixture(0x480000, 0xb0000, |r| {
            let block = 0x491000;
            let meter = block + METERS;
            let actor = Actor::at(0x492000).unwrap();
            r.set_u8(TEMPLATE + 19, 57);
            r.set_player(0, actor.key());
            reset(r, meter);
            initialize(r, meter, 90, 90);
            for band in [LOW, EMPTY] {
                assert_eq!(update(r, block, 0, -1), Some((57, actor.key())));
                assert_eq!(r.u8(meter + 16), band);
            }
            assert_eq!(update(r, block, 0, 0), None);
            r.set_u16(actor.key() + 28, 25);
            r.set_u16(actor.key() + 30, 100);
            injury(r, actor, 26);
            assert_eq!(actor.flags(r), 0);
            r.set_u32(EFFECTS, 1);
            injury(r, actor, 26);
            assert_eq!(actor.flags(r), INJURY_PENDING);
        });
    }

    #[test]
    fn quarter_is_critical_while_half_and_three_quarters_round_up() {
        assert_eq!(
            [0, 24, 25, 26, 49, 50, 74, 75, 100].map(|hp| injury_band(hp, 100)),
            [0, 0, 0, 1, 1, 2, 2, 3, 3]
        );
        assert_eq!(injury_band(0, 1), 0);
    }
}

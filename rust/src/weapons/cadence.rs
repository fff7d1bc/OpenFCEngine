//! Three independent clocks govern actor fire. A pending shot freezes its
//! burst. Retargeting can publish scripts that change the controller itself.
use super::{Actor, Records, room, world};
use crate::actors::fields::EVENT_SCRIPT as SCRIPT;
use crate::actors::messages;
use crate::geometry::sincos;
use crate::targeting::search::Query;

pub(super) const TABLE: u32 = 0x4a2cb8;
pub(crate) const COUNT: u32 = 0x4a2fb8;
pub(super) const BYTES: u32 = 48;
const BLOCK_SCRIPT: u32 = 0x100000;
const ALTERNATE: u16 = 0x20;
const PRIORITY: u16 = 0x40;
const DISABLED: u16 = 0x100;
const REFRESH: u16 = 0x4000;
const NOTIFY_LOSS: u16 = 0x8000;

// Runtime cadence, followed by offsets in the shared configuration.
pub(crate) const FLAGS: u32 = 4;
pub(crate) const FIELD: u32 = 6;
pub(crate) const VALUE: u32 = 8;
const SCAN_MODE: u32 = 7;
pub(crate) const RANGE: u32 = 10;
const ACQUIRE: u32 = 12;
const RETAIN: u32 = 16;
pub(crate) const PERIOD: u32 = 20;
pub(crate) const COUNTDOWN: u32 = 22;
pub(crate) const TARGET: u32 = 24;
pub(crate) const TARGET_ID: u32 = 28;
pub(super) const CHARGES: u32 = 32;
pub(super) const PENDING: u32 = 34;
pub(super) const SOCKET: u32 = 35;
pub(super) const TICKS: u32 = 36;
pub(super) const SHOTS: u32 = 38;
pub(super) const ACTION: u32 = 1;
const INITIAL_CHARGES: u32 = 2;
const BURST: u32 = 6;
pub(super) const REST_TIME: u32 = 8;
pub(super) const SHOT_TIME: u32 = 10;

/// An empty slot allows untargeted fire. A stale one must reject the shot
/// even if the low 16 bits of the two actors' IDs match.
pub(super) enum SavedTarget {
    Empty,
    Current(Actor),
    Stale,
}

fn matches_saved_id(r: Records<'_>, weapon: u32, actor: Actor) -> bool {
    actor.id(r) == r.u32(weapon + TARGET_ID)
}

/// Read again at the point of firing. A script can replace the occupant
/// between a tracking decision and the shot.
pub(super) fn saved_target(r: Records<'_>, weapon: u32) -> SavedTarget {
    match Actor::at(r.u32(weapon + TARGET)) {
        None => SavedTarget::Empty,
        Some(actor) if matches_saved_id(r, weapon, actor) => SavedTarget::Current(actor),
        Some(_) => SavedTarget::Stale,
    }
}

/// Aiming and movement only follow the saved occupant. Leave the key
/// and ID intact so firing can still distinguish a stale link from no aim.
pub(crate) fn current_target(r: Records<'_>, weapon: u32) -> Option<Actor> {
    match saved_target(r, weapon) {
        SavedTarget::Current(actor) => Some(actor),
        SavedTarget::Empty | SavedTarget::Stale => None,
    }
}

pub trait Events {
    fn compacting(&self, actor: Actor, slot: u32);
    fn draw(&self) -> u32;
    fn announce(&self, r: Records<'_>, script: u32, dead: bool, number: u32, source: Actor);
    fn retained(
        &self,
        r: Records<'_>,
        source: Actor,
        target: Actor,
        range: u32,
        cutoff: u32,
    ) -> bool;
    fn find(&self, r: Records<'_>, source: Actor, query: Query) -> Option<Actor>;
    fn fire(&self, r: Records<'_>, weapon: u32, actor: Actor, parent: u32, commit: u8) -> u8;
}

fn config(r: Records<'_>, key: u16) -> Option<u32> {
    let count = r.u32(COUNT) as i32;
    (0..count)
        .map(|i| TABLE + BYTES * i as u32)
        .find(|&row| u16::from(r.u8(row)) == key)
}

fn cutoff(r: Records<'_>, arc: u16) -> u32 {
    let half = ((arc as i16) / 2) as u16;
    if half >= 2048 {
        0xffff0000
    } else {
        sincos(r, half).1 as u32
    }
}

pub(super) fn period(units: i16) -> u16 {
    (i32::from(units) * 4096 / 218) as u16
}

pub fn initialize(r: Records<'_>, settings: u32, w: u32) {
    let key = r.u16(settings);
    if (key as i16) < 0 {
        r.set_u32(w, 0);
        return;
    }
    // Only initial setup binds an unknown key to the preceding row.
    r.set_u32(w, config(r, key).unwrap_or(TABLE - BYTES));
    r.set_u16(w + FLAGS, r.u16(settings + 2));
    r.set_u8(w + FIELD, r.u8(settings + 5));
    r.set_u16(w + VALUE, r.u16(settings + 6));
    r.set_u8(w + SCAN_MODE, r.u8(settings + 4));
    r.set_u32(w + ACQUIRE, cutoff(r, r.u16(settings + 8)));
    r.set_u32(w + RETAIN, cutoff(r, r.u16(settings + 10)));
    r.set_u16(w + RANGE, r.u16(settings + 12));
    let interval = period(r.u16(settings + 14) as i16);
    r.set_u16(w + COUNTDOWN, 0);
    let cfg = r.u32(w);
    r.set_u16(w + PERIOD, interval);
    let charges = r.u16(cfg + INITIAL_CHARGES);
    r.set_u32(w + TARGET, 0);
    r.set_u16(w + CHARGES, charges);
    r.set_u32(w + TARGET_ID, 0);
    r.set_u8(w + PENDING, 0);
    r.set_u8(w + SOCKET, 0);
    r.set_u16(w + TICKS, r.u16(cfg + SHOT_TIME));
    r.set_u16(w + SHOTS, r.u16(cfg + BURST));
}

fn commands(r: Records<'_>, events: &impl Events, w: u32, actor: Actor) {
    messages::consume(r, actor, |message| {
        let value = u16::from(message.value(r));
        match message.command {
            30 => {
                let flags = r.u16(w + FLAGS);
                r.set_u16(
                    w + FLAGS,
                    if value != 0 {
                        flags & !DISABLED
                    } else {
                        flags | DISABLED
                    },
                );
            }
            31..=35 => {
                r.set_u8(w + FIELD, message.command - 30);
                r.set_u16(w + VALUE, value);
            }
            38 => {
                if let Some(row) = config(r, value) {
                    r.set_u32(w, row);
                    r.set_u16(w + CHARGES, r.u16(row + INITIAL_CHARGES));
                }
            }
            _ => return false,
        }
        events.compacting(actor, message.index);
        true
    });
}

fn delay(interval: i16, draw: impl FnOnce() -> u32) -> u16 {
    if interval >= 0 {
        return interval as u16;
    }
    let span = u32::from(interval.unsigned_abs());
    (draw() % span + span / 2) as u16
}

fn advance(r: Records<'_>, events: &impl Events, w: u32, cfg: u32, elapsed: u16, flags: u16) {
    let shots = r.u16(w + SHOTS) as i16;
    let ticks = r.u16(w + TICKS).wrapping_add(elapsed);
    r.set_u16(w + TICKS, ticks);
    let mut interval = r.u16(cfg + if shots > 0 { SHOT_TIME } else { REST_TIME }) as i16;
    if (ticks as i16) < interval {
        return;
    }
    if shots > 0 {
        if flags & ALTERNATE != 0 {
            r.set_u8(w + SOCKET, 1u8.wrapping_sub(r.u8(w + SOCKET)));
        }
        r.set_u16(w + SHOTS, (shots - 1) as u16);
        interval = r.u16(cfg + SHOT_TIME) as i16;
    }
    let spent = delay(interval, || events.draw());
    r.set_u16(w + TICKS, r.u16(w + TICKS).wrapping_sub(spent));
    if shots > 0 {
        r.set_u8(w + PENDING, 1);
        return;
    }
    // Rearm only once. The first shot waits until a later call.
    let next = r.u16(cfg + SHOT_TIME) as i16;
    if r.u16(w + TICKS) as i16 > next {
        r.set_u16(w + TICKS, next as u16);
    }
    r.set_u16(w + SHOTS, r.u16(cfg + BURST));
}

fn due(r: Records<'_>, w: u32, elapsed: u16, requested: bool) -> bool {
    let remaining = r.u16(w + COUNTDOWN).wrapping_sub(elapsed);
    r.set_u16(w + COUNTDOWN, remaining);
    if remaining as i16 >= 0 {
        return false;
    }
    if !requested {
        r.set_u16(w + COUNTDOWN, 0);
    }
    requested
}

fn announce(r: Records<'_>, events: &impl Events, source: Actor, target: Option<Actor>) {
    let script = r.u32(source.key() + SCRIPT);
    if script != 0 && r.u8(script) != 0 && source.flags(r) & BLOCK_SCRIPT == 0 {
        let number = target.map_or(0, |t| u32::from(t.number(r) & 0x3fff));
        events.announce(r, script, source.health(r) < 0, number, source);
    }
}

/// A loss script may leave a new target in place. Only the shot itself
/// decides whether the new key and ID still match when it fires.
fn retain_target(r: Records<'_>, events: &impl Events, w: u32, source: Actor) -> bool {
    let keep = match saved_target(r, w) {
        SavedTarget::Empty => return false,
        SavedTarget::Stale => false,
        SavedTarget::Current(target) => events.retained(
            r,
            source,
            target,
            world(r.u16(w + RANGE)) as u32,
            r.u32(w + RETAIN),
        ),
    };
    if !keep {
        // The loss script can still inspect the previous ID.
        r.set_u32(w + TARGET, 0);
    }
    if r.u32(w + TARGET) == 0 && r.u16(w + FLAGS) & NOTIFY_LOSS != 0 {
        announce(r, events, source, None);
    }
    r.u32(w + TARGET) != 0
}

fn acquire(r: Records<'_>, events: &impl Events, w: u32, source: Actor, elapsed: u16) -> bool {
    let result = if due(r, w, elapsed, true) {
        r.set_u16(w + COUNTDOWN, r.u16(w + PERIOD));
        events.find(
            r,
            source,
            Query {
                field: r.u8(w + FIELD).into(),
                value: r.u16(w + VALUE) as i16 as u32,
                mode: r.u8(w + SCAN_MODE).into(),
                range: world(r.u16(w + RANGE)) as u32,
                cutoff: r.u32(w + ACQUIRE),
                prefer_priority: u8::from(r.u16(w + FLAGS) & PRIORITY != 0),
            },
        )
    } else {
        None
    };
    let persistent = r.u16(w + FLAGS) & REFRESH != 0;
    let Some(target) = result else {
        if !persistent {
            r.set_u32(w + TARGET, 0);
        }
        return false;
    };
    let already_tracking =
        persistent && target.key() == r.u32(w + TARGET) && matches_saved_id(r, w, target);
    if !already_tracking {
        announce(r, events, source, Some(target));
        // The script can replace this occupant. Publish its new identity.
        r.set_u32(w + TARGET, target.key());
        r.set_u32(w + TARGET_ID, target.id(r));
    }
    true
}

fn track_target(r: Records<'_>, events: &impl Events, w: u32, source: Actor, elapsed: u16) -> bool {
    // Read the refresh policy after any loss script has run.
    if retain_target(r, events, w, source) && r.u16(w + FLAGS) & REFRESH == 0 {
        return true;
    }
    if acquire(r, events, w, source, elapsed) {
        return true;
    }
    // A missed or deferred search can leave a target in place. The firing
    // code owns the final identity check and the cost of a rejected shot.
    r.u16(w + FLAGS) & REFRESH != 0 && r.u32(w + TARGET) != 0
}

pub fn update(
    r: Records<'_>,
    events: &impl Events,
    w: u32,
    elapsed: u16,
    actor: Actor,
    parent: u32,
    commit: u8,
) -> u8 {
    if !room(r) || r.u32(w) == 0 {
        return 0;
    }
    if let Some(parent) = Actor::at(parent) {
        commands(r, events, w, parent);
    }
    commands(r, events, w, actor);
    let cfg = r.u32(w);
    if r.u8(cfg + ACTION) == 0 {
        return 0;
    }
    let flags = r.u16(w + FLAGS);
    if flags & DISABLED != 0 || r.u16(w + CHARGES) == 0 {
        return 0;
    }
    if r.u8(w + PENDING) == 0 {
        advance(r, events, w, cfg, elapsed, flags);
        if r.u8(w + PENDING) == 0 {
            if flags & REFRESH != 0 {
                due(r, w, elapsed, false);
            }
            return 0;
        }
    }
    if r.u8(w + FIELD) != 0 && !track_target(r, events, w, actor, elapsed) {
        return 0;
    }
    events.fire(r, w, actor, parent, commit)
}

#[cfg(test)]
mod tests;

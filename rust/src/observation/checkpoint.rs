//! A live comparison runs before input, after a complete pass or after
//! publishing the result. It never advances the v1 recording observer.
#![forbid(unsafe_code)]
use super::{Entry, Records, Streams, actors, class, handler};
use crate::{
    actors::{
        orders,
        pilots::{self, buttons},
        storage::CHANNEL_ACTIVE,
    },
    input::keyboard::BUTTONS,
    menu,
    mission::assault::{Account, Force, POST_OWNERS},
    mission::{flow, flow::frame, level, loadout, phase},
    schedule, scripts,
    weapons::ammo::{Bank, Slot},
};

/// Mix numeric fields in schema order. Each group travels low word first.
struct Digest(u64);

impl Digest {
    const EMPTY: Self = Self(0xcbf29ce484222325);

    fn add(&mut self, values: impl IntoIterator<Item = u32>) {
        for value in values {
            self.0 = (self.0 ^ u64::from(value)).wrapping_mul(0x100000001b3);
        }
    }
}

/// Compare an ordered set of startup values without putting either
/// player's progress record on the wire. This is a consistency check.
#[cfg(not(test))]
pub(crate) fn agreement(words: impl IntoIterator<Item = u32>) -> [u32; 2] {
    let mut digest = Digest::EMPTY;
    digest.add(words);
    [digest.0 as u32, (digest.0 >> 32) as u32]
}

/// Sample a loaded mission before release. The six pairs cover visit state,
/// the first pilot, the second pilot, actors, mission rules and random draws.
#[cfg(not(test))]
pub(crate) fn read(r: Records<'_>) -> [u32; 12] {
    collect(
        r,
        actors::SCHEDULER.last_issued(),
        &crate::random::snapshot(),
    )
}

fn collect(r: Records<'_>, last_issued: u32, streams: &Streams) -> [u32; 12] {
    let session = r.u32(actors::SESSION);
    let mut random = Digest::EMPTY;
    for (words, cursor) in streams.rings() {
        random.add([cursor]);
        random.add(*words);
    }
    let groups = [
        visit(r, session),
        pilot(r, session, 0),
        pilot(r, session, 1),
        roster(r, last_issued),
        rules(r, session),
        random,
    ];
    core::array::from_fn(|i| (groups[i / 2].0 >> (32 * (i % 2))) as u32)
}

fn visit(r: Records<'_>, session: u32) -> Digest {
    let mut d = Digest::EMPTY;
    d.add([
        r.u32(frame::SERIAL),
        r.u32(actors::CLOCK),
        r.u32(frame::REAL_CLOCK),
        r.u32(actors::DELTA),
        r.u32(phase::PHASE),
        r.u32(phase::COUNTDOWN),
        r.u32(phase::PAUSED),
        r.u8(phase::FROZEN).into(),
        r.u8(phase::SPLIT).into(),
        r.u32(actors::PLAYER_COUNT),
        r.u32(session + actors::SESSION_MODE),
        r.u32(session + menu::VISIT_PLAYERS),
        r.u32(session + menu::VISIT_LEVEL),
        flow::status(r).expect("live session").0,
        r.u32(session + phase::RESULT_A),
        r.u32(session + phase::RESULT_B),
    ]);
    // The board freezes both the verdict and the statistics on first display.
    let board = r.u32(level::RESULTS);
    if board != 0 {
        d.add([r.u32(board + 8)]);
        d.add(crate::hud::results::statistics(r));
    }
    d
}

fn pilot(r: Records<'_>, session: u32, seat: u32) -> Digest {
    let mut d = Digest::EMPTY;
    d.add([r.u32(BUTTONS + 4 * seat)]);
    d.add([r.u32(session + loadout::VISIT_OPTIONS[seat as usize])]);
    let accounts = [Account::Funds, Account::Earned, Account::Outposts];
    d.add(accounts.map(|account| r.u32(session + account.offset(seat))));
    let key = r.player_key(seat);
    let Some(body) = actors::roster(r).find(|a| a.key() == key) else {
        return d;
    };
    if body.id(r) == 0 || body.class(r) != class::PLAYER {
        return d;
    }
    let p = r.u32(key + pilots::BLOCK);
    d.add([
        body.id(r),
        body.health(r) as u32,
        r.u16(key + pilots::HEADING).into(),
        r.u32(p + pilots::ACTIONS),
        r.u8(p + pilots::FORM).into(),
        r.u8(p + pilots::CHANGING).into(),
        r.u32(p + pilots::BLEND),
        r.u16(p + pilots::RESPAWN).into(),
        r.u16(p + pilots::BLINK).into(),
        r.u16(p + pilots::GRANT).into(),
        r.u16(p + pilots::SHAKE).into(),
        r.u8(p + 164).into(), // Camera mode
        r.u8(p + pilots::MAP_OPEN).into(),
        r.u8(p + pilots::MAP_GATE).into(),
    ]);
    d.add(body.position(r).map(|v| v as u32));
    d.add(
        [
            buttons::TARGET,
            buttons::USE,
            buttons::CAMERA,
            buttons::SPECIAL,
            buttons::MAP,
        ]
        .map(|button| button.state(r, p)),
    );
    // A discarded target leaves the previous ID behind.
    if r.u32(p + pilots::TARGET) != 0 {
        d.add([r.u32(p + pilots::TARGET_ID)]);
    }
    for i in 0..3 {
        let slot = Slot::of(r, body, i);
        d.add([
            r.u32(session + loadout::weapon(seat, i)),
            slot.rounds(r, Bank::Primary) as u32,
            slot.rounds(r, Bank::Boost) as u32,
            r.u32(slot.cooldown()),
        ]);
    }
    d
}

fn roster(r: Records<'_>, last_issued: u32) -> Digest {
    let mut d = Digest::EMPTY;
    d.add([last_issued, r.active().count() as u32]);
    for actor in actors::roster(r) {
        let uid = actor.id(r);
        d.add([uid]);
        if uid == 0 {
            continue;
        }
        let e = Entry::read(r, actor);
        d.add([
            // A script can select the full number, including the bit that
            // v1 discards when displaying this actor in a recording.
            actor.number(r).into(),
            e.kind.into(),
            e.method,
            actor.flags(r) & !CHANNEL_ACTIVE,
        ]);
        d.add(e.position.map(|v| v as u32));
        // Breakup actors inherit stale team and health fields.
        if e.method != handler::BREAKUP {
            d.add([e.team.into(), e.health]);
            // Entry clears everything from the first zero opcode onward.
            d.add(e.inbox.map(u32::from));
        }
        if e.kind == class::CAPTURE && e.method == handler::AIMING {
            d.add([r.u8(actor.key() + actors::capture::SIDE).into()]);
        }
    }
    d
}

fn rules(r: Records<'_>, session: u32) -> Digest {
    let mut d = Digest::EMPTY;
    #[cfg(any(test, not(feature = "module-tests")))]
    d.add(crate::mission::assault::checkpoint(r));
    // Opening draws, both teams' reservations, ownership and purchase queues.
    for (start, count) in [
        (session + 24, 4),
        (session + Force::Ground.reserved(0), 4),
        (session + POST_OWNERS, 17),
        (r.u32(scripts::SAMPLES), 32),
        (r.u32(scripts::USERS), 100),
        (r.u32(schedule::TIMERS), 32),
    ] {
        d.add((0..count).map(|i| r.u32(start + 4 * i)));
    }
    d.add((0..128).map(|i| u32::from(r.u8(scripts::BYTES + i))));
    // The spawn descriptor holds six halfwords between its references.
    // Flags include both paid queues, even when the point is blocked.
    let table = r.u32(orders::TABLE);
    let count = r.u32(table);
    d.add([count]);
    for i in 0..(count as i32).max(0) as u32 {
        let entry = r.u32(table + 4 + 4 * i);
        let order = r.u32(entry + 4);
        d.add([r.u32(r.u32(order + 40))]);
        d.add(
            (12..24)
                .step_by(2)
                .map(|offset| u32::from(r.u16(order + offset))),
        );
    }
    d
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{actors::fields, random::Stream, records::fixture};

    fn world(r: Records<'_>, base: u32) {
        r.set_u32(actors::SESSION, base);
        r.set_u32(scripts::SAMPLES, base + 0x100);
        r.set_u32(scripts::USERS, base + 0x200);
        r.set_u32(schedule::TIMERS, base + 0x400);
        r.set_u32(orders::TABLE, base + 0x500);
        r.set_u32(base + 0x500, 1);
        r.set_u32(base + 0x504, base + 0x600);
        r.set_u32(base + 0x604, base + 0x700);
        r.set_u32(base + 0x700 + 40, base + 0x800);
        r.set_u32(actors::HEAD, base + 0x1000);
        for seat in 0..2 {
            let a = base + (seat + 1) * 0x1000;
            r.set_player(seat, a);
            r.set_u32(a, a + 0x1000);
            r.set_u32(a + fields::ID, seat + 1);
            r.set_u8(a + fields::CLASS, class::PLAYER);
            r.set_u32(a + pilots::BLOCK, a + 256);
        }
        let debris = base + 0x3000;
        r.set_u32(debris + fields::ID, 3);
        r.set_u32(debris + fields::HANDLER, handler::BREAKUP);
    }

    #[test]
    fn relocation_local_controls_sound_and_recycled_bytes_are_invisible() {
        let snapshot = |base, seat| {
            fixture(0x490000, 0x90000, |r| {
                world(r, base);
                r.set_local(Some(seat), Some(seat));
                let player = r.player_key(seat);
                let debris = base + 0x3000;
                r.set_u32(player + fields::FLAGS, CHANNEL_ACTIVE);
                r.set_u8(player + fields::INBOX + 1, 12);
                r.set_u32(player + 256 + pilots::TARGET_ID, 9);
                r.set_u32(BUTTONS, 1 << 30);
                r.set_u32(debris + fields::HEALTH, base);
                r.set_u8(debris + fields::TEAM, seat as u8);
                collect(r, 3, &Streams::INITIAL)
            })
        };
        assert_eq!(snapshot(0x4b0000, 0), snapshot(0x500000, 1));
    }

    #[test]
    fn each_change_identifies_its_group_even_without_a_world_update() {
        fixture(0x490000, 0x90000, |r| {
            let base = 0x500000;
            world(r, base);
            let ready = collect(r, 3, &Streams::INITIAL);
            r.set_u32(BUTTONS + 4, 1 << 16);
            assert_ne!(collect(r, 3, &Streams::INITIAL), ready);
            r.set_u32(BUTTONS + 4, 0);
            r.set_u32(frame::SERIAL, 32);
            r.set_u32(level::RESULTS, base + 0x900);
            r.set_u32(base + 0x900, 1);
            r.set_u32(base + 0x904, 5);
            let before = collect(r, 3, &Streams::INITIAL);
            r.set_u32(base + 0x914, 42); // Stale data after the last column.
            assert_eq!(before, collect(r, 3, &Streams::INITIAL));
            for (key, group) in [
                (phase::FROZEN, 0),
                (base + phase::RESULT_B, 0),
                (base + 0x900 + 8, 0),
                (base + 0x90c, 0),
                (base + 0x910, 0),
                (BUTTONS, 1),
                (BUTTONS + 4, 2),
                (r.player_key(1) + 256 + pilots::RESPAWN, 2),
                (r.player_key(1) + fields::INBOX, 3),
                (r.u32(schedule::TIMERS), 4),
                (base + 0x700 + 17, 4), // Pending spawn
            ] {
                r.set_u8(key, 1);
                let after = collect(r, 3, &Streams::INITIAL);
                r.set_u8(key, 0);
                for i in 0..6 {
                    let pair = 2 * i..2 * i + 2;
                    let changed = before[pair.clone()] != after[pair];
                    assert_eq!(changed, i == group, "field {key:x}, group {i}");
                }
            }
            assert_eq!(collect(r, 3, &Streams::INITIAL), before);
        });
    }

    #[test]
    fn both_cursors_and_every_ring_are_observed_without_a_draw() {
        fixture(0x490000, 0x90000, |r| {
            world(r, 0x500000);
            for ring in [Stream::Primary, Stream::Secondary] {
                for seed in [0, 1111] {
                    let mut streams = Streams::from_seed(seed);
                    let before = collect(r, 3, &streams);
                    streams.take(ring);
                    let step = collect(r, 3, &streams);
                    assert_eq!(&before[..10], &step[..10]);
                    assert_ne!(&before[10..], &step[10..]); // Only the cursor changes for zero.
                    for _ in 0..20 {
                        streams.take(ring);
                    }
                    // Same cursor, different words if the seed was nonzero.
                    assert_eq!(step == collect(r, 3, &streams), seed == 0);
                }
            }
        });
    }
}

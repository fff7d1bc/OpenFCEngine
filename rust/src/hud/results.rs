//! Assault snapshots the statistics on first display. Later frames
//! walk that cache in script order and resolve the labels afresh.
use super::{
    CAPTAIN, CLOCK, PHASE, PLAYER_COUNT, Records, SESSION, SLOT_INDEX, font::Label, panel, player,
};
use crate::{
    actors::pilots::buttons,
    input::Latch,
    mission::phase::LEAVE,
    mission::{
        assault::{Account, Scorecard},
        level::{RESULTS, ROLE},
        phase::{BOARD, RELOAD},
    },
};
const STRINGS: u32 = 0x4871c4;
const CACHE_WORDS: u32 = 50;

/// Values shown for both sides, in the order the board drew them.
/// The unused suffix can contain data from a previous allocation.
#[cfg(any(test, not(feature = "module-tests")))]
pub(crate) fn statistics(r: Records<'_>) -> impl Iterator<Item = u32> {
    let cache = r.u32(RESULTS);
    let end = if cache != 0 && r.u32(cache) == 1 {
        r.u32(cache + 4).min(CACHE_WORDS)
    } else {
        0
    };
    (3..end).map(move |i| r.u32(cache + 4 * i))
}

fn value(r: Records<'_>, pilot: u32, key: u32) -> u32 {
    let card = || {
        if pilot != 0 {
            Scorecard::pilot(pilot)
        } else {
            Scorecard::captain(r.u32(r.u32(CAPTAIN) + crate::flight::STATE))
        }
    };
    match key {
        0..=11 => u32::from(card().column(r, key)),
        12..=14 => {
            let side = if pilot != 0 {
                r.u8(pilot + SLOT_INDEX) as i8
            } else {
                1
            };
            let account = match key {
                12 => Account::Outposts,
                13 => Account::Funds,
                _ => Account::Earned,
            };
            r.u32(account.at(r.u32(SESSION), side))
        }
        15 => r.u32(card().first_death()),
        16 => r.u32(card().first_outpost()),
        17 | 18 if pilot != 0 => r.u32(Scorecard::form_clock(pilot, (key - 17) as i8)),
        17 | 18 => 0,
        _ => {
            // Both pilots report their own total. Sky Captain borrows
            // the first pilot's total, with neither individual form time.
            let owner = if pilot != 0 {
                pilot
            } else {
                player(r, r.player_key(0))
            };
            let walker = r.u32(Scorecard::form_clock(owner, 0));
            let hovercraft = r.u32(Scorecard::form_clock(owner, 1));
            walker.wrapping_add(hovercraft)
        }
    }
}

fn statistic(r: Records<'_>, pilot: u32, key: u32) -> Label {
    let cache = r.u32(RESULTS);
    let cursor = r.u32(cache + 4);
    let at = cache + 4 * cursor;
    let number = if r.u32(cache) != 0 {
        r.u32(at)
    } else {
        let v = value(r, pilot, key);
        r.set_u32(at, v);
        v
    };
    r.set_u32(cache + 4, cursor + 1);
    if key < 15 {
        Label::format(format_args!("{}", number as i32))
    } else {
        let seconds = (number.wrapping_add(150) as i32) / 300;
        Label::format(format_args!("{:02}:{:02}", seconds / 60, seconds % 60))
    }
}
fn label(r: Records<'_>, index: u32) -> u32 {
    r.u32(r.u32(STRINGS) + 4 * index)
}

fn column(r: Records<'_>, pilot: u32, mut script: u32, x: i32, ink: u16) {
    let mut y = 33;
    loop {
        let code = u32::from(r.u8(script));
        script += 1;
        let text = match code {
            25 => {
                y += 9;
                continue;
            }
            26 => {
                y += 5;
                continue;
            }
            27 => return,
            64.. => statistic(r, pilot, code - 64),
            _ => Label::Record(label(r, code)),
        };
        text.draw(r, [x - text.width(r) / 4, y], ink);
        y += 9;
    }
}

fn begin(r: Records<'_>, allocate: impl FnOnce(u32) -> u32) {
    if r.u32(RESULTS) == 0 {
        let cache = allocate(4 * CACHE_WORDS);
        r.set_u32(RESULTS, cache);
        r.set_u32(cache, 0);
        let session = r.u32(SESSION);
        r.set_u32(
            cache + 8,
            u32::from(r.u32(session + 64) == r.u32(session + 68)),
        );
        if r.u32(PLAYER_COUNT) == 1 {
            let at = session + 76;
            let number = r.u32(at).wrapping_add(1) as i32;
            // "LEVEL " owns the first six bytes. The suffix must also
            // leave room for its terminator in the 12-byte title.
            if let Label::Number(bytes) = Label::format(format_args!("{number:02}"))
                && let Some(n) = bytes[..6].iter().position(|&b| b == 0)
            {
                let key = label(r, 2) + 6;
                for (i, &byte) in bytes[..=n].iter().enumerate() {
                    r.set_u8(key + i as u32, byte);
                }
            }
            if r.u32(cache + 8) == 0 {
                r.set_u32(at, r.u32(at).wrapping_add(1));
            }
        }
    }
    r.set_u32(r.u32(RESULTS) + 4, 3);
}

fn title(r: Records<'_>, key: u32, left: i32, width: i32, y: i32, ink: u16) {
    let text = Label::Record(label(r, key));
    text.draw(r, [left + width.wrapping_sub(text.width(r)) / 4, y], ink);
}

fn titles(r: Records<'_>) {
    panel(r, 1, [20, 62], [600, 356], true);
    panel(r, 0x6000, [20, 38], [300, 24], true);
    panel(r, 0x18, [320, 38], [300, 24], true);
    let loss = r.u8(r.u32(RESULTS) + 8) != 0;
    title(r, loss.into(), 10, 300, 20, 8);
    title(r, (!loss).into(), 160, 300, 20, 8);
    if r.u32(PLAYER_COUNT) == 1 {
        title(r, 2, 10, 600, 20, if r.u8(CLOCK) & 32 != 0 { 8 } else { 2 });
    }
}
fn prompt(r: Records<'_>) {
    panel(r, 0x300, [20, 418], [600, 24], true);
    let key = if r.u32(ROLE) as i32 >= 0 {
        24
    } else if r.u32(r.u32(RESULTS) + 8) == 0 && r.u32(PLAYER_COUNT) == 1 {
        23
    } else {
        22
    };
    title(r, key, 10, 600, 210, 8);
}

fn exit(r: Records<'_>, first: u32, second: u32) -> u32 {
    let either =
        |button: Latch| button.pressed(r, first) || second != 0 && button.pressed(r, second);
    if !either(buttons::CAMERA) && !either(buttons::MAP) {
        return BOARD;
    }
    let side = r.u32(ROLE);
    if side as i32 >= 0 {
        let owner = if side & 15 != 0 { second } else { first };
        if owner != 0 && buttons::CAMERA.pressed(r, owner) {
            LEAVE
        } else {
            BOARD
        }
    } else if either(buttons::MAP) {
        RELOAD
    } else {
        LEAVE
    }
}

/// Keep the board's one-turn delay independent of the two pilots.
/// A respawn skips camera input and panning a map overwrites pilot actions.
#[derive(Default)]
pub(crate) struct AgreedInput([u32; 2]);

impl AgreedInput {
    fn advance(&mut self, commands: [u32; 2]) -> u32 {
        use crate::input::Actions;
        match core::mem::replace(&mut self.0, commands) {
            [Actions::MAP, Actions::MAP] => RELOAD,
            [Actions::CAMERA, Actions::CAMERA] => LEAVE,
            _ => BOARD,
        }
    }
}

/// Draw the board and report whether the first pilot won.
pub(crate) fn board(
    r: Records<'_>,
    ballot: Option<&mut AgreedInput>,
    allocate: impl FnOnce(u32) -> u32,
) -> bool {
    begin(r, allocate);
    let first = player(r, r.player_key(0));
    let second = if r.u32(CAPTAIN) != 0 {
        0
    } else {
        player(r, r.player_key(1))
    };
    let a = super::actions(r, first, 0);
    let b = if second != 0 {
        super::actions(r, second, 1)
    } else {
        0
    };
    let agreed = ballot.map(|input| input.advance([a, b]));
    titles(r);
    let players = [0, first, second];
    for (script, x, owner, ink) in [
        (0x4871c8, 160, 0, 9),
        (0x4871e0, 40, 0, 2),
        (0x4871e0, 280, 0, 2),
        (0x4871f0, 100, 0, 2),
        (0x4871f0, 220, 0, 2),
        (0x487200, 40, 1, 8),
        (0x487210, 70, 1, 8),
        (0x487228, 100, 1, 8),
        (0x487200, 280, 2, 8),
        (0x487210, 250, 2, 8),
        (0x487228, 220, 2, 8),
    ] {
        column(r, players[owner], script, x, ink);
    }
    prompt(r);
    let phase = agreed.unwrap_or_else(|| exit(r, first, second));
    if phase == RELOAD {
        r.set_u32(PHASE, phase);
    }
    let cache = r.u32(RESULTS);
    if phase == LEAVE {
        r.set_u32(PHASE, phase);
    }
    r.set_u32(cache, 1);
    r.u32(cache + 8) == 0
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{records::fixture, render::packet::CURSOR};

    #[test]
    fn only_a_shared_board_command_can_end_a_vote() {
        use crate::input::Actions;
        let buttons = [0, Actions::MAP, Actions::CAMERA, Actions::USE];
        for a in buttons {
            for b in buttons {
                let mut ballot = AgreedInput::default();
                assert_eq!(ballot.advance([a, b]), BOARD);
                let result = ballot.advance([0; 2]);
                if a != b || a == 0 || a == Actions::USE {
                    assert_eq!(result, BOARD);
                } else {
                    assert_eq!(result, if a == Actions::MAP { RELOAD } else { LEAVE });
                }
                assert_eq!(ballot.advance([0; 2]), BOARD);
            }
        }
    }

    fn empty_board_scripts(r: Records<'_>) {
        for script in [0x4871c8, 0x4871e0, 0x4871f0, 0x487200, 0x487210, 0x487228] {
            r.set_u8(script, 27);
        }
    }

    #[test]
    fn lan_results_obey_the_previous_joint_vote_even_with_a_stale_camera_press() {
        use crate::actors::pilots::{ACTIONS, BLOCK};
        use crate::input::{Actions, keyboard::BUTTONS};

        fixture(0x480000, 0xa0000, |r| {
            let (first, second) = (0x501000, 0x509000);
            for (slot, actor, pilot) in [(0, 0x500000, first), (1, 0x508000, second)] {
                r.set_player(slot, actor);
                r.set_u32(actor + BLOCK, pilot);
                buttons::CAMERA.bind(r, pilot);
                buttons::MAP.bind(r, pilot);
            }
            buttons::CAMERA.sample(r, first, Actions::CAMERA);
            r.set_u32(PLAYER_COUNT, 2);
            r.set_u32(ROLE, u32::MAX);
            r.set_u32(SESSION, 0x502000);
            r.set_u32(STRINGS, 0x505000);
            r.set_u32(CURSOR, 0x506000);
            empty_board_scripts(r);
            let step = |ballot: Option<&mut AgreedInput>, a, b| {
                r.set_u32(PHASE, BOARD);
                r.set_u32(BUTTONS, a);
                r.set_u32(BUTTONS + 4, b);
                // Map panning may have replaced the actor's current actions.
                r.set_u32(first + ACTIONS, Actions::LEFT);
                r.set_u32(second + ACTIONS, Actions::RIGHT);
                board(r, ballot, |_| 0x503000);
                r.u32(PHASE)
            };
            // A local board still follows the first pilot's camera latch.
            assert_eq!(step(None, 0, 0), LEAVE);
            for (vote, outcome) in [(Actions::MAP, RELOAD), (Actions::CAMERA, LEAVE)] {
                let mut ballot = AgreedInput::default();
                assert_eq!(step(Some(&mut ballot), 0, 0), BOARD);
                assert_eq!(
                    step(Some(&mut ballot), Actions::MAP, Actions::CAMERA),
                    BOARD
                );
                assert_eq!(step(Some(&mut ballot), vote, vote), BOARD);
                assert_eq!(step(Some(&mut ballot), 0, 0), outcome);
                assert_eq!(step(Some(&mut ballot), 0, 0), BOARD);
            }
            // In local play either pilot can request a rematch, even when
            // the other pilot has a pending Camera press.
            buttons::MAP.sample(r, second, Actions::MAP);
            assert_eq!(step(None, 0, 0), RELOAD);
        });
    }

    #[test]
    fn both_columns_freeze_the_first_frame_in_the_stock_script_order() {
        use crate::{actors::pilots::BLOCK, defaults, flight::STATE, records::storage::WORLD};

        for solo in [true, false] {
            fixture(WORLD, 0xa0000, |r| {
                let mut page = [0; defaults::PAGE];
                defaults::World::new(&mut page).initialize();
                r.write_bytes(WORLD, &page);
                let (session, first, second) = (0x502000, 0x501000, 0x504000);
                r.set_u32(SESSION, session);
                r.set_u32(PLAYER_COUNT, if solo { 1 } else { 2 });
                r.set_player(0, 0x500000);
                r.set_u32(0x500000 + BLOCK, first);
                if solo {
                    r.set_u32(CAPTAIN, 0x503000);
                    r.set_u32(0x503000 + STATE, second - 40);
                } else {
                    r.set_player(1, 0x503000);
                    r.set_u32(0x503000 + BLOCK, second);
                    r.set_u8(second + SLOT_INDEX, 1);
                }
                // Independent record values, including nonzero unused words.
                // A captain shares the first two times but not the form clocks.
                for (side, base) in [(0, first), (1, second)] {
                    for i in 0..12 {
                        r.set_u16(base + 2 * i, (100 * (side + 1) + i) as u16);
                    }
                    for i in 0..4 {
                        r.set_u32(base + 32 + 4 * i, 300 + 100 * side + i);
                    }
                    r.set_u32(session + 100 + 4 * side, 500 + side);
                    r.set_u32(session + 124 + 4 * side, 600 + side);
                    r.set_u32(session + 132 + 4 * side, 700 + side);
                }
                // Per side, the board draws created units and kills, then
                // points and times, then released units and deaths.
                let expected = [
                    &[101, 103, 105, 107, 109, 110][..],
                    &[700, 500, 600, 605, 300, 301, 302, 303],
                    &[100, 102, 104, 106, 108, 111],
                    &[201, 203, 205, 207, 209, 210],
                    if solo {
                        &[701, 501, 601, 605, 400, 401, 0, 0]
                    } else {
                        &[701, 501, 601, 805, 400, 401, 402, 403]
                    },
                    &[200, 202, 204, 206, 208, 211],
                ]
                .concat();
                for frame in 0..2 {
                    r.set_u32(CURSOR, 0x506000);
                    board(r, None, |_| {
                        assert_eq!(frame, 0);
                        0x505000
                    });
                    assert_eq!(
                        statistics(r).collect::<Vec<_>>(),
                        expected,
                        "solo={solo} frame={frame}"
                    );
                    r.clear(first, 48);
                    r.clear(second, 48);
                    r.clear(session + 100, 40);
                }
            });
        }
    }

    #[test]
    fn a_board_reuses_the_first_frame_values_but_refreshes_input() {
        fixture(0x480000, 0xa0000, |r| {
            let (actor, pilot, session, cache) = (0x500000, 0x501000, 0x502000, 0x503000);
            r.set_player(0, actor);
            r.set_u32(actor + super::super::BLOCK, pilot);
            r.set_u32(CAPTAIN, actor);
            r.set_u32(actor + 308, 0x500500);
            r.set_u32(SESSION, session);
            r.set_u32(STRINGS, 0x505000);
            r.set_u32(CURSOR, 0x506000);
            r.set_u32(PLAYER_COUNT, 1);
            r.set_u32(0x505000 + 8, 0x505100);
            r.set_u32(session + 76, 2);
            r.set_u32(session + 68, 1);
            empty_board_scripts(r);
            r.write_bytes(0x487200, &[64, 27]);
            r.set_u16(pilot, 42);
            let won = board(r, None, |count| {
                assert_eq!(count, 200);
                cache
            });
            assert!(won);
            assert_eq!((r.u32(cache), r.u32(cache + 12)), (1, 42));
            assert_eq!(r.u32(session + 76), 3);
            assert_eq!(r.u16(0x505100 + 6), u16::from_le_bytes(*b"03"));
            r.set_u16(pilot, 73);
            r.set_u32(0x511f38, 1 << 22);
            board(r, None, |_| panic!("second allocation"));
            assert_eq!(r.u32(cache + 12), 42);
            assert_eq!(r.u32(session + 76), 3);
            assert_ne!(r.u32(pilot + 48) & crate::input::Actions::USE, 0);
        });
    }
    #[test]
    fn elapsed_time_is_rounded_before_splitting_into_minutes() {
        fixture(0x480000, 0xa0000, |r| {
            r.set_u32(RESULTS, 0x500000);
            for (ticks, want) in [
                (149, "00:00"),
                (150, "00:01"),
                (17849, "00:59"),
                (17850, "01:00"),
                (-18450, "-1:-1"),
            ] {
                r.set_u32(0x500004, 3);
                r.set_u32(0x501000 + 32, ticks as u32);
                let Label::Number(bytes) = statistic(r, 0x501000, 15) else {
                    unreachable!()
                };
                assert_eq!(&bytes[..want.len()], want.as_bytes());
            }
        });
    }
}

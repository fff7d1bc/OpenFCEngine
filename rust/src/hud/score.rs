//! Split-screen scores keep their outer edge fixed. A wider points
//! panel shifts its label but leaves the next pair of totals in place.
use super::{
    Anchors, CAPTAIN, CLOCK, DRAW_VIEW, PHASE, PLAY, PLAYER_COUNT, Records, SESSION, SESSION_MODE,
    SLOT_INDEX, SPLIT, font::Label, half, marks, meters, panel, player, radar, slot,
};
use crate::{
    mission::assault::{Account, Force, POST_PRICE},
    mission::{codes::OVERRIDE, level::ROLE, loadout},
    render::effects::Projection,
    weapons::ammo::{Bank, Slot},
};

const CAMERA_NOTICES: u32 = 0x48b7fc;

fn second_view(r: Records<'_>) -> bool {
    super::half_screen(r) && r.u32(DRAW_VIEW) == 1
}

fn peer_enabled(r: Records<'_>, actor: u32, session: u32) -> bool {
    let side = slot(r, actor);
    (side as i8) >= 0 && loadout::difficulty(r, session, side) as i32 > 0
}

fn opposing_badge(r: Records<'_>, actor: u32) -> bool {
    if r.u32(CAPTAIN) != 0 {
        return true;
    }
    let session = r.u32(SESSION);
    r.u32(session + SESSION_MODE) == 1
        && r.u8(SPLIT) == 0
        && r.u32(ROLE) as i32 >= 0
        && peer_enabled(r, actor, session)
}

fn counters(r: Records<'_>, screen: &impl Anchors, actor: u32) {
    let player = player(r, actor);
    let forced =
        || r.u8(OVERRIDE.wrapping_add_signed(i32::from(r.u8(player + SLOT_INDEX) as i8))) != 0;
    for index in 0..3 {
        let weapon = Slot { player, index };
        let x = 41 * (index as i32 + 1);
        let mut boost = false;
        if !forced() {
            let count = weapon.rounds(r, Bank::Boost);
            boost = Bank::ready(count) == Bank::Boost;
            if boost {
                Label::format(format_args!("{count}")).draw(
                    r,
                    [x, 218],
                    if r.u8(CLOCK) & 64 != 0 { 9 } else { 12 },
                );
            }
        }
        meters::icon(r, index as i32, forced() || boost, x - 17);
        let bank = if forced() { Bank::Boost } else { Bank::Primary };
        let count = weapon.rounds(r, bank);
        Label::format(format_args!("{count}")).draw(r, [x, 228], 8);
    }
    meters::icon(r, -1, forced(), 2);
    if opposing_badge(r, actor) {
        screen.side(1);
        meters::icon(r, -1, false, 304);
        screen.side(-1);
    }
}

fn notice(r: Records<'_>, actor: u32) {
    let player = player(r, actor);
    let Some(mode) = crate::camera::notice(r, player) else {
        return;
    };
    let index = u32::from(mode);
    let label = Label::Record(r.u32(r.u32(CAMERA_NOTICES) + 4 * index));
    let x = if r.u8(player + SLOT_INDEX) == 1 && super::half_screen(r) {
        158 - label.width(r) / 2
    } else {
        2
    };
    label.draw(r, [x, 60], 8)
}

fn ink(r: Records<'_>, second: bool, points: i32) -> u16 {
    if points >= POST_PRICE as i32 && r.u8(CLOCK) & 128 != 0 {
        let session = r.u32(SESSION);
        let claimed = |side| r.u32(session + Account::Outposts.offset(side));
        if (claimed(0).wrapping_add(claimed(1)) as i32) < 4 {
            return 9;
        }
    }
    if second { 3 } else { 1 }
}

fn line(r: Records<'_>, row: i32, left: bool, margin: i32, extra: i32, label: Label, ink: u16) {
    let pair = row & 1 != 0;
    let offset = margin - extra;
    let x = if left {
        6
    } else {
        2 * offset + if pair { 254 } else { 270 }
    };
    let width = if pair { 60 } else { 44 + 2 * extra };
    panel(r, 1, [x, 4 + 24 * row], [width, 20], true);
    let label_x = if left {
        6
    } else {
        offset + if pair { 130 } else { 138 }
    };
    label.draw(r, [label_x, 2 + 12 * row], ink);
}

fn totals(r: Records<'_>, second: bool) -> Label {
    let session = r.u32(SESSION);
    let side = u32::from(second);
    Label::format(format_args!(
        "{:02}/{:02}",
        r.u32(session + Force::Ground.reserved(side)) as i32,
        r.u32(session + Force::Air.reserved(side)) as i32
    ))
}

fn primary(r: Records<'_>, actor: u32, session: u32) -> i32 {
    let side = slot(r, actor) as i8;
    let points = r.u32(Account::Funds.at(session, side)) as i32;
    let split = super::half_screen(r);
    let margin = if r.u32(PLAYER_COUNT) == 2 && split {
        0
    } else {
        152
    };
    let second = slot(r, actor) != 0;
    let left = second && split;
    line(
        r,
        0,
        left,
        margin,
        if points > 999 { 6 } else { 0 },
        Label::format(format_args!("{points:03}")),
        ink(r, second, points),
    );
    line(r, 1, left, margin, 0, totals(r, second), ink(r, second, 0));
    margin
}

fn opposing_health(r: Records<'_>, actor: u32) {
    if r.u32(PLAYER_COUNT) == 1 {
        let level = r.u32(r.u32(SESSION) + 76).wrapping_add(1) as i32;
        Label::format(format_args!("L{level:02}")).draw(r, [286, 228], 8);
        let captain = r.u32(CAPTAIN);
        let current = half(r, captain + 28);
        if current <= 0 {
            return;
        }
        let maximum = half(r, captain + 30);
        let meter = r.u32(captain + 308) + 164;
        let product = r.u32(meter).wrapping_mul(r.u32(meter + 4));
        meters::opponent(r, product, current, maximum);
    } else {
        let side = i32::from(slot(r, actor) as i8) ^ 1;
        let peer = r.player_key(side as u32);
        let current = half(r, peer + 28);
        let maximum = half(r, peer + 30);
        meters::opponent(r, meters::product(r, player(r, peer)), current, maximum);
    }
}

fn opposing(r: Records<'_>, actor: u32, margin: i32) {
    let players = r.u32(PLAYER_COUNT);
    let session = r.u32(SESSION);
    if players != 1
        && (r.u8(SPLIT) != 0 || (r.u32(ROLE) as i32) < 0 || !peer_enabled(r, actor, session))
    {
        return;
    }
    let other_second = || r.u32(PLAYER_COUNT) == 1 || slot(r, actor) == 0;
    let points = r.u32(session + Account::Funds.offset(u32::from(other_second()))) as i32;
    let second = other_second();
    line(
        r,
        2,
        false,
        margin,
        if points > 999 { 6 } else { 0 },
        Label::format(format_args!("{points:03}")),
        ink(r, second, points),
    );
    line(
        r,
        3,
        false,
        margin,
        0,
        totals(r, other_second()),
        ink(r, second, 0),
    );
    opposing_health(r, actor)
}

pub fn draw(r: Records<'_>, screen: &(impl Projection + Anchors), actor: u32) {
    if r.u32(PHASE) == PLAY {
        marks::reticle(r, screen, actor);
        screen.side(-1);
        counters(r, screen, actor);
        meters::local(r, actor);
        if second_view(r) {
            screen.side(1);
        }
        radar::draw(r, actor, actor + 80, actor + 160);
        marks::map(r, actor);
        notice(r, actor);
        screen.side(0);
        if r.u32(PLAYER_COUNT) as i32 > 1 && slot(r, actor) == 0 && super::half_screen(r) {
            screen.side(2);
            panel(r, 1, [318, 0], [2, 480], false);
            screen.side(0);
        }
        let session = r.u32(SESSION);
        if r.u32(session + SESSION_MODE) == 1 {
            screen.side(if second_view(r) { -1 } else { 1 });
            let margin = primary(r, actor, session);
            opposing(r, actor, margin);
        }
    }
    screen.side(0);
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{
        records::fixture,
        render::packet::{BYTES, CURSOR, XY},
    };
    const ACTOR: u32 = 0x500000;
    const PILOT: u32 = 0x501000;
    const MODE: u32 = 0x502000;
    const FIRST: u32 = 0x504000;

    #[test]
    fn seat_badge_checks_both_the_signed_index_and_signed_option() {
        fixture(0x500000, 0x10000, |r| {
            r.set_u32(ACTOR + super::super::BLOCK, PILOT);
            r.set_u32(MODE + 8, 0);
            for (seat, second, show) in [
                (0, 1, false),
                (1, 1, true),
                (2, 0x100, true),
                (127, 1, true),
                (128, 1, false),
                (255, 1, false),
                (1, u32::MAX, false),
            ] {
                r.set_u8(PILOT + SLOT_INDEX, seat);
                r.set_u32(MODE + 152, second);
                assert_eq!(peer_enabled(r, ACTOR, MODE), show);
            }
        });
    }

    #[test]
    fn either_pilot_uses_the_full_width_without_changing_the_other_pass() {
        fixture(0x480000, 0xa0000, |r| {
            r.set_u32(ACTOR + super::super::BLOCK, PILOT);
            r.set_u32(SESSION, MODE);
            r.set_u32(PHASE, PLAY);
            r.set_u32(PLAYER_COUNT, 2);
            r.set_u8(SPLIT, 1);
            for view in 0..2 {
                r.set_u8(PILOT + SLOT_INDEX, view as u8);
                r.set_u32(DRAW_VIEW, view);
                for focus in [Some(view), Some(1 - view), None] {
                    r.set_local(focus, None);
                    r.set_u32(CURSOR, FIRST);
                    let margin = primary(r, ACTOR, MODE);
                    let expected = if focus == Some(view) {
                        (152, 574)
                    } else if view == 0 {
                        (0, 270)
                    } else {
                        (0, 6)
                    };
                    assert_eq!((margin, r.u16(FIRST + XY)), expected);
                }
            }
        });
    }

    #[test]
    fn widening_the_first_panel_preserves_the_next_pairs_outer_edge() {
        fixture(0x480000, 0xa0000, |r| {
            r.set_u32(ACTOR + super::super::BLOCK, PILOT);
            r.set_u32(SESSION, MODE);
            for (count, split, side, points, margin, x, width, pair) in [
                (1, 0, 0, i32::MIN, 152, 574, 44, 558),
                (1, 0, 0, i32::MAX, 152, 562, 56, 558),
                (2, 0, 1, 999, 152, 574, 44, 558),
                (2, 0, 1, 1000, 152, 562, 56, 558),
                (2, 1, 0, 999, 0, 270, 44, 254),
                (2, 1, 0, 1000, 0, 258, 56, 254),
                (2, 1, 1, 999, 0, 6, 44, 6),
                (2, 1, 1, 1000, 0, 6, 56, 6),
            ] {
                r.set_u32(CURSOR, FIRST);
                r.set_u32(PLAYER_COUNT, count);
                r.set_u8(SPLIT, split);
                r.set_u8(PILOT + SLOT_INDEX, side);
                r.set_u32(MODE + 100 + 4 * u32::from(side), points as u32);
                assert_eq!(primary(r, ACTOR, MODE), margin);
                assert_eq!(r.u16(FIRST + XY), x);
                assert_eq!(r.u16(FIRST + XY + 4), width);
                assert_eq!(r.u16(FIRST + BYTES + XY), pair);
            }
        });
    }
    #[test]
    fn flash_checks_the_wrapped_signed_sum_and_the_high_clock_bit() {
        fixture(0x480000, 0xa0000, |r| {
            r.set_u32(SESSION, MODE);
            r.set_u32(ACTOR + super::super::BLOCK, PILOT);
            for v in [i32::MIN, -1, 0, 1, i32::MAX] {
                r.set_u32(MODE + 8, v as u32);
                assert_eq!(peer_enabled(r, ACTOR, MODE), v > 0);
            }
            r.set_u8(PILOT + SLOT_INDEX, 255);
            assert!(!peer_enabled(r, ACTOR, MODE));
            r.set_u32(MODE + 132, 1);
            r.set_u32(MODE + 136, 2);
            for clock in 0..=255 {
                r.set_u8(CLOCK, clock);
                assert_eq!(ink(r, true, 29), 3);
                assert_eq!(ink(r, false, 30), if clock >= 128 { 9 } else { 1 });
            }
            for (a, b, flash) in [
                (1, 3, false),
                (i32::MAX as u32, 1, true),
                (u32::MAX, 4, true),
                (u32::MAX, 5, false),
            ] {
                r.set_u32(MODE + 132, a);
                r.set_u32(MODE + 136, b);
                assert_eq!(ink(r, true, i32::MAX), if flash { 9 } else { 3 });
            }
            r.set_u32(MODE + 108, i32::MIN as u32);
            r.set_u32(MODE + 112, i32::MAX as u32);
            let Label::Number(bytes) = totals(r, false) else {
                unreachable!()
            };
            assert_eq!(&bytes[..23], b"-2147483648/2147483647\0");
        });
    }
}

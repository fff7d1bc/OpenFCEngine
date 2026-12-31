use super::*;
use crate::{
    catalogue::{chunks::HEADER, descriptors},
    schedule::{self, TIMERS},
    scripts::{self, Recipient},
};

const BASE: u32 = 0x4a6000;
const ITEM: u32 = BASE + 128;
const TIMER_BANK: u32 = BASE + 256;
pub(crate) const GATE: u32 = TIMER_BANK + 17 * 4;

fn program(red: u8, blue: u8) -> (Vec<u8>, Vec<u8>) {
    let mut code = vec![LITERAL | 17, TIMER, LITERAL, EQUAL, END];
    let offset = code.len() as u32;
    let set = |side, amount| [LITERAL | amount, word(Account::Funds.offset(side)), ASSIGN];
    code.extend(set(0, red));
    code.extend([word(VISIT_PLAYERS), READ, LITERAL | 2, EQUAL, IF]);
    let second = set(1, blue);
    code.push(second.len() as u8 + 1);
    code.extend(second);
    code.push(END);
    // Another one-use action with a different period runs first.
    let other = code.len() as u32;
    code.extend([LITERAL | 9, END]);
    let rows = [[1u32, 1, 0, other, other], [1, 3, 0, 0, offset]]
        .into_iter()
        .flatten()
        .flat_map(u32::to_le_bytes)
        .collect();
    (rows, code)
}

#[test]
fn ambiguous_late_or_invalid_openers_leave_grants_immediate() {
    crate::records::fixture(0x480000, 0xb0000, |r| {
        install(r, 17, 26);
        let opening = find(r).unwrap();
        let row = opening.row;
        assert_eq!(opening.index, 1);
        for (field, invalid) in [
            (USES, 2),
            (PERIOD, STARTUP_PERIOD + 1),
            (CONDITION, u32::MAX),
            (ACTION, u32::MAX),
        ] {
            let old = r.u32(row + field);
            r.set_u32(row + field, invalid);
            assert!(find(r).is_none());
            r.set_u32(row + field, old);
        }
        r.set_u32(row + PERIOD, STARTUP_PERIOD);
        assert!(find(r).is_some());
        // The script must actually branch around the second deposit.
        r.set_u8(opening.action + 8, 3);
        assert!(find(r).is_none());
        r.set_u8(opening.action + 8, 4);
        assert!(find(r).is_some());
        for field in [USES, PERIOD, CONDITION, ACTION] {
            r.set_u32(r.u32(TABLE) + field, r.u32(row + field));
        }
        assert!(find(r).is_none());
    });
}

#[test]
fn require_a_ready_timer_only_for_a_guarded_deposit() {
    crate::records::fixture(0x480000, 0xb0000, |r| {
        install(r, 17, 26);
        let condition = r.u32(find(r).unwrap().row + CONDITION);
        for index in [1, LITERAL + TIMER_COUNT as u8] {
            r.set_u8(condition, index);
            assert!(find(r).is_none());
        }
        r.set_u8(condition, LITERAL + 17);
        for bank in [0, u32::MAX] {
            r.set_u32(TIMERS, bank);
            assert!(find(r).is_none());
        }
        r.set_u8(condition, END);
        assert!(find(r).is_some());
    });
}

/// Exercise the real relocation and random delay, with arbitrary deposits.
pub(crate) fn install(r: Records<'_>, red: u8, blue: u8) {
    let (rows, code) = program(red, blue);
    let mut at = BASE;
    for (tag, body) in [(b"tFUN", rows), (b"tEXT", code)] {
        let size = HEADER + body.len() as u32;
        r.set_u32(at, u32::from_be_bytes(*tag));
        r.set_u32(at + 4, size);
        r.set_u32(at + 8, 5);
        r.write_bytes(at + HEADER, &body);
        at += size;
    }
    r.set_u32(TIMERS, TIMER_BANK);
    r.set_u32(ITEM, BASE);
    r.set_u32(ITEM + descriptors::ID, 5);
    r.set_u32(ITEM + 32, at - BASE);
    let mut draws = [0, 14].into_iter();
    schedule::start::load(r, ITEM, || draws.next().unwrap());
    assert_eq!(draws.next(), None);
}

struct Host;

impl scripts::Services for Host {
    fn draw(&self) -> u32 {
        panic!()
    }
    fn speech(&self, _: u32, _: Option<u32>, _: bool) -> u32 {
        panic!()
    }
    fn query(&self, _: u32, _: u32, _: u32) -> u32 {
        panic!()
    }
    fn send(&self, _: Recipient, _: u32, _: u32) {
        panic!()
    }
}

pub(crate) fn step(r: Records<'_>, elapsed: u32) {
    schedule::run_rules(r, elapsed, |program| {
        scripts::run(r, &Host, program, 0, u32::MAX, 0)
    });
}

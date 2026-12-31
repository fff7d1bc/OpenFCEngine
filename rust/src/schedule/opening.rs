//! Identify the one-use opening deposit in the live schedule.
//! Other actions can set the same accounts (losses and refunds), so require
//! the complete player-count guard and the exact end of both branches.
use super::{ACTION, CONDITION, COUNT, PERIOD, ROW_BYTES, TABLE, TIMER_COUNT, USES};
use crate::{menu::VISIT_PLAYERS, mission::assault::Account, records::Records};

#[cfg(test)]
pub(crate) mod fixture;

// A later one-shot assignment may be a scripted reset. The startup
// action has a period of at most one second (300 mission clock units).
const STARTUP_PERIOD: u32 = 300;

const END: u8 = 0;
const READ: u8 = 0x10;
const TIMER: u8 = 0x12;
const IF: u8 = 0x14;
const ASSIGN: u8 = 0x1d;
const EQUAL: u8 = 0x21;
const LITERAL: u8 = 0x80;

const fn word(offset: u32) -> u8 {
    LITERAL | (offset / 4) as u8
}

fn deposit(code: &[u8], side: u32) -> Option<&[u8]> {
    let (&amount, rest) = code.split_first()?;
    if amount < LITERAL {
        return None;
    }
    rest.strip_prefix(&[word(Account::Funds.offset(side)), ASSIGN])
}

fn opening_action(code: &[u8]) -> bool {
    let Some(test) = deposit(code, 0) else {
        return false;
    };
    let guard = [word(VISIT_PLAYERS), READ, LITERAL | 2, EQUAL, IF];
    let Some([skip, second @ ..]) = test.strip_prefix(&guard) else {
        return false;
    };
    let Some(rest) = deposit(second, 1) else {
        return false;
    };
    // Branch offsets count from the displacement byte itself.
    rest.first() == Some(&END) && usize::from(*skip) == 1 + second.len() - rest.len()
}

// The opening guard is already true at load. Only the scheduler delays
// its first check. A positive timer may be a much later scripted reset,
// and a negative timer is disabled.
fn ready_at_load(r: Records<'_>, condition: &[u8]) -> bool {
    match *condition {
        [END, ..] => true,
        [index, TIMER, LITERAL, EQUAL, END, ..] if index >= LITERAL => {
            let slot = u32::from(index - LITERAL);
            let bank = r.u32(super::TIMERS);
            bank != 0
                && slot < TIMER_COUNT
                && bank
                    .checked_add(4 * slot)
                    .is_some_and(|timer| r.readable(timer, 4) && r.u32(timer) == 0)
        }
        _ => false,
    }
}

fn unique<T>(mut matches: impl Iterator<Item = T>) -> Option<T> {
    let first = matches.next()?;
    matches.next().is_none().then_some(first)
}

#[derive(Clone, Copy)]
pub(crate) struct Opening {
    #[cfg(any(test, not(feature = "module-tests")))]
    pub(crate) index: u32,
    pub(crate) row: u32,
    pub(crate) action: u32,
}

pub(crate) fn find(r: Records<'_>) -> Option<Opening> {
    let table = r.u32(TABLE);
    let count = r.u32(COUNT);
    if count > r.remaining(table) / ROW_BYTES {
        return None;
    }
    unique((0..count).filter_map(|index| {
        let row = table + index * ROW_BYTES;
        if r.u32(row + USES) != 1 || r.u32(row + PERIOD) > STARTUP_PERIOD {
            return None;
        }
        let condition = r.u32(row + CONDITION);
        let action = r.u32(row + ACTION);
        let mut test = [0; 5];
        let mut code = [0; 13];
        let test_len = test.len().min(r.remaining(condition) as usize);
        r.read_bytes(condition, &mut test[..test_len]);
        if !ready_at_load(r, &test[..test_len]) || !r.readable(action, code.len()) {
            return None;
        }
        r.read_bytes(action, &mut code);
        opening_action(&code).then_some(Opening {
            #[cfg(any(test, not(feature = "module-tests")))]
            index,
            row,
            action,
        })
    }))
}

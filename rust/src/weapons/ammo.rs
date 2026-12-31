//! Each player carries three weapon IDs. Two supply banks share the same
//! definition and descriptor pair, including across split-screen players.
use super::{
    Actor, EXCLUDE, OVERRIDE, PENDING, PLAYER_DATA, PLAYER_INDEX, Records, TARGET, TARGET_ID,
    WEAPON_LATCH,
};

pub(super) const TABLE: u32 = 0x4c9678;
pub(super) const ROW_BYTES: u32 = 84;
pub(super) const LIMIT: u32 = 6;
pub(crate) const COUNT: u32 = TABLE + ROW_BYTES * LIMIT;
use crate::{actors::SESSION, mission::loadout};
const START: u32 = 2;
const CAPACITY: u32 = 4;
const BURST: u32 = 6;
pub(super) const RELOAD: u32 = 8;
pub(super) const INTERVAL: u32 = 10;
pub const FLAGS: u32 = 1;
pub const DESCRIPTOR: u32 = 68;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Bank {
    Primary,
    Boost,
}

impl Bank {
    pub fn ready(rounds: i16) -> Self {
        if rounds > 0 {
            Self::Boost
        } else {
            Self::Primary
        }
    }
    pub fn variant(self, weapon: u32) -> u32 {
        weapon
            + match self {
                Self::Primary => 4,
                Self::Boost => 36,
            }
    }
}

#[derive(Clone, Copy)]
pub struct Slot {
    pub player: u32,
    pub index: u32,
}

/// One pull of the trigger. Keep the ammunition selected before the
/// low-ammo warning, even if a callback changes the player's loadout.
pub(super) struct PendingShot {
    slot: Slot,
    bank: Bank,
    rounds: i16,
}

impl Slot {
    pub fn of(r: Records<'_>, actor: Actor, index: u32) -> Self {
        Self {
            player: r.u32(actor.key() + PLAYER_DATA),
            index,
        }
    }
    fn id(self, r: Records<'_>) -> u8 {
        r.u8(self.player + 144 + self.index)
    }
    pub fn weapon(self, r: Records<'_>) -> Option<u32> {
        definition(r, self.id(r))
    }
    /// An assisted refill validates every slot before modifying any of them.
    pub fn can_fill(self, r: Records<'_>, bank: Bank) -> bool {
        let Some(weapon) = self.weapon(r) else {
            return false;
        };
        if bank == Bank::Primary {
            return true;
        }
        let variant = bank.variant(weapon);
        let base = r.u16(variant + CAPACITY) as i16;
        base > 0 && capacity(r, self.player, variant) <= i32::from(i16::MAX)
    }

    pub fn amount(self, bank: Bank) -> u32 {
        // A pickup mask can name a fourth slot. Primary slot 3 aliases
        // boost slot 0, and boost slot 3 aliases two weapon IDs.
        self.player
            + match bank {
                Bank::Primary => 132,
                Bank::Boost => 138,
            }
            + self.index * 2
    }
    pub fn rounds(self, r: Records<'_>, bank: Bank) -> i16 {
        r.u16(self.amount(bank)) as i16
    }
    pub(super) fn prepare_shot(self, r: Records<'_>) -> Option<PendingShot> {
        let boost = self.rounds(r, Bank::Boost);
        let bank = Bank::ready(boost);
        let rounds = match bank {
            Bank::Boost => boost,
            Bank::Primary => self.rounds(r, bank),
        };
        (rounds > 0).then_some(PendingShot {
            slot: self,
            bank,
            rounds,
        })
    }
    pub fn parity(self, r: Records<'_>) -> u8 {
        let boost = self.rounds(r, Bank::Boost);
        let rounds = if boost > 0 {
            boost as u8
        } else {
            r.u8(self.amount(Bank::Primary))
        };
        rounds & 1
    }
    pub fn cooldown(self) -> u32 {
        self.player + 120 + 4 * self.index
    }
    fn burst(self) -> u32 {
        self.player + 147 + self.index
    }

    /// Delivery can change all three values. Read the burst, delay and
    /// existing cooldown only after the shot has been accepted.
    fn advance_cadence(self, r: Records<'_>, variant: u32) {
        let next = r.u8(self.burst()).wrapping_sub(1);
        r.set_u8(self.burst(), next);
        let delay = if next == 0 {
            r.set_u8(self.burst(), r.u8(variant + BURST));
            RELOAD
        } else {
            INTERVAL
        };
        let elapsed = i32::from(r.u16(variant + delay) as i16);
        r.set_u32(
            self.cooldown(),
            r.u32(self.cooldown()).wrapping_add_signed(elapsed),
        );
    }
}

pub fn definition(r: Records<'_>, id: u8) -> Option<u32> {
    let count = (r.u32(COUNT) as i32).clamp(0, LIMIT as i32) as u32;
    (0..count)
        .map(|i| TABLE + ROW_BYTES * i)
        .find(|&row| r.u8(row) == id)
}

fn supply(base: i16, option: u32) -> i32 {
    let base = i32::from(base);
    match option {
        loadout::NORMAL => base + (base >> 2),
        loadout::EASY => base + (base >> 1),
        loadout::PROTECTED => 9999,
        _ => base,
    }
}

fn capacity(r: Records<'_>, player: u32, variant: u32) -> i32 {
    let base = r.u16(variant + CAPACITY) as i16;
    let side = r.u8(player + PLAYER_INDEX);
    supply(base, loadout::difficulty(r, r.u32(SESSION), side))
}

fn swap(r: Records<'_>, weapon: u32) {
    let first = r.u32(weapon + DESCRIPTOR);
    let last = r.u32(weapon + 80);
    r.set_u32(weapon + 80, first);
    r.set_u32(weapon + DESCRIPTOR, last);
}

pub fn boost(r: Records<'_>, slot: Slot) {
    let Some(weapon) = slot.weapon(r) else { return };
    let variant = Bank::Boost.variant(weapon);
    if slot.rounds(r, Bank::Boost) <= 0 {
        r.set_u8(slot.burst(), r.u8(variant + BURST));
        swap(r, weapon);
    }
    r.set_u16(
        slot.amount(Bank::Boost),
        capacity(r, slot.player, variant) as u16,
    );
}

/// A negative grant fills the bank. Return whether it was full on entry.
/// The sum narrows to a halfword before comparison with the full limit.
pub fn refill(r: Records<'_>, slot: Slot, amount: i32) -> bool {
    let Some(weapon) = slot.weapon(r) else {
        return false;
    };
    let limit = capacity(r, slot.player, Bank::Primary.variant(weapon));
    let before = slot.rounds(r, Bank::Primary);
    if i32::from(before) >= limit {
        return true;
    }
    let sum = i32::from(before.wrapping_add(amount as i16));
    let after = if amount < 0 || sum > limit {
        limit
    } else {
        sum
    };
    r.set_u16(slot.amount(Bank::Primary), after as u16);
    false
}

pub struct Missing {
    pub side: u8,
    pub id: u8,
}

pub fn load(r: Records<'_>, actor: Actor, mut reserve: impl FnMut(u32)) -> Result<(), Missing> {
    let player = r.u32(actor.key() + PLAYER_DATA);
    let side = r.u8(player + PLAYER_INDEX);
    // All slots use the difficulty sampled before any reserve callback.
    let option = loadout::difficulty(r, r.u32(SESSION), side);
    for index in 0..3 {
        let slot = Slot { player, index };
        let id = slot.id(r);
        let weapon = definition(r, id).ok_or(Missing { side, id })?;
        let primary = Bank::Primary.variant(weapon);
        let base = r.u16(primary + START) as i16;
        let boost = r.u16(Bank::Boost.variant(weapon) + START) as i16;
        r.set_u16(slot.amount(Bank::Primary), supply(base, option) as u16);
        r.set_u16(slot.amount(Bank::Boost), supply(boost, option) as u16);
        r.set_u8(slot.burst(), r.u8(primary + BURST));
        r.set_u32(slot.cooldown(), 0);
        if r.u8(primary + FLAGS) & 4 != 0 {
            r.set_u8(player + WEAPON_LATCH, 0);
        }
        if r.u8(primary) == 13 {
            reserve(index);
        }
    }
    r.set_u32(player + PENDING, 0);
    r.set_u32(player + TARGET, 0);
    r.set_u32(player + EXCLUDE, 0);
    r.set_u32(player + TARGET_ID, u32::MAX);
    Ok(())
}

impl PendingShot {
    pub(super) fn rounds_left(&self) -> i16 {
        self.rounds
    }

    /// Read the weapon after the warning. Only an accepted shot changes
    /// ammunition and cadence, and it can do so once.
    pub(super) fn deliver(self, r: Records<'_>, fire: impl FnOnce(u32) -> bool) {
        let Some(weapon) = self.slot.weapon(r) else {
            return;
        };
        let variant = self.bank.variant(weapon);
        if !fire(variant) {
            return;
        }

        let Self { slot, bank, rounds } = self;
        let side = r.u8(slot.player + PLAYER_INDEX) as i8;
        let override_key = OVERRIDE.wrapping_add_signed(i32::from(side));
        let left = if r.u8(override_key) != 0 {
            // The original override flips just the bit that selects the muzzle.
            rounds ^ 1
        } else {
            rounds - 1
        };
        r.set_u16(slot.amount(bank), left as u16);
        slot.advance_cadence(r, variant);

        // The last boosted round uses the boost delay before the swap.
        if bank == Bank::Boost && left <= 0 {
            r.set_u16(slot.amount(bank), 0);
            r.set_u8(slot.burst(), r.u8(Bank::Primary.variant(weapon) + BURST));
            swap(r, weapon);
        }
    }
}

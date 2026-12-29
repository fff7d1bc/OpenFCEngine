//! Host and guest keep their connection identities when they swap pilots.
//! Each offer belongs to one sender. A vote names both offers the player
//! saw, so an edit crossing a vote in transit cannot accept an unseen kit.
use super::{
    Failure, Item, Kind, Result,
    setup::{Kit, Settings},
};
use crate::{mission::loadout::MENU_ROWS, profile::progress::ASSAULT};

pub mod quality;
#[cfg(test)]
mod tests;

pub const VISIT: u32 = u32::MAX;
const MAPS: u8 = ASSAULT.len() as u8;
// In two-player PA a saved difficulty is a per-player handicap, not
// an AI setting. A stock LAN match uses the same Normal rules for both.
pub const NORMAL: u8 = crate::mission::loadout::NORMAL as u8;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Choice {
    Map,
    Seat,
    Gun,
    Heavy,
    Special,
}

#[derive(Clone, Copy)]
pub enum Edit {
    Cycle(bool),
    Select(u8),
}

impl Choice {
    pub fn group(self) -> Option<usize> {
        match self {
            Self::Gun => Some(0),
            Self::Heavy => Some(1),
            Self::Special => Some(2),
            _ => None,
        }
    }

    /// Picker and directional shortcuts both offer every LAN weapon in menu order.
    pub fn options(self) -> impl DoubleEndedIterator<Item = u8> {
        let count = match self.group() {
            Some(i) => MENU_ROWS[i].len() as u8,
            None if self == Self::Seat => 2,
            None => MAPS,
        };
        0..count
    }

    fn select(self, current: u8, edit: Edit) -> Result<u8> {
        let mut options = self.options();
        match edit {
            Edit::Select(row) => options.find(|&i| i == row),
            Edit::Cycle(false) => options
                .find(|&i| i > current)
                .or_else(|| self.options().next()),
            Edit::Cycle(true) => options
                .rfind(|&i| i < current)
                .or_else(|| self.options().next_back()),
        }
        .ok_or(Failure::Invalid)
    }
}

/// All pairs are in pilot order, including when the guest is pilot zero.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct View {
    pub settings: Settings,
    /// An edit changes the offer even if both pilots cycle back to the
    /// same choices between two screen updates. Ready alone does not.
    pub revisions: [u32; 2],
    pub pilot: u32,
    pub joined: bool,
    pub ready: [bool; 2],
    pub stock: [bool; 2],
}

#[derive(Clone, Copy, Default, PartialEq, Eq)]
struct Offer {
    kit: Kit,
    available: u8,
    revision: u32,
}

impl Offer {
    fn new(kit: Kit, available: u32, revision: u32) -> Result<Self> {
        if kit.difficulty != NORMAL || !kit.valid() || available >= 1 << MAPS || revision == 0 {
            return Err(Failure::Invalid);
        }
        Ok(Self {
            kit,
            available: available as u8,
            revision,
        })
    }
}

pub struct Room {
    // Transport order is always host, guest. Revision zero means absent.
    local: usize,
    offers: [Offer; 2],
    votes: [bool; 2],
    locks: [bool; 2],
    map: u8,
    swapped: bool,
}

impl View {
    pub fn current(self, choice: Choice) -> Result<u8> {
        match choice {
            Choice::Map => Ok(self.settings.map),
            Choice::Seat => Ok(self.pilot as u8),
            _ => Ok(self.settings.kits[self.pilot as usize].rows()?
                [choice.group().ok_or(Failure::Invalid)?]),
        }
    }
}

impl Room {
    pub fn reset_votes(&mut self) {
        self.votes = [false; 2];
        self.locks = [false; 2];
    }

    /// Only the guest's seat is transient. A replacement gets a fresh
    /// offer and both players have to accept this particular pairing.
    pub fn release_guest(&mut self) -> Result<()> {
        if self.local != 0 {
            return Err(Failure::Unexpected);
        }
        self.offers[1] = Offer::default();
        self.reset_votes();
        Ok(())
    }

    pub fn new(host: bool, own: Kit, available: u8) -> Result<Self> {
        let local = usize::from(!host);
        let mut offers = [Offer::default(); 2];
        offers[local] = Offer::new(own, available.into(), 1)?;
        Ok(Self {
            local,
            offers,
            votes: [false; 2],
            locks: [false; 2],
            map: 1,
            swapped: false,
        })
    }

    pub fn snapshot(&self) -> View {
        let mut offers = self.offers;
        let mut ready = self.votes;
        if self.swapped {
            offers.swap(0, 1);
            ready.swap(0, 1);
        }
        View {
            settings: Settings {
                map: self.map,
                kits: offers.map(|o| o.kit),
            },
            revisions: offers.map(|o| o.revision),
            pilot: self.local as u32 ^ u32::from(self.swapped),
            joined: self.offers[self.local ^ 1].revision != 0,
            ready,
            stock: offers.map(|o| o.available & (1 << self.map) != 0),
        }
    }

    /// Picking the current value leaves both votes intact. A jump across
    /// several menu rows is one offer and never exposes intermediate kits.
    pub fn apply(&mut self, choice: Choice, edit: Edit) -> Result<bool> {
        if self.votes[self.local]
            || (self.local != 0 && matches!(choice, Choice::Map | Choice::Seat))
        {
            return Err(Failure::Invalid);
        }
        let current = self.snapshot().current(choice)?;
        let selected = choice.select(current, edit)?;
        if selected == current {
            return Ok(false);
        }
        let own = &mut self.offers[self.local];
        let revision = own.revision.checked_add(1).ok_or(Failure::Unexpected)?;
        match choice {
            Choice::Map => self.map = selected,
            Choice::Seat => self.swapped = selected != 0,
            _ => {
                let mut rows = own.kit.rows()?;
                rows[choice.group().ok_or(Failure::Invalid)?] = selected;
                own.kit = Kit::from_rows(rows, NORMAL)?;
            }
        }
        own.revision = revision;
        self.reset_votes();
        Ok(true)
    }

    /// Send once on entry and after each edit. Only the host includes
    /// the map and seat assignment. The low three bytes are weapon IDs.
    pub fn update(&self) -> Result<Item> {
        if self.votes[self.local] {
            return Err(Failure::Invalid);
        }
        let own = self.offers[self.local];
        let [gun, heavy, special] = own.kit.weapons;
        let words = [
            u32::from_le_bytes([gun, heavy, special, own.kit.difficulty]),
            u32::from(own.available),
            u32::from(self.map),
            u32::from(self.swapped),
        ];
        let count = if self.local == 0 { 4 } else { 2 };
        Item::new(Kind::Offer, VISIT, own.revision, &words[..count])
    }

    pub fn ready(&mut self) -> Result<Item> {
        if self.votes[self.local] || self.snapshot().stock != [true; 2] {
            return Err(Failure::Invalid);
        }
        let own = self.offers[self.local].revision;
        let seen = self.offers[self.local ^ 1].revision;
        let vote = Item::new(Kind::Vote, VISIT, own, &[seen])?;
        self.votes[self.local] = true;
        Ok(vote)
    }

    /// Withdraw creates a new revision even when the kit is unchanged.
    /// A delayed Ready or Launch for the old pair cannot start a match.
    pub fn withdraw(&mut self) -> Result<Item> {
        if !self.votes[self.local] || self.locks[self.local] {
            return Err(Failure::Invalid);
        }
        let revision = &mut self.offers[self.local].revision;
        *revision = revision.checked_add(1).ok_or(Failure::Unexpected)?;
        let item = Item::new(Kind::Withdraw, VISIT, *revision, &[])?;
        self.reset_votes();
        Ok(item)
    }

    /// Each peer commits only after seeing both votes. The other player
    /// may have withdrawn while our vote was on the wire. Wait for their
    /// confirmation before either side starts reading the archive.
    pub fn confirm(&mut self) -> Result<Option<Item>> {
        if self.votes != [true; 2] || self.locks[self.local] {
            return Ok(None);
        }
        let own = self.offers[self.local].revision;
        let seen = self.offers[self.local ^ 1].revision;
        let item = Item::new(Kind::Launch, VISIT, own, &[seen])?;
        self.locks[self.local] = true;
        Ok(Some(item))
    }

    pub fn committed(&self) -> bool {
        self.locks == [true; 2]
    }

    pub fn receive(&mut self, item: Item) -> Result<()> {
        let peer = self.local ^ 1;
        let old = self.offers[peer];
        match item.kind {
            Kind::Cancel => {
                // Our peer can still be waiting for the last match ACK.
                // The queue already checked its token and sequence, so
                // cancellation applies even across the return to lobby.
                item.read::<0>(Kind::Cancel, item.visit, item.index)?;
                return Err(Failure::Disconnected);
            }
            Kind::Offer => {
                let [packed, mask, map, seat] = if peer == 0 {
                    item.read(Kind::Offer, VISIT, item.index)?
                } else {
                    let [packed, mask] = item.read(Kind::Offer, VISIT, item.index)?;
                    [packed, mask, self.map.into(), self.swapped.into()]
                };
                let [gun, heavy, special, difficulty] = packed.to_le_bytes();
                let kit = Kit {
                    weapons: [gun, heavy, special],
                    difficulty,
                };
                let next = Offer::new(kit, mask, item.index)?;
                if map >= u32::from(MAPS) || seat > 1 {
                    return Err(Failure::Invalid);
                }
                // The first offer may include several edits made before
                // joining. The ordered queue delivers each later edit once.
                if self.votes[peer]
                    || (old.revision != 0 && old.revision.checked_add(1) != Some(item.index))
                {
                    return Err(Failure::Unexpected);
                }
                if old.revision != 0
                    && next.kit == old.kit
                    && next.available == old.available
                    && map == u32::from(self.map)
                    && seat == u32::from(self.swapped)
                {
                    return Err(Failure::Invalid);
                }
                self.offers[peer] = next;
                self.map = map as u8;
                self.swapped = seat != 0;
                self.reset_votes();
            }
            Kind::Withdraw => {
                item.read::<0>(Kind::Withdraw, VISIT, item.index)?;
                // A local edit may already have cleared the peer's vote.
                if old.revision == 0
                    || old.revision.checked_add(1) != Some(item.index)
                    || self.locks[peer]
                {
                    return Err(Failure::Unexpected);
                }
                self.offers[peer].revision = item.index;
                self.reset_votes();
            }
            Kind::Vote | Kind::Launch => {
                let [seen] = item.read(item.kind, VISIT, item.index)?;
                let own = self.offers[self.local].revision;
                if seen == 0 || item.index == 0 || seen > own || item.index > old.revision {
                    return Err(Failure::Invalid);
                }
                if seen < own || item.index < old.revision {
                    return Ok(());
                }
                if self.snapshot().stock != [true; 2] {
                    return Err(Failure::Invalid);
                }
                if item.kind == Kind::Vote {
                    self.votes[peer] = true;
                } else if self.votes == [true; 2] {
                    self.locks[peer] = true;
                } else {
                    return Err(Failure::Unexpected);
                }
            }
            _ => return Err(Failure::Unexpected),
        }
        Ok(())
    }
}

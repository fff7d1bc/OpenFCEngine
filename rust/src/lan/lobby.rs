//! Host and guest keep their connection identities when they swap pilots.
//! Each offer belongs to one sender. A vote names both offers the player
//! saw, so an edit crossing a vote in transit cannot accept an unseen kit.
use super::{
    Failure, Item, Kind, Result,
    setup::{Kit, Settings, valid_digest},
};
use crate::{
    maps::chooser::Digest,
    mission::loadout::MENU_ROWS,
    profile::progress::{ASSAULT, CUSTOM},
};

pub mod quality;
#[cfg(test)]
mod tests;

pub const VISIT: u32 = u32::MAX;
const MAPS: u8 = ASSAULT.len() as u8;
// In two-player PA a saved difficulty is a per-player handicap, not
// an AI setting. A LAN match uses the same Normal difficulty for both.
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
    /// Usable on each pilot's machine. Custom ignores the stock Mp bits.
    pub stock: [bool; 2],
}

#[derive(Clone, Copy, PartialEq, Eq)]
struct Assignment {
    map: u8,
    swapped: bool,
}

#[derive(Clone, Copy, Default, PartialEq, Eq)]
struct Offer {
    kit: Kit,
    available: u8,
    // The host selects a digest. A guest echoes it only for a usable local file.
    custom: Option<Digest>,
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
            custom: None,
            revision,
        })
    }

    fn revise(&mut self) -> Result<()> {
        self.revision = self.revision.checked_add(1).ok_or(Failure::Unexpected)?;
        Ok(())
    }

    /// Both senders include their kit and stock mask. Only the host assigns a
    /// map and teams. Either may append a full SHA-256, never a path.
    fn packet(self, assignment: Option<Assignment>) -> Result<Item> {
        let [gun, heavy, special] = self.kit.weapons;
        let mut words = [0; 4 + 16];
        words[0] = u32::from_le_bytes([gun, heavy, special, self.kit.difficulty]);
        words[1] = self.available.into();
        let mut n = 2;
        if let Some(a) = assignment {
            words[2] = a.map.into();
            words[3] = a.swapped.into();
            n = 4;
        }
        if let Some(key) = self.custom {
            let (digest, _) = key.0.as_chunks::<4>();
            for bytes in digest {
                words[n] = u32::from_le_bytes(*bytes);
                n += 1;
            }
        }
        Item::new(Kind::Offer, VISIT, self.revision, &words[..n])
    }

    fn read(item: Item, host: bool) -> Result<(Self, Option<Assignment>)> {
        let words = item.body(Kind::Offer, VISIT, item.index)?;
        let [packed, mask, tail @ ..] = words else {
            return Err(Failure::Invalid);
        };
        let [gun, heavy, special, difficulty] = packed.to_le_bytes();
        let kit = Kit {
            weapons: [gun, heavy, special],
            difficulty,
        };
        let mut offer = Self::new(kit, *mask, item.index)?;
        let (assignment, digest) = if host {
            let [map, seat, rest @ ..] = tail else {
                return Err(Failure::Invalid);
            };
            if *map >= u32::from(MAPS) || *seat > 1 {
                return Err(Failure::Invalid);
            }
            (
                Some(Assignment {
                    map: *map as u8,
                    swapped: *seat != 0,
                }),
                rest,
            )
        } else {
            (None, tail)
        };
        if !digest.is_empty() {
            if digest.len() != 16 || assignment.is_some_and(|a| usize::from(a.map) != CUSTOM) {
                return Err(Failure::Invalid);
            }
            let mut key = Digest([0; 65]);
            let (bytes, _) = key.0.as_chunks_mut::<4>();
            for (target, word) in bytes.iter_mut().zip(digest) {
                *target = word.to_le_bytes();
            }
            if !valid_digest(key) {
                return Err(Failure::Invalid);
            }
            offer.custom = Some(key);
        }
        Ok((offer, assignment))
    }
}

pub struct Room {
    // Transport order is always host, guest. Revision zero means absent.
    local: usize,
    offers: [Offer; 2],
    votes: [bool; 2],
    locks: [bool; 2],
    assignment: Assignment,
}

impl View {
    /// A remote edit can also advance our own revision when we acknowledge
    /// a new custom map. Follow the other machine through any seat swap.
    pub fn peer_cleared_vote(&self, before: &Self) -> bool {
        let local = self.pilot as usize;
        let previous = before.pilot as usize;
        self.joined
            && before.joined
            && before.ready[previous]
            && !self.ready[local]
            && self.revisions[local ^ 1] != before.revisions[previous ^ 1]
    }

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
            assignment: Assignment {
                map: Settings::default().map,
                swapped: false,
            },
        })
    }

    pub fn snapshot(&self) -> View {
        let mut offers = self.offers;
        let mut ready = self.votes;
        let Assignment { map, swapped } = self.assignment;
        let custom = offers[0].custom;
        if swapped {
            offers.swap(0, 1);
            ready.swap(0, 1);
        }
        View {
            settings: Settings {
                map,
                custom,
                kits: offers.map(|o| o.kit),
            },
            revisions: offers.map(|o| o.revision),
            pilot: self.local as u32 ^ u32::from(swapped),
            joined: self.offers[self.local ^ 1].revision != 0,
            ready,
            stock: offers.map(|o| match custom {
                Some(key) => o.custom == Some(key),
                None => o.available & (1 << map) != 0,
            }),
        }
    }

    /// Custom missions share La Cantina's slot. Changing the digest still
    /// counts as a map change even when both choices use that slot.
    pub fn custom(&mut self, digest: Digest) -> Result<bool> {
        if self.local != 0 || self.votes[0] || !valid_digest(digest) {
            return Err(Failure::Invalid);
        }
        if self.offers[0].custom == Some(digest) {
            return Ok(false);
        }
        self.offers[0].revise()?;
        self.offers[0].custom = Some(digest);
        self.assignment.map = CUSTOM as u8;
        self.reset_votes();
        Ok(true)
    }

    /// Reconcile an incoming selection before the guest can vote. A reply
    /// belongs to the guest's revision, so crossing map edits cannot turn a
    /// match for one digest into permission to launch another.
    pub fn check_custom(&mut self, lookup: impl FnOnce(Digest) -> bool) -> Result<Option<Item>> {
        if self.local != 1 {
            return Err(Failure::Invalid);
        }
        // A stock selection already has both masks. Avoid an unnecessary
        // guest edit which would invalidate a host Ready sent with that map.
        let Some(key) = self.offers[0].custom else {
            return Ok(None);
        };
        let available = lookup(key).then_some(key);
        if self.offers[1].custom == available {
            return Ok(None);
        }
        self.offers[1].revise()?;
        self.offers[1].custom = available;
        self.reset_votes();
        self.update().map(Some)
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
        if selected == current && !(choice == Choice::Map && self.offers[0].custom.is_some()) {
            return Ok(false);
        }
        let own = &mut self.offers[self.local];
        own.revise()?;
        match choice {
            Choice::Map => {
                self.assignment.map = selected;
                own.custom = None;
            }
            Choice::Seat => self.assignment.swapped = selected != 0,
            _ => {
                let mut rows = own.kit.rows()?;
                rows[choice.group().ok_or(Failure::Invalid)?] = selected;
                own.kit = Kit::from_rows(rows, NORMAL)?;
            }
        }
        self.reset_votes();
        Ok(true)
    }

    /// Send once on entry and after each edit. Only the host includes
    /// the map and seat assignment. The low three bytes are weapon IDs.
    pub fn update(&self) -> Result<Item> {
        if self.votes[self.local] {
            return Err(Failure::Invalid);
        }
        self.offers[self.local].packet((self.local == 0).then_some(self.assignment))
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
        let own = &mut self.offers[self.local];
        own.revise()?;
        let item = Item::new(Kind::Withdraw, VISIT, own.revision, &[])?;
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
                let (next, assignment) = Offer::read(item, peer == 0)?;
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
                    && next.custom == old.custom
                    && assignment.is_none_or(|a| a == self.assignment)
                {
                    return Err(Failure::Invalid);
                }
                self.offers[peer] = next;
                if let Some(assignment) = assignment {
                    self.assignment = assignment;
                }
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

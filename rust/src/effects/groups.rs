//! An actor's effect selector is either a group number or a single effect ID.
//! Group rows start with setup and patrol death IDs. Five channels follow,
//! each with an impact ID and three injury IDs ordered by increasing severity.
use crate::{actors::Actor, records::Records, vitals::injury_band};

pub(crate) const EXPLICIT_ID: u32 = 0x40000;
pub(crate) const AGGREGATES: u32 = 0x4a0f70;
const SETUP: u32 = 0;
const PATROL_DEATH: u32 = 1;
const CHANNELS: u32 = 5;
const FIRST_CHANNEL: u32 = 4;
const COLUMNS: u32 = 4;
pub(super) const IDS_BYTES: u32 = FIRST_CHANNEL + CHANNELS * COLUMNS;
pub(super) const POLICY: u32 = IDS_BYTES;
pub(super) const ALTERNATE: u32 = POLICY + 2;

#[derive(Clone, Copy)]
pub(crate) struct Column(u8);

impl Column {
    pub(crate) const IMPACT: Self = Self(0);

    pub(super) fn injury(r: Records<'_>, actor: Actor) -> Option<Self> {
        let maximum = actor.max_health(r);
        let band = injury_band(actor.health(r).into(), maximum.into());
        // Recovery to the highest band cancels the old effects without
        // asking for a replacement. Column zero belongs to impacts.
        (band < 3).then(|| Self(3 - band))
    }
}

/// Keep the selector, never the address. A request or random draw can
/// replace the row before the next ID is read.
#[derive(Clone, Copy)]
pub(crate) struct Group(pub(crate) u8);

impl Group {
    /// Automatic effects require a nonzero selector. Direct impacts can
    /// still use group zero, or request an explicit ID of zero.
    pub(crate) fn automatic(selector: u8, flags: u32) -> Option<Self> {
        (selector != 0 && flags & EXPLICIT_ID == 0).then_some(Self(selector))
    }

    pub(super) fn slot(self) -> u32 {
        AGGREGATES + 4 * u32::from(self.0)
    }

    fn row(self, r: Records<'_>) -> u32 {
        r.u32(self.slot())
    }

    pub(crate) fn installed(self, r: Records<'_>) -> bool {
        self.row(r) != 0
    }

    fn automatic_id(self, r: Records<'_>, offset: u32) -> Option<u8> {
        let row = self.row(r);
        (row != 0).then(|| r.u8(row + offset)).filter(|&id| id != 0)
    }

    pub(super) fn setup(self, r: Records<'_>) -> Option<u8> {
        self.automatic_id(r, SETUP)
    }

    pub(crate) fn patrol_death(self, r: Records<'_>) -> Option<u8> {
        self.automatic_id(r, PATROL_DEATH)
    }

    pub(crate) fn allows_variant(self, r: Records<'_>) -> bool {
        r.u8(self.row(r) + POLICY) & 1 == 0
    }

    pub(crate) fn alternate(self, r: Records<'_>) -> u8 {
        r.u8(self.row(r) + ALTERNATE)
    }

    pub(crate) fn id(self, r: Records<'_>, channel: u32, column: Column) -> u8 {
        r.u8(self.row(r) + FIRST_CHANNEL + COLUMNS * channel + u32::from(column.0))
    }
}

/// Visit all selected channels in order. Finding an ID counts even if the
/// request cannot allocate an effect. A fresh fallback can draw again even
/// when channel zero was already selected.
pub(crate) fn publish(mask: u16, mut choose: impl FnMut(u32) -> u8, mut send: impl FnMut(u8)) {
    let mut found = false;
    for channel in 0..CHANNELS {
        if mask & (1 << channel) != 0 {
            let id = choose(channel);
            if id != 0 {
                send(id);
                found = true;
            }
        }
    }
    if !found {
        let id = choose(0);
        if id != 0 {
            send(id);
        }
    }
}

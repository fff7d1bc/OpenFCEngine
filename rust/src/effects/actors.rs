//! Automatic actor effects are selected at publication time. A delayed
//! request holds only the actor key, even when its bank changes during setup.
use super::{
    AGGREGATE_QUEUE, ATTACHMENT, DEFINITION, FLAGS, REMOVE, STOP, Services, World, buckets,
    control, definition,
};
use crate::{
    actors::Actor,
    records::Records,
    vitals::injury_band,
    weapons::impact::{aggregate, automatic, player_bank},
};

pub(super) const AGGREGATE_POOL: u32 = 0x4a13c8;
pub(super) const PUBLISHING: u32 = 0x4a13d8;
use crate::mission::phase::{BOARD, PHASE, PLAY};
const PERSISTENT: u8 = 4;

fn persistent(r: Records<'_>, def: u32) -> bool {
    if r.u16(def + 40) == 0 && r.u16(def + 42) as i16 > 0 {
        return true;
    }
    let timed = match r.u8(def + 4) {
        0x57..=0x59 => true,          // Ribbon, strand, glow
        0x5c => r.u16(def + 72) == 0, // Ring
        _ => false,
    };
    timed && r.u32(def + 32) == 0
}

fn classify(r: Records<'_>, bank: u32) {
    let mut visited = [0; 256];
    let mut path = [0; 256];
    let mark = |id| {
        let slot = control(bank, id);
        r.set_u8(slot, r.u8(slot) | PERSISTENT);
    };
    for root in 1..=u8::MAX {
        if visited[root as usize] != 0 || r.u8(control(bank, root)) & PERSISTENT != 0 {
            continue;
        }
        let mut length = 0;
        let mut id = root;
        // A new root may join an earlier path. Stamp that path again
        // to detect a cycle entered from the new root.
        while id != 0 && visited[id as usize] != root {
            let def = definition(r, bank, id);
            if def == 0 {
                break;
            }
            visited[id as usize] = root;
            path[length] = id;
            length += 1;
            if persistent(r, def) {
                mark(id);
            }
            id = r.u8(def + 21);
        }
        if visited[id as usize] == root {
            // Include the lead-in, but only include the root on a back edge.
            for &step in &path[1..length] {
                mark(step);
            }
            mark(id);
        }
    }
}

impl<H: Services> World<'_, H> {
    pub fn start(&self, actor: Actor) {
        if let Some(id) = automatic(self.r, actor, 0) {
            self.host.request(actor, id, player_bank(self.r, actor));
        }
    }

    pub fn queue(&self, actor: Actor) {
        let r = self.r;
        let pool = r.u32(AGGREGATE_POOL);
        if pool == 0 || matches!(r.u32(PHASE), PLAY | BOARD) {
            self.start(actor);
        } else if automatic(r, actor, 0).is_some() {
            let node = self.host.take(pool);
            if node != 0 {
                r.set_u32(node + 4, actor.key());
                r.set_u32(node, r.u32(AGGREGATE_QUEUE));
                r.set_u32(AGGREGATE_QUEUE, node);
            }
        }
    }

    pub fn drain(&self) {
        let r = self.r;
        let mut node = r.u32(AGGREGATE_QUEUE);
        for bank in 0..2 {
            classify(r, bank);
        }
        while node != 0 {
            self.start(Actor::at(r.u32(node + 4)).expect("queued actor"));
            node = r.u32(node);
        }
        self.host.free(r.u32(AGGREGATE_POOL));
        r.set_u32(AGGREGATE_POOL, 0);
        r.set_u32(AGGREGATE_QUEUE, 0);
    }

    fn cancel(&self, actor: Actor, id: Option<u8>) {
        let r = self.r;
        for slot in buckets() {
            let mut effect = r.u32(slot);
            while effect != 0 {
                if id.is_none_or(|id| r.u8(r.u32(effect + DEFINITION) + 20) == id) {
                    let link = r.u32(effect + ATTACHMENT);
                    if link != 0 && r.u8(link + 56) == 0 && r.u32(link + 4) == actor.key() {
                        if r.u8(effect + super::MODE) & STOP != 0 {
                            self.stop(effect);
                        } else if id.is_some() {
                            r.set_u8(effect + FLAGS, r.u8(effect + FLAGS) | REMOVE);
                        }
                    }
                }
                // A stop callback may replace the next owner.
                effect = r.u32(effect);
            }
        }
        self.cancel_requests(actor, id);
    }

    pub fn set(&self, actor: Actor, id: u8, start: bool) {
        if start {
            self.host.request(actor, id, false);
        } else {
            self.cancel(actor, Some(id));
        }
    }

    fn channel(&self, actor: Actor, channel: u32, column: u8) -> bool {
        let r = self.r;
        let table = aggregate(r, actor.bands(r));
        if table == 0 {
            return false;
        }
        let id = r.u8(table + 4 + 4 * channel + u32::from(column));
        if id == 0 {
            return false;
        }
        // Finding an ID consumes the channel even when allocation fails.
        self.host.request(actor, id, player_bank(r, actor));
        true
    }

    pub fn injury(&self, actor: Actor, channels: u16) {
        self.cancel(actor, None);
        let r = self.r;
        let maximum = actor.max_health(r);
        let column = 3 - injury_band(actor.health(r).into(), maximum.into());
        if column == 0 {
            return;
        }
        r.set_u8(PUBLISHING, 1);
        let mut requested = false;
        for index in 0..5 {
            if channels & (1 << index) != 0 {
                requested |= self.channel(actor, index, column);
            }
        }
        if !requested {
            self.channel(actor, 0, column);
        }
        r.set_u8(PUBLISHING, 0);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn only_duration_and_zero_interval_definitions_persist_without_a_repeat() {
        let def = 0x10000;
        fixture(def, 512, |r| {
            for kind in 0..=u8::MAX {
                r.set_u8(def + 4, kind);
                for interval in [0, 1, 0xffff] {
                    r.set_u16(def + 72, interval);
                    r.set_u32(def + 32, 0);
                    r.set_u16(def + 42, 0);
                    assert_eq!(
                        persistent(r, def),
                        matches!(kind, 0x57..=0x59) || (kind == 0x5c && interval == 0)
                    );
                    r.set_u32(def + 32, 1);
                    assert!(!persistent(r, def));
                    r.set_u16(def + 42, 1);
                    assert!(persistent(r, def));
                    r.set_u16(def + 42, 0x8000);
                    assert!(!persistent(r, def));
                }
            }
        });
    }
}

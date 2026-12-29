//! Automatic actor effects are selected at publication time. A delayed
//! request holds only the actor key, even when its bank changes during setup.
use super::{
    AGGREGATE_QUEUE, ATTACHMENT, DEFINITION, FLAGS, REMOVE, STOP, Services, World, buckets,
    control, definition, links,
};
use crate::{
    actors::Actor,
    effects::groups::{self, Column, Group},
    records::Records,
    weapons::impact::player_bank,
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

fn setup_id(r: Records<'_>, actor: Actor) -> Option<u8> {
    actor.effect_group(r)?.setup(r)
}

impl<H: Services> World<'_, H> {
    pub fn start(&self, actor: Actor) {
        if let Some(id) = setup_id(self.r, actor) {
            self.host.request(actor, id, player_bank(self.r, actor));
        }
    }

    pub fn queue(&self, actor: Actor) {
        let r = self.r;
        let pool = r.u32(AGGREGATE_POOL);
        if pool == 0 || matches!(r.u32(PHASE), PLAY | BOARD) {
            self.start(actor);
        } else if setup_id(r, actor).is_some() {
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
                    if links::actor(r, link) == Some(actor) {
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

    pub fn injury(&self, actor: Actor, channels: u16) {
        self.cancel(actor, None);
        let r = self.r;
        let Some(column) = Column::injury(r, actor) else {
            return;
        };
        r.set_u8(PUBLISHING, 1);
        groups::publish(
            channels,
            |channel| {
                // A request can change the actor's selector as well as the row.
                let group = Group(actor.effect_selector(r));
                if group.installed(r) {
                    group.id(r, channel, column)
                } else {
                    0
                }
            },
            |id| self.host.request(actor, id, player_bank(r, actor)),
        );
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

//! When an actor is replaced, its attached effects retain either a
//! private model or a settled pose. The last retained effect can settle
//! that model while other owners still use the link.
use super::{ATTACHMENT, MODE, STOP, Storage, World, pose};
use crate::{
    actors::Actor,
    contacts::{BASIS, ORIGIN},
    pool::Route,
    records::Records,
};

pub(crate) const ATTACHMENTS: u32 = 0x4a13e4;
// A bound link keeps the actor key and ID where a detached pose stores
// its first two basis words. A detached pose and a model share the same
// basis and origin offsets. The source pointer can name a private copy.
pub(crate) const ACTOR_KEY: u32 = BASIS;
pub(super) const ACTOR_ID: u32 = ACTOR_KEY + 4;
pub(crate) const SOURCE: u32 = 52;
pub(crate) const KIND: u32 = 56;
pub(crate) const FLAGS: u32 = 57;
pub(super) const COUNT: u32 = 58;
pub(super) const SCALE: u32 = 60;
pub(super) const RETAINED: u32 = 62;
pub(super) const U_SHIFT: u32 = 64;
pub(super) const V_SHIFT: u32 = 65;
pub(crate) const GROUPS: u32 = 66;
pub(crate) const HANDLER: u32 = 72;

// KIND says how to interpret the actor words. DETACHED records the later
// loss of a live actor. A link created without an actor has no such loss.
pub(crate) const BOUND: u8 = 0;
pub(super) const UNBOUND: u8 = 1;
pub(super) const DETACHED: u8 = 1;
pub(crate) const OWNS_MODEL: u8 = 2;
pub(super) const FIXED_POSE: u8 = 4;
pub(super) const SETTLE: u8 = 8;

/// Only the link update checks for a recycled actor slot. Other readers
/// use the current binding until that update detaches it.
pub(crate) fn actor(r: Records<'_>, link: u32) -> Option<Actor> {
    if link == 0 || r.u8(link + KIND) != BOUND {
        return None;
    }
    Actor::at(r.u32(link + ACTOR_KEY))
}

pub(crate) fn model(r: Records<'_>, link: u32) -> u32 {
    if link == 0 { 0 } else { r.u32(link + SOURCE) }
}

pub(crate) fn shifts(r: Records<'_>, link: u32) -> Option<[u8; 2]> {
    if link == 0 {
        return None;
    }
    let uv = [r.u8(link + U_SHIFT), r.u8(link + V_SHIFT)];
    (uv != [0, 0]).then_some(uv)
}

/// Every owner keeps the link alive. Only owners without STOP count
/// toward the decision to settle a private model during the link update.
pub(super) fn add_owner(r: Records<'_>, owner: u32, link: u32, mode: u8) {
    r.set_u32(owner + ATTACHMENT, link);
    if link == 0 {
        return;
    }
    r.set_u16(link + COUNT, r.u16(link + COUNT).wrapping_add(1));
    if mode & STOP == 0 {
        r.set_u16(link + RETAINED, r.u16(link + RETAINED).wrapping_add(1));
    }
}

pub(super) fn remove_owner(r: Records<'_>, owner: u32) {
    let link = r.u32(owner + ATTACHMENT);
    if link == 0 {
        return;
    }
    r.set_u16(link + COUNT, r.u16(link + COUNT).wrapping_sub(1));
    // The first store can change either the mode or the link itself.
    if r.u8(owner + MODE) & STOP == 0 {
        let link = r.u32(owner + ATTACHMENT);
        r.set_u16(link + RETAINED, r.u16(link + RETAINED).wrapping_sub(1));
    }
}

fn settle(r: Records<'_>, link: u32, model: u32) {
    let mut snapshot = crate::contacts::Shape::at(model).pose(r);
    pose::socket(r, model, 255, false, |i, v| {
        snapshot.origin[i] = snapshot.origin[i].wrapping_add(v)
    });
    crate::contacts::store_basis(r, link + BASIS, snapshot.basis);
    crate::contacts::store_vector(r, link + ORIGIN, snapshot.origin);
    r.set_u32(link + SOURCE, 0);
}

impl<H: Storage> World<'_, H> {
    fn detach(&self, link: u32) {
        let r = self.r;
        let Some(actor) = Actor::at(r.u32(link + ACTOR_KEY)) else {
            return;
        };
        if actor.id(r) == r.u32(link + ACTOR_ID) {
            return;
        }
        let mut flags = r.u8(link + FLAGS);
        let model = actor.shape().key();
        let copy = if flags & FIXED_POSE != 0 {
            0
        } else {
            self.host.allocate(76, Route::High)
        };
        if copy != 0 {
            r.copy(model, copy, 76);
            r.set_u32(link + SOURCE, copy);
            flags |= OWNS_MODEL;
        } else {
            settle(r, link, model);
        }
        r.set_u8(link + KIND, UNBOUND);
        r.set_u8(link + FLAGS, flags | DETACHED);
    }

    fn release_link(&self, link: u32) {
        let r = self.r;
        if r.u8(link + FLAGS) & OWNS_MODEL != 0 {
            self.host.free(r.u32(link + SOURCE));
        }
        self.host.free(link);
    }

    pub fn update_links(&self) {
        let r = self.r;
        let mut slot = ATTACHMENTS;
        loop {
            let link = r.u32(slot);
            if link == 0 {
                break;
            }
            if r.u8(link + KIND) == BOUND {
                self.detach(link);
            }
            let mut flags = r.u8(link + FLAGS);
            if r.u16(link + RETAINED) == 0 {
                flags |= SETTLE;
            }
            let model = r.u32(link + SOURCE);
            if model != 0 && flags & (OWNS_MODEL | SETTLE) == (OWNS_MODEL | SETTLE) {
                settle(r, link, model);
                self.host.free(model);
                flags = (flags & !(OWNS_MODEL | SETTLE)) | DETACHED;
                r.set_u8(link + KIND, UNBOUND);
            }
            r.set_u8(link + FLAGS, flags);
            if r.u16(link + COUNT) != 0 {
                slot = link;
            } else {
                r.set_u32(slot, r.u32(link));
                r.set_u32(link, 0);
                self.release_link(link);
            }
        }
    }

    pub fn clear_links(&self) {
        let r = self.r;
        let mut link = r.u32(ATTACHMENTS);
        while link != 0 {
            let next = r.u32(link);
            self.release_link(link);
            link = next;
        }
        r.set_u32(ATTACHMENTS, 0);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{geometry::Vec3, records::fixture};
    use std::{cell::RefCell, collections::VecDeque};

    const ACTOR: u32 = 0x490000;
    const LINK: u32 = ACTOR + 0x100;
    const COPY: u32 = LINK + 0x100;
    const GROUP: u32 = COPY + 0x100;
    const DEF: u32 = GROUP + 0x100;
    const PLACEMENT: u32 = DEF + 0x100;
    const REQUEST: u32 = PLACEMENT + 0x100;

    #[derive(Default)]
    struct Inventory {
        allocations: RefCell<VecDeque<(u32, Route, u32)>>,
        freed: RefCell<Vec<u32>>,
    }
    impl Inventory {
        fn expect(&self, bytes: u32, route: Route, key: u32) {
            self.allocations.borrow_mut().push_back((bytes, route, key));
        }
    }
    impl Storage for Inventory {
        fn allocate(&self, bytes: u32, route: Route) -> u32 {
            let (len, plan, key) = self
                .allocations
                .borrow_mut()
                .pop_front()
                .expect("expected allocation");
            assert_eq!((len, plan), (bytes, route));
            key
        }
        fn free(&self, key: u32) {
            self.freed.borrow_mut().push(key);
        }
        fn floor(&self, point: Vec3) -> i32 {
            assert_eq!(point, [5, 6, 7]);
            61
        }
    }

    fn visit(f: impl FnOnce(World<'_, Inventory>)) {
        fixture(0x480000, 0xb0000, |r| {
            let w = World {
                r,
                host: Inventory::default(),
            };
            f(w);
        });
    }

    #[test]
    fn stale_actor_retains_its_own_model_until_the_last_dependent_is_gone() {
        visit(|w| {
            let r = w.r;
            r.set_u32(ATTACHMENTS, LINK);
            r.set_u32(LINK + 4, ACTOR);
            r.set_u32(LINK + 8, 17);
            r.set_u16(LINK + COUNT, 2);
            r.set_u16(LINK + RETAINED, 1);
            r.set_u32(ACTOR + 80, 92);
            r.set_u32(ACTOR + 92, 11);
            w.host.expect(76, Route::High, COPY);
            w.update_links();
            assert_eq!(r.u8(LINK + FLAGS), DETACHED | OWNS_MODEL);
            assert_eq!(r.u32(LINK + SOURCE), COPY);
            r.set_u32(ACTOR + 80, 1000);
            r.set_u16(LINK + RETAINED, 0);
            w.update_links();
            assert_eq!(r.u32(LINK + 40), 103);
            assert_eq!(r.u8(LINK + FLAGS), DETACHED);
            assert_eq!(r.u32(LINK + SOURCE), 0);
            w.clear_links();
            assert_eq!(*w.host.freed.borrow(), [COPY, LINK]);
            assert_eq!(r.u32(ATTACHMENTS), 0);
        });
    }

    #[test]
    fn repeated_placement_queues_a_fresh_point_but_keeps_the_old_definition() {
        use super::super::{PROXIMITY, control, definition};
        visit(|w| {
            let r = w.r;
            for i in 0..3 {
                r.set_u32(DEF + 8 + 4 * i, i + 5);
            }
            r.set_u8(DEF + 20, 3);
            r.set_u8(DEF + 50, 1);
            r.set_u16(DEF + 28, 2);
            r.set_u16(DEF + 40, 1);
            r.set_u16(DEF + 42, 60);
            r.set_u8(control(1, 3), 255);
            for i in 0..2 {
                w.host.expect(76, Route::Low, PLACEMENT + i * 80);
                w.host.expect(32, Route::High, REQUEST + i * 32);
                if i == 0 {
                    w.host.expect(88, Route::Low, COPY);
                }
                assert!(w.register(DEF, 88, 1));
                assert_eq!(definition(r, 1, 3), COPY);
                assert_eq!(r.u32(PROXIMITY), REQUEST + i * 32);
                assert_eq!(r.u32(PLACEMENT + i * 80 + 20), 61);
                assert_eq!(r.u32(PLACEMENT + i * 80 + 24), 7 + 32);
            }
            assert_eq!(r.u32(REQUEST + 32), REQUEST);
            assert_eq!(r.u8(control(1, 3)), 0);
            assert_eq!(r.u16(COPY + 40), u16::MAX);
            assert_eq!(r.u16(COPY + 42), 0);
            assert!(w.host.freed.borrow().is_empty());
        });
    }

    #[test]
    fn failed_replacement_preserves_a_definition_but_releases_an_aggregate() {
        use super::super::{definition, groups::AGGREGATES};
        visit(|w| {
            let r = w.r;
            r.set_u8(DEF + 20, 4);
            r.set_u16(DEF + 22, 0xabcd);
            r.set_u8(DEF + 21, 13);
            w.host.expect(84, Route::Low, COPY);
            w.host.expect(28, Route::Low, GROUP);
            w.host.expect(84, Route::Low, 0);
            w.host.expect(28, Route::Low, 0);
            assert!(w.register(DEF, 84, 0));
            assert!(w.register_aggregate(DEF));
            assert_eq!(r.u16(GROUP + 24), 0xabcd);
            assert_eq!(r.u8(GROUP + 26), 13);
            assert!(!w.register(DEF, 84, 0));
            assert!(!w.register_aggregate(DEF));
            assert_eq!(definition(r, 0, 4), COPY);
            assert_eq!(r.u32(AGGREGATES + 16), 0);
            assert_eq!(*w.host.freed.borrow(), [GROUP]);
        });
    }
}

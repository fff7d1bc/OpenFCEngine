//! Camera requests can publish a generator and all its descendants.
//! A range exit only releases visible owners, leaving pending births alone.
use super::{ATTACHMENT, PROXIMITY, Services, World, buckets, definition, request::overrides};
use crate::actors::fields;
use crate::{
    actors::Actor,
    geometry::{Vec3, folded_length},
    records::Records,
};

pub(super) use crate::actors::PLAYER_COUNT;
const ID: u32 = 4;
const BANK: u32 = 8;
const OWNER: u32 = 16;
const OWNER_ID: u32 = 20;
const PLACEMENT: u32 = 24;
const ACTIVE: u32 = 28;
const REQUEST: u32 = 68;

fn position(r: Records<'_>, item: u32, actor: Option<Actor>, def: u32) -> u32 {
    if let Some(actor) = actor {
        return actor.key() + fields::POSITION;
    }
    let placement = r.u32(item + PLACEMENT);
    if placement != 0 && r.u8(placement + overrides::FLAGS as u32) & overrides::POSITION != 0 {
        placement + overrides::POSITION_OFFSET as u32
    } else {
        def + 8
    }
}

pub(super) fn nearby(r: Records<'_>, point: u32, center: Vec3) -> bool {
    let delta =
        core::array::from_fn(|i| (r.u32(point + 4 * i as u32) as i32).wrapping_sub(center[i]));
    folded_length(delta) < 0x20000
}

impl<H: super::Storage> World<'_, H> {
    pub fn queue_nearby(&self, id: u8, bank: u32, owner: u32, overrides: u32) {
        let r = self.r;
        let item = self.host.allocate(32, crate::pool::Route::High);
        if item == 0 {
            return;
        }
        r.set_u8(item + ID, id);
        r.set_u8(item + ACTIVE, 0);
        r.set_u32(item + BANK, bank);
        r.set_u32(item + OWNER, owner);
        if let Some(actor) = Actor::at(owner) {
            r.set_u32(item + OWNER_ID, actor.id(r));
        }
        r.set_u32(item + PLACEMENT, overrides);
        r.set_u32(item, r.u32(PROXIMITY));
        r.set_u32(PROXIMITY, item);
    }
}

impl<H: Services> World<'_, H> {
    fn discard(&self, slot: u32, item: u32, next: u32) {
        self.r.set_u32(slot, next);
        self.r.set_u32(item, 0);
        self.host.free(item);
    }

    pub(super) fn cancel_requests(&self, actor: Actor, id: Option<u8>) {
        let r = self.r;
        let mut slot = PROXIMITY;
        let mut item = r.u32(slot);
        while item != 0 {
            let next = r.u32(item);
            if r.u32(item + OWNER) == actor.key() && id.is_none_or(|id| id == r.u8(item + ID)) {
                self.discard(slot, item, next);
            } else {
                slot = item;
            }
            item = next;
        }
    }

    fn enter_range(&self, item: u32) {
        let r = self.r;
        let link = self.host.attach(
            r.u32(item + OWNER),
            r.u8(item + ID),
            r.u32(item + BANK),
            r.u32(item + PLACEMENT),
        );
        if link == 0 {
            return;
        }
        r.set_u32(link + REQUEST, item);
        // The attachment may have changed the request during initialization.
        if self.host.spawn(
            link,
            0,
            r.u8(item + ID),
            r.u32(item + PLACEMENT),
            r.u32(item + BANK),
        ) != 0
        {
            r.set_u8(item + ACTIVE, r.u8(item + ACTIVE) | 1);
        }
    }

    fn leave_range(&self, item: u32) {
        let r = self.r;
        for mut slot in buckets() {
            let mut effect = r.u32(slot);
            while effect != 0 {
                let link = r.u32(effect + ATTACHMENT);
                let next = r.u32(effect);
                if link != 0 && r.u32(link + REQUEST) == item {
                    r.set_u32(slot, next);
                    r.set_u32(effect, 0);
                    self.notify(effect, 10);
                } else {
                    slot = effect;
                }
                effect = next;
            }
        }
        r.set_u8(item + ACTIVE, r.u8(item + ACTIVE) & !1);
    }

    pub fn proximity(&self) {
        let r = self.r;
        let primary = self.host.center(0);
        let split = || r.u32(PLAYER_COUNT) as i32 > 1;
        let secondary = if split() { self.host.center(1) } else { [0; 3] };
        let mut slot = PROXIMITY;
        let mut item = r.u32(slot);
        while item != 0 {
            let next = r.u32(item);
            let def = definition(r, r.u32(item + BANK), r.u8(item + ID));
            // An absent definition advances the cursor without updating
            // the predecessor used to unlink a later stale request.
            if def != 0 {
                let actor = Actor::at(r.u32(item + OWNER));
                if actor.is_some_and(|a| a.id(r) != r.u32(item + OWNER_ID)) {
                    self.discard(slot, item, next);
                } else {
                    let point = position(r, item, actor, def);
                    let close =
                        nearby(r, point, primary) || (split() && nearby(r, point, secondary));
                    match (r.u8(item + ACTIVE) & 1 != 0, close) {
                        (true, false) => self.leave_range(item),
                        (false, true) => self.enter_range(item),
                        _ => {}
                    }
                    slot = item;
                }
            }
            item = next;
        }
    }
}

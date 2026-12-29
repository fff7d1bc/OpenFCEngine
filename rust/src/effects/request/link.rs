//! Attachments outlive individual generators and preserve the original
//! model or a detached position, scale and orientation.
use super::{Actor, Events, Overrides, Records, Route, World, control, definition, overrides};
use crate::actors::fields;
use crate::contacts::{BASIS, ORIGIN, Shape};
use crate::effects::{links, pose::IDENTITY};

pub(super) fn valid_socket(r: Records<'_>, source: u32, selector: u8) -> bool {
    let asset = r.u32(source);
    if asset == 0 {
        return false;
    }
    if r.u32(asset + 12) & 0x0200_0000 != 0 {
        let table = r.u32(asset + 56);
        return table != 0 && (selector as i8) >= 0 && u32::from(selector) < r.u32(table);
    }
    // Rigid models allow a signed byte index, including -1.
    r.u8((asset + 48).wrapping_add_signed(i32::from(selector as i8))) != 255
}

impl<H: Events> World<'_, H> {
    fn bind(&self, link: u32, actor: Actor) {
        let r = self.r;
        r.set_u32(link + links::ACTOR_KEY, actor.key());
        let id = actor.id(r);
        r.set_u32(link + links::ACTOR_ID, if id == 0 { u32::MAX } else { id });
        r.set_u8(link + links::KIND, links::BOUND);
        r.set_u32(link + links::SOURCE, actor.shape().key());
        r.set_u8(link + links::U_SHIFT, r.u8(actor.key() + fields::U_SHIFT));
        r.set_u8(link + links::V_SHIFT, r.u8(actor.key() + fields::V_SHIFT));
        // The group query may replace the actor's texture shifts.
        r.set_u8(link + links::GROUPS, self.host.groups(actor));
    }

    fn detached(&self, link: u32, data: H::Data) {
        let r = self.r;
        r.set_u8(link + links::GROUPS, 1);
        r.set_u8(link + links::V_SHIFT, 0);
        r.set_u8(link + links::U_SHIFT, 0);
        if data.byte(overrides::FLAGS).unwrap_or(0) & overrides::BASIS != 0 {
            for i in 0..9 {
                r.set_u32(link + BASIS + 4 * i, data.word(28 + 4 * i as usize) as u32);
            }
        } else {
            r.copy(IDENTITY, link + BASIS, 36);
        }
        r.set_u8(link + links::KIND, links::UNBOUND);
    }

    pub fn attach(
        &self,
        owner: u32,
        id: u8,
        bank: u32,
        data: H::Data,
        handler: u32,
        force: bool,
    ) -> u32 {
        let link = self.host.allocate(76, Route::High);
        if link == 0 {
            return 0;
        }
        let r = self.r;
        r.set_u32(link + links::HANDLER, handler);
        r.set_u32(link + links::SOURCE, 0);
        r.set_u32(link + 68, 0);
        if let Some(actor) = Actor::at(owner) {
            self.bind(link, actor);
        } else {
            self.detached(link, data);
        }

        let flags = data.byte(overrides::FLAGS).unwrap_or(0);
        if flags & overrides::MODEL != 0 {
            r.set_u32(
                link + links::SOURCE,
                data.word(overrides::MODEL_OFFSET) as u32,
            );
        }
        if flags & overrides::POSITION != 0 && r.u8(link + links::KIND) != links::BOUND {
            for i in 0..3 {
                r.set_u32(
                    link + ORIGIN + 4 * i,
                    data.word(overrides::POSITION_OFFSET + 4 * i as usize) as u32,
                );
            }
        }
        let source = r.u32(link + links::SOURCE);
        let scale = if source != 0 {
            Shape::at(source).volume_radius(r) >> 4
        } else if flags & overrides::SCALE != 0 && data.word(0) > 0 {
            data.word(0) >> 4
        } else {
            256
        };
        r.set_u16(link + links::SCALE, scale as u16);

        let def = definition(r, bank, id);
        let fixed = def != 0
            && (force
                || r.u8(def + 50) & super::FIXED_ATTACHMENT != 0
                || r.u8(control(bank, id)) & 4 != 0);
        r.set_u8(
            link + links::FLAGS,
            if fixed { links::FIXED_POSE } else { 0 },
        );
        r.set_u16(link + links::COUNT, 0);
        r.set_u16(link + links::RETAINED, 0);
        r.set_u32(link, r.u32(links::ATTACHMENTS));
        r.set_u32(links::ATTACHMENTS, link);
        link
    }
}

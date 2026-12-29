//! Attachments outlive individual generators and preserve the original
//! model or a detached position, scale and orientation.
use super::{Actor, Events, Overrides, Records, Route, World, control, definition};
use crate::actors::fields;
use crate::effects::{links::ATTACHMENTS, pose::IDENTITY};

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
        r.set_u32(link + 4, actor.key());
        let id = actor.id(r);
        r.set_u32(link + 8, if id == 0 { u32::MAX } else { id });
        r.set_u8(link + 56, 0);
        r.set_u32(link + 52, actor.shape().key());
        r.set_u8(link + 64, r.u8(actor.key() + fields::U_SHIFT));
        r.set_u8(link + 65, r.u8(actor.key() + fields::V_SHIFT));
        // The group query may replace the actor's texture shifts.
        r.set_u8(link + 66, self.host.groups(actor));
    }

    fn detached(&self, link: u32, data: H::Data) {
        let r = self.r;
        r.set_u8(link + 66, 1);
        r.set_u8(link + 65, 0);
        r.set_u8(link + 64, 0);
        if data.byte(73).unwrap_or(0) & 8 != 0 {
            for i in 0..9 {
                r.set_u32(link + 4 + 4 * i, data.word(28 + 4 * i as usize) as u32);
            }
        } else {
            r.copy(IDENTITY, link + 4, 36);
        }
        r.set_u8(link + 56, 1);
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
        r.set_u32(link + 72, handler);
        r.set_u32(link + 52, 0);
        r.set_u32(link + 68, 0);
        if let Some(actor) = Actor::at(owner) {
            self.bind(link, actor);
        } else {
            self.detached(link, data);
        }

        let flags = data.byte(73).unwrap_or(0);
        if flags & 64 != 0 {
            r.set_u32(link + 52, data.word(68) as u32);
        }
        if flags & 4 != 0 && r.u8(link + 56) != 0 {
            for i in 0..3 {
                r.set_u32(link + 40 + 4 * i, data.word(16 + 4 * i as usize) as u32);
            }
        }
        let source = r.u32(link + 52);
        let scale = if source != 0 {
            (r.u32(source + 64) as i32) >> 4
        } else if flags & 1 != 0 && data.word(0) > 0 {
            data.word(0) >> 4
        } else {
            256
        };
        r.set_u16(link + 60, scale as u16);

        let def = definition(r, bank, id);
        let fixed =
            def != 0 && (force || r.u8(def + 50) & 64 != 0 || r.u8(control(bank, id)) & 4 != 0);
        r.set_u8(link + 57, if fixed { 4 } else { 0 });
        r.set_u16(link + 58, 0);
        r.set_u16(link + 62, 0);
        r.set_u32(link, r.u32(ATTACHMENTS));
        r.set_u32(ATTACHMENTS, link);
        link
    }
}

//! Age last frame's owners first. A geometry or proximity callback can
//! enqueue more owners, which become visible together at the end.
use super::{
    ATTACHMENT, DEFINITION, METHOD, NEWEST, PROXIMITY, World, buckets, create::Bucket, links,
};

#[cfg(test)]
mod tests;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Pass {
    AreaWeapons,
    Links,
    Strands,
    Bolts,
    Rings(u32),
    Clouds(u32),
    Sprites(u32),
    Fragments(u32),
    Sweep(u32),
    Glows(u32),
    Ribbons(u32),
    Proximity,
}

pub trait Steps {
    fn pass(&self, pass: Pass, ticks: u32);
    fn age(&self, owner: u32, ticks: u32) -> bool;
    fn notify(&self, handler: u32, owner: u32, method: u32, argument: u32);
}

impl<H: Steps> World<'_, H> {
    fn age_bucket(&self, mut slot: u32, ticks: u32) {
        let r = self.r;
        let mut owner = r.u32(slot);
        while owner != 0 {
            // Visit the saved successor but unlink using the live one.
            let next = r.u32(owner);
            if self.host.age(owner, ticks) {
                r.set_u32(slot, r.u32(owner));
                r.set_u32(owner, 0);
                self.host.notify(r.u32(owner + METHOD), owner, 10, 0);
            } else {
                slot = owner;
            }
            owner = next;
        }
    }

    fn notify_attachments(&self, ticks: u32) {
        let r = self.r;
        let mut owner = Bucket::Ribbon.first(r);
        while owner != 0 {
            let link = r.u32(owner + ATTACHMENT);
            if link != 0 {
                let handler = r.u32(link + links::HANDLER);
                if handler != 0 {
                    self.host.notify(r.u32(handler + 4), owner, 1, ticks);
                }
            }
            owner = r.u32(owner);
        }
    }

    fn publish(&self) -> Result<(), u8> {
        let r = self.r;
        let mut owner = r.u32(NEWEST);
        while owner != 0 {
            let next = r.u32(owner);
            let kind = r.u8(r.u32(owner + DEFINITION) + 4);
            let bucket = Bucket::from_tag(kind).ok_or(kind)?;
            // Newest-first insertion restores birth order within a bucket.
            r.set_u32(owner, bucket.first(r));
            r.set_u32(bucket.slot(), owner);
            r.set_u32(NEWEST, next);
            owner = next;
        }
        Ok(())
    }

    pub fn tick(&self, ticks: u32) -> Result<(), u8> {
        let r = self.r;
        let run = |pass| self.host.pass(pass, ticks);
        run(Pass::AreaWeapons);
        run(Pass::Links);
        for slot in buckets() {
            self.age_bucket(slot, ticks);
        }
        run(Pass::Strands);
        run(Pass::Bolts);
        run(Pass::Rings(Bucket::Ring.first(r)));
        run(Pass::Clouds(Bucket::Cloud.first(r)));
        run(Pass::Sprites(Bucket::Sprite.first(r)));
        run(Pass::Fragments(Bucket::Pieces.first(r)));
        run(Pass::Sweep(Bucket::Pieces.first(r)));
        run(Pass::Glows(Bucket::Glow.first(r)));
        run(Pass::Ribbons(Bucket::Ribbon.first(r)));
        self.notify_attachments(ticks);
        if r.u32(PROXIMITY) != 0 {
            run(Pass::Proximity);
        }
        self.publish()
    }
}

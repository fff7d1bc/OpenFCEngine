//! A new generator can synchronously ask for its successor. Each call
//! owns its placement, but a relative origin can refer to the shared
//! camera anchor, whose position can change during delivery.
use super::{
    AT_LAST_REPEAT, ATTACHMENT, BANK, CUE, DEFINITION, DELAY_DONE, FLAGS, MODE, POLICY, POSE,
    SELECTOR, SUCCESSOR, Storage, WIDTH, World, control, definition, links, pose,
};
use crate::{
    actors::{Actor, grid::CENTERS},
    contacts::{Shape, vector},
    geometry::{Vec3, distance3, folded_length},
    pool::Route,
    records::Records,
    weapons::area::ribbon::PENDING,
};

mod link;
mod presentation;
#[cfg(test)]
mod tests;

pub use presentation::Origin;
#[cfg(all(not(test), not(feature = "module-tests")))]
pub use presentation::center;
#[cfg(all(not(test), feature = "module-tests"))]
pub use presentation::flash;

const FIXED_ATTACHMENT: u8 = 64;

/// Byte offsets and selection bits in the optional placement packet.
/// Even a packet with no selected fields can affect socket inheritance.
pub(crate) mod overrides {
    pub const DIRECTION_OFFSET: usize = 4;
    pub const POSITION_OFFSET: usize = 16;
    pub const MAGNITUDE_OFFSET: usize = 64;
    pub const MODEL_OFFSET: usize = 68;
    pub const FLAGS: usize = 73;

    pub const SCALE: u8 = 1;
    pub const IMPULSE: u8 = 2;
    pub const POSITION: u8 = 4;
    pub const BASIS: u8 = 8;
    pub const SOCKET: u8 = 32;
    pub const MODEL: u8 = 64;
}

/// An immediate effect can override selected fields in a 76-byte packet.
pub(crate) struct Placement([u32; 19]);

impl Placement {
    fn new(flags: u8) -> Self {
        let mut words = [0; 19];
        words[18] = u32::from(flags) << 8;
        Self(words)
    }

    fn set_vector(&mut self, offset: usize, vector: Vec3) {
        let start = offset / 4;
        self.0[start..start + 3].copy_from_slice(&vector.map(|v| v as u32));
    }

    pub(crate) fn model(shape: Shape) -> Self {
        let mut packet = Self::new(overrides::MODEL);
        packet.0[overrides::MODEL_OFFSET / 4] = shape.key();
        packet
    }

    pub(crate) fn impulse(direction: Vec3, magnitude: u16) -> Self {
        let mut packet = Self::new(overrides::IMPULSE);
        packet.set_vector(overrides::DIRECTION_OFFSET, direction);
        packet.0[overrides::MAGNITUDE_OFFSET / 4] = magnitude.into();
        packet
    }

    pub(crate) fn point(position: Vec3, radius: i32) -> Self {
        let mut packet = Self::new(overrides::POSITION | overrides::SCALE);
        packet.0[0] = radius as u32;
        packet.set_vector(overrides::POSITION_OFFSET, position);
        packet
    }

    pub(crate) fn words(&self) -> &[u32; 19] {
        &self.0
    }
}

pub trait Overrides: Copy + Default {
    fn byte(self, offset: usize) -> Option<u8>;
    fn word(self, offset: usize) -> i32 {
        i32::from_le_bytes(core::array::from_fn(|i| {
            self.byte(offset + i).expect("placement word")
        }))
    }
}

pub trait Events: Storage {
    type Data: Overrides;
    fn groups(&self, actor: Actor) -> u8;
    fn sprite(&self, def: u32) -> u32;
    fn ribbon(&self, def: u32) -> u32;
    fn glow(&self, def: u32) -> u32;
    fn cloud(&self, def: u32) -> u32;
    fn dispatch(&self, owner: u32, method: u32, data: Self::Data) -> u32;
    fn shake(&self, actor: Actor, power: u32);
    fn damage(&self, origin: Origin, power: u16, radius: i16, source: u32);
    fn sound_event(&self, cue: u8, actor: u32);
    fn sound_point(&self, cue: u8, point: Vec3);
}

struct Pose<D> {
    data: D,
    words: [i32; 12],
    width: u16,
    selector: u8,
}

impl<D: Overrides> pose::Placement for Pose<D> {
    fn option(&self, i: usize) -> Option<u8> {
        self.data.byte(i)
    }
    fn word(&self, i: usize) -> i32 {
        self.words[i]
    }
    fn put(&mut self, i: usize, value: i32) {
        self.words[i] = value;
    }
    fn width(&self) -> u16 {
        self.width
    }
    fn set_width(&mut self, width: u16) {
        self.width = width;
    }
    fn selector(&self) -> u8 {
        self.selector
    }
    fn set_selector(&mut self, selector: u8) {
        self.selector = selector;
    }
}

impl<D: Overrides> Pose<D> {
    fn new(r: Records<'_>, def: u32, parent: u32, link: u32, data: D) -> Self {
        let selector = if parent == 0 {
            0
        } else {
            r.u8(parent + SELECTOR)
        };
        let mut out = Self {
            data,
            words: [0; 12],
            width: 0,
            selector,
        };
        pose::refresh(r, def, parent, link, &mut out);
        out
    }

    fn origin(&self, r: Records<'_>, def: u32, source: u32, link: u32) -> Origin {
        let policy = r.u16(def + 50).into();
        if let Some(key) = pose::origin(r, source, policy, link, |i| self.words[9 + i] as u32) {
            Origin::Shared(key)
        } else {
            Origin::Local([self.words[9], self.words[10], self.words[11]])
        }
    }

    fn install(self, r: Records<'_>, owner: u32, source: u32) {
        let invalid = source != 0 && !link::valid_socket(r, source, self.selector);
        r.set_u8(owner + SELECTOR, if invalid { 255 } else { self.selector });
        for (i, value) in self.words.into_iter().enumerate() {
            r.set_u32(owner + POSE + 4 * i as u32, value as u32);
        }
        r.set_u16(owner + WIDTH, self.width);
    }
}

fn queues(mode: u8) -> bool {
    mode & 5 == 4
}

impl<H: Events> World<'_, H> {
    pub fn request(&self, owner: u32, id: u8, data: H::Data, bank: u32, handler: u32) -> u32 {
        let r = self.r;
        if definition(r, bank, id) == 0 {
            return 0;
        }
        if queues(r.u8(control(bank, id))) {
            if Actor::at(owner).is_some_and(|actor| actor.id(r) != 0) {
                self.queue_nearby(id, bank, owner, 0);
            }
            return 0;
        }
        let link = self.attach(
            owner,
            id,
            bank,
            data,
            handler,
            r.u8(super::actors::PUBLISHING) != 0,
        );
        self.spawn(link, 0, id, data, bank)
    }

    pub fn spawn(&self, link: u32, parent: u32, id: u8, data: H::Data, bank: u32) -> u32 {
        self.spawn_next(
            &mut Chain {
                link,
                bank,
                seen: [0; 8],
            },
            parent,
            id,
            data,
        )
    }

    fn spawn_next(&self, chain: &mut Chain, parent: u32, id: u8, data: H::Data) -> u32 {
        let r = self.r;
        let (link, bank) = (chain.link, chain.bank);
        let def = definition(r, bank, id);
        if def == 0 || !chain.visit(id) {
            return 0;
        }
        let source = links::model(r, link);
        let pose = Pose::new(r, def, parent, link, data);
        let origin = pose.origin(r, def, source, link);
        if !origin.eligible(r, bank, id) {
            return 0;
        }
        let owner = self.create_effect(def);
        if owner == 0 {
            return 0;
        }
        r.set_u32(owner + DEFINITION, def);
        let mut mode = r.u8(owner + MODE);
        if definition(r, bank, id) != 0 {
            mode |= r.u8(control(bank, id));
        }
        if bank == 1 {
            mode |= BANK;
        }
        r.set_u8(owner + MODE, mode);
        links::add_owner(r, owner, link, mode);
        pose.install(r, owner, source);
        if self.host.dispatch(owner, 0, data) == 0 {
            self.host.dispatch(owner, 10, H::Data::default());
            return 0;
        }
        self.birth(owner, origin);
        r.set_u32(owner, r.u32(super::NEWEST));
        r.set_u32(super::NEWEST, owner);
        self.play_cue(owner, id);
        if link != 0 && r.u8(owner + POLICY) & FIXED_ATTACHMENT != 0 {
            r.set_u8(
                link + links::FLAGS,
                r.u8(link + links::FLAGS) | links::SETTLE,
            );
        }
        if let Some(next) = successor(r, def, parent, id) {
            self.spawn_next(chain, owner, next, H::Data::default());
            // Even a rejected child consumes its parent's successor.
            r.set_u8(owner + SUCCESSOR, 0);
            r.set_u8(owner + FLAGS, r.u8(owner + FLAGS) | DELAY_DONE);
        }
        owner
    }
}

fn successor(r: Records<'_>, def: u32, parent: u32, id: u8) -> Option<u8> {
    if parent != 0 {
        let previous = r.u32(parent + DEFINITION);
        if r.u8(previous + 20) == id && r.u8(parent + SUCCESSOR) == 0 {
            return None;
        }
    }
    if r.u32(def + 36) != 0 {
        return None;
    }
    let next = r.u8(def + 21);
    (next != 0 && r.u8(def + 51) & AT_LAST_REPEAT == 0).then_some(next)
}

struct Chain {
    link: u32,
    bank: u32,
    seen: [u32; 8],
}

impl Chain {
    // At most one entry per byte ID, local to this immediate chain.
    // Repeats scheduled for a later tick start with an empty set.
    fn visit(&mut self, id: u8) -> bool {
        let word = &mut self.seen[usize::from(id / 32)];
        let mask = 1u32 << (id % 32);
        if *word & mask != 0 {
            crate::log!(
                "Stopped a zero-delay effect cycle in bank {} at ID {}",
                self.bank,
                id
            );
            return false;
        }
        *word |= mask;
        true
    }
}

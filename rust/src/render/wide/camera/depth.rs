//! Sorting replaces a packet's depth with a link. Preserve corner depths
//! and owner identity for the camera that actually reaches the GPU.
use super::{BASE, MAX_PACKETS, MERGED, Validation};
use crate::{
    actors::{Actor, class, handler},
    catalogue::models::{COMMAND_BYTES, LINKS},
    contacts::Shape,
    effects::{ATTACHMENT, WIDTH},
    records::Records,
    render::packet::{self, BYTES, Packet},
    terrain::{SUPPORT_COUNT, SUPPORT_LIST},
};

use super::super::{FLASHES, Flash, Impacts, Surface};
const OCCLUDERS: usize = 256;
impl Impacts {
    const EMPTY: Self = Self {
        base: 0,
        count: 0,
        flashes: [Flash::EMPTY; FLASHES],
        faces: [Surface::EMPTY; MAX_PACKETS as usize],
    };

    fn index(&self, packet: u32) -> Option<usize> {
        let offset = packet.checked_sub(self.base)?;
        (offset.is_multiple_of(BYTES) && offset / BYTES < MAX_PACKETS)
            .then_some((offset / BYTES) as usize)
    }

    fn flash(&mut self, r: Records<'_>, first: u32, end: u32, instance: u32, depth: i32) {
        if self.count as usize >= FLASHES
            || self.index(first).is_none()
            || end <= first
            || end - self.base > MAX_PACKETS * BYTES
            || !(end - first).is_multiple_of(BYTES)
        {
            return;
        }
        let mut flash = Flash {
            first,
            key: r.u32(first) as i32,
            wedges: (end - first) / BYTES,
            ..Flash::EMPTY
        };
        if instance != 0 && depth > 0 {
            let radius = i32::from(r.u16(instance + WIDTH) as i16);
            let attachment = r.u32(instance + ATTACHMENT);
            if attachment != 0 && radius > 0 {
                flash.attachment = attachment;
                flash.front = depth - radius;
            }
        }
        self.flashes[self.count as usize] = flash;
        self.count += 1;
    }

    fn append(&mut self, from: &Self, dest: u32, source: u32, count: u32) {
        let Some(start) = from.index(source) else {
            return;
        };
        let Some(out) = self.index(dest) else { return };
        let n = count as usize;
        self.faces[out..out + n].copy_from_slice(&from.faces[start..start + n]);
        for flash in &from.flashes[..from.count as usize] {
            if self.count as usize == FLASHES {
                break;
            }
            let offset = flash.first.wrapping_sub(source);
            if offset < count * BYTES && offset / BYTES + flash.wedges <= count {
                self.flashes[self.count as usize] = Flash {
                    first: dest + offset,
                    ..*flash
                };
                self.count += 1;
            }
        }
    }
}

#[derive(Clone, Copy, PartialEq, Eq)]
#[repr(u8)]
pub enum Role {
    Deck = 3,
    Sign = super::super::SIGN,
}

#[derive(Clone, Copy)]
#[repr(C)]
struct Tag {
    depth: [i16; 4],
    height: i32,
    role: u8,
}
#[derive(Clone, Copy)]
#[repr(C)]
struct Face {
    packet: u32,
    tag: Tag,
}
impl Face {
    const EMPTY: Self = Self {
        packet: 0,
        tag: Tag {
            depth: [0; 4],
            height: 0,
            role: 0,
        },
    };
}

#[repr(C)]
pub struct Occluders {
    count: u32,
    faces: [Face; OCCLUDERS],
}
impl Occluders {
    const EMPTY: Self = Self {
        count: 0,
        faces: [Face::EMPTY; OCCLUDERS],
    };
    pub fn iter(&self) -> impl Iterator<Item = (u32, [i16; 4], i32, u8)> + '_ {
        self.faces[..self.count as usize]
            .iter()
            .map(|f| (f.packet, f.tag.depth, f.tag.height, f.tag.role))
    }
    fn append(&mut self, from: &Self, dest: u32, source: u32, count: u32) {
        for (packet, depth, height, role) in from.iter() {
            if self.count as usize == OCCLUDERS {
                break;
            }
            let offset = packet.wrapping_sub(source);
            if offset < count * BYTES && offset.is_multiple_of(BYTES) {
                self.faces[self.count as usize] = Face {
                    packet: dest + offset,
                    tag: Tag {
                        depth,
                        height,
                        role,
                    },
                };
                self.count += 1;
            }
        }
    }

    /// The producer can omit faces. Find the corners it did publish in
    /// the live projection. Coincident points must agree on their depth.
    pub(super) fn tag(
        &mut self,
        r: Records<'_>,
        check: &Validation,
        span: core::ops::Range<u32>,
        points: u32,
        deck: Deck,
    ) {
        let Some(bytes) = span.end.checked_sub(span.start) else {
            return;
        };
        if !bytes.is_multiple_of(BYTES)
            || bytes / BYTES > OCCLUDERS as u32 - self.count
            || !check.valid(r, span.start, bytes)
            || !check.valid(r, points, deck.vertices * 8)
        {
            return;
        }
        'faces: for key in span.step_by(BYTES as usize) {
            let command = r.u8(key + packet::COMMAND);
            let expected = match deck.role {
                Role::Deck => command == 0xa4,
                Role::Sign => matches!(command, 0xc3 | 0xc4),
            };
            if !expected || r.u8(key + packet::FORMAT) != 7 {
                continue;
            }
            let mut depth = [0; 4];
            for i in 0..u32::from(command & 7) {
                let xy = r.u32(Packet(key).xy(i));
                let mut z = 0;
                for k in 0..deck.vertices {
                    let v = points + 8 * k;
                    if r.u32(v) != xy {
                        continue;
                    }
                    let sample = r.u16(v + 4) as i16;
                    if sample <= 0 || (z != 0 && z != sample) {
                        continue 'faces;
                    }
                    z = sample;
                }
                if z == 0 {
                    continue 'faces;
                }
                depth[i as usize] = z;
            }
            self.faces[self.count as usize] = Face {
                packet: key,
                tag: Tag {
                    depth,
                    height: deck.height,
                    role: deck.role as u8,
                },
            };
            self.count += 1;
        }
    }
}

#[derive(Clone, Copy)]
pub struct Deck {
    pub role: Role,
    pub height: i32,
    pub vertices: u32,
}

pub fn unit(actor: Actor, r: Records<'_>) -> bool {
    matches!(
        actor.class(r),
        class::PLAYER
            | class::ANIMATED
            | class::TURRET
            | class::AIRCRAFT
            | class::PLAYER_PROXY
            | class::CARRIER
            | class::SQUAD
            | class::CAPTAIN
    )
}

pub fn role(r: Records<'_>, actor: Actor, check: &Validation) -> Option<Role> {
    match (actor.class(r), actor.handler(r)) {
        (class::MOVING_SUPPORT, handler::MOVING_SUPPORT) => {
            let count = r.u32(SUPPORT_COUNT);
            if count <= 24 && (0..count).any(|i| r.u32(SUPPORT_LIST + 8 * i) == actor.key()) {
                return Some(Role::Deck);
            }
        }
        (class::LINKED_MODEL, handler::LINKED_MODEL) => {
            const PARENT: u32 = 180;
            if check.valid(r, actor.key(), PARENT + 4) && r.u32(actor.key() + PARENT) == 0 {
                return Some(Role::Sign);
            }
        }
        _ => {}
    }
    None
}

/// Linked scenery includes the freestanding purchase sign. Its six
/// quads and one triangle are shared across levels with different art.
pub fn sign(r: Records<'_>, instance: Shape, vertices: u32) -> bool {
    let commands = r.u32(r.u32(instance.key()) + LINKS);
    vertices == 10
        && r.u32(commands) == 7
        && (0..7).all(|i| {
            r.u16(commands + 4 + i * COMMAND_BYTES) == if i == 6 { 0x03c3 } else { 0x04c4 }
        })
}

pub struct Tags {
    stock: Impacts,
    extra: Impacts,
    merged: Impacts,
    pub original: Occluders,
    pub expanded: Occluders,
    combined: Occluders,
    extra_end: usize,
    has_units: bool,
}

impl Tags {
    pub const EMPTY: Self = Self {
        stock: Impacts::EMPTY,
        extra: Impacts::EMPTY,
        merged: Impacts::EMPTY,
        original: Occluders::EMPTY,
        expanded: Occluders::EMPTY,
        combined: Occluders::EMPTY,
        extra_end: 0,
        has_units: false,
    };

    pub fn begin(&mut self, base: u32) {
        self.stock.base = base;
        self.stock.count = 0;
        self.extra.count = 0;
        self.merged.count = 0;
        self.original.count = 0;
        self.expanded.count = 0;
        self.combined.count = 0;
        self.has_units = false;
        self.extra_end = 0;
        if base != 0 {
            self.stock.faces.fill(Surface::EMPTY);
        }
    }
    pub fn active(&self) -> bool {
        self.stock.base != 0
    }
    pub fn expand(&mut self) {
        self.extra.base = BASE;
        self.merged.base = MERGED;
        self.extra.faces.fill(Surface::EMPTY);
    }
    pub fn face(
        &mut self,
        private: bool,
        id: u32,
        unit: bool,
        packet: Packet,
        depths: [i32; 4],
        bias: i32,
    ) {
        if self.stock.base == 0
            || id == 0
            || id > u16::MAX as u32
            || depths.iter().any(|d| *d <= 0 || *d > i16::MAX as i32)
            || !(0..=32767).contains(&bias)
        {
            return;
        }
        let pass = if private {
            &mut self.extra
        } else {
            &mut self.stock
        };
        let Some(index) = pass.index(packet.0) else {
            return;
        };
        pass.faces[index] = Surface {
            model: id as u16,
            depths: depths.map(|d| d as i16),
            bias: bias as i16,
            unit: unit.into(),
            attachment: 0,
        };
        self.has_units |= unit;
        if private {
            self.extra_end = self.extra_end.max(index + 1);
        }
    }
    /// Empty and refused models give their packet slots back to the
    /// next producer, which may have no corner depths of its own.
    pub fn truncate(&mut self, keep: u32) {
        if (keep as usize) < self.extra_end {
            self.extra.faces[keep as usize..self.extra_end].fill(Surface::EMPTY);
            self.extra_end = keep as usize;
        }
    }
    pub fn fragment(&mut self, packet: u32, link: u32, depths: &[i16]) {
        if self.stock.base == 0
            || link == 0
            || !matches!(depths.len(), 3 | 4)
            || depths.iter().any(|d| *d <= 0)
        {
            return;
        }
        let Some(index) = self.stock.index(packet) else {
            return;
        };
        let mut piece = Surface {
            attachment: link,
            ..Surface::EMPTY
        };
        piece.depths[..depths.len()].copy_from_slice(depths);
        self.stock.faces[index] = piece;
    }
    pub fn flash(
        &mut self,
        r: Records<'_>,
        private: bool,
        first: u32,
        end: u32,
        instance: u32,
        depth: i32,
    ) {
        if self.stock.base == 0 {
            return;
        }
        let pass = if private {
            &mut self.extra
        } else {
            &mut self.stock
        };
        pass.flash(r, first, end, instance, depth)
    }
    pub fn reset_merge(&mut self) {
        self.merged.count = 0;
    }
    pub fn merge(&mut self, private: bool, dest: u32, source: u32, count: u32) {
        if self.stock.base != 0
            && (self.stock.count != 0 || self.extra.count != 0 || self.has_units)
        {
            self.merged.append(
                if private { &self.extra } else { &self.stock },
                dest,
                source,
                count,
            );
        }
        self.combined.append(
            if private {
                &self.expanded
            } else {
                &self.original
            },
            dest,
            source,
            count,
        );
    }
    pub fn impacts(&self, expanded: bool) -> Option<&Impacts> {
        let pass = if expanded { &self.merged } else { &self.stock };
        (pass.count != 0 || self.has_units).then_some(pass)
    }
    pub fn occluders(&self, expanded: bool) -> &Occluders {
        if expanded {
            &self.combined
        } else {
            &self.original
        }
    }
}
const _: () = {
    assert!(size_of::<Surface>() == 20 && size_of::<Flash>() == 20 && align_of::<Impacts>() == 4);
    assert!(size_of::<Impacts>() == 8 + FLASHES * 20 + MAX_PACKETS as usize * 20);
    assert!(size_of::<Face>() == 20 && size_of::<Occluders>() == 4 + OCCLUDERS * 20);
};

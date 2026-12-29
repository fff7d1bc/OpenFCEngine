//! The reader lends one completed block at a time. Headers may run
//! mission scripts, and a descriptor can span several blocks or visits.
//! Publish completed resources only after the final submit-only poll.
use super::descriptors::TAG;
use crate::{
    pool::{self, Route},
    records::Records,
};

const CONSUMED: u32 = 8;
const PAYLOAD: u32 = 16;
const BLOCK_BYTES: u32 = 0x6000;
const MUSIC_HEADER: u32 = 28;
const CLASS: u32 = 20;
const LENGTH: u32 = 32;
const DESCRIPTOR: u32 = 48;
const PROGRAMS: u32 = 56;
const VOICE: u32 = 5;
const PORTRAIT: u32 = 6;
const FILL: u32 = u32::from_be_bytes(*b"FILL");
const CTRL: u32 = u32::from_be_bytes(*b"CTRL");
const MSIC: u32 = u32::from_be_bytes(*b"MSIC");
const SHOC: u32 = u32::from_be_bytes(*b"SHOC");
const SHDR: u32 = u32::from_be_bytes(*b"SHDR");
const SDAT: u32 = u32::from_be_bytes(*b"SDAT");
pub const CSAC: u32 = u32::from_be_bytes(*b"Csac");
pub const CBMP: u32 = u32::from_be_bytes(*b"Cbmp");
pub const CPYR: u32 = u32::from_be_bytes(*b"Cpyr");
pub const CACT: u32 = u32::from_be_bytes(*b"Cact");

#[repr(C)]
#[derive(Clone, Copy)]
pub struct Block {
    pub id: u32,
    pub nodes: u32,
}

pub trait Reader {
    /// Zero starts a delivery visit. Nonzero returns the consumed block
    /// and submits further work without delivering another batch.
    fn block(&self, previous: u32) -> Block;
    fn packet(&self, block: u32, packet: u32);
    fn media(&self, kind: u32) -> u32;
    fn finish(&self, resource: u32, kind: u32);
    fn program(&self, r: Records<'_>, key: u32) -> u32;
    fn allocate(&self, bytes: u32, route: Route) -> u32;
}

// These eight-byte records are leased until the whole batch has run.
// In particular they are unavailable to scripts within subsequent headers.
#[derive(Default)]
struct Completed {
    first: u32,
    last: u32,
}

impl Completed {
    fn push(&mut self, r: Records<'_>, nodes: u32, resource: u32) {
        let node = pool::take(r, nodes);
        if node == 0 {
            return;
        }
        r.set_u32(node, 0);
        r.set_u32(node + 4, resource);
        if self.first == 0 {
            self.first = node;
        } else {
            r.set_u32(self.last, node);
        }
        self.last = node;
    }

    fn drain(mut self, r: Records<'_>, nodes: u32, mut append: impl FnMut(u32)) {
        while self.first != 0 {
            let node = self.first;
            self.first = r.u32(node);
            let item = r.u32(node + 4);
            pool::give_back(r, nodes, node);
            append(item);
        }
    }
}

pub struct Cursor {
    current: u32,
    filled: u32,
}

impl Cursor {
    pub const fn empty() -> Self {
        Self {
            current: 0,
            filled: 0,
        }
    }

    pub fn poll(&mut self, r: Records<'_>, reader: &impl Reader, append: impl FnMut(u32)) {
        let mut block = reader.block(0);
        if block.id == 0 {
            return;
        }
        let nodes = block.nodes;
        let mut completed = Completed::default();
        while block.id != 0 {
            self.parse(r, reader, block, &mut completed);
            block = reader.block(block.id);
        }
        completed.drain(r, nodes, append);
    }

    fn parse(
        &mut self,
        r: Records<'_>,
        reader: &impl Reader,
        block: Block,
        completed: &mut Completed,
    ) {
        let offset = block.id + CONSUMED;
        while let Some(remaining) = BLOCK_BYTES.checked_sub(r.u32(offset)) {
            if remaining < 8 {
                break;
            }
            let packet = block.id + PAYLOAD + r.u32(offset);
            let size = r.u32(packet + 4);
            if !(8..=remaining).contains(&size) {
                break;
            }
            match r.u32(packet) {
                FILL => {
                    r.set_u32(offset, BLOCK_BYTES);
                    break;
                }
                CTRL => reader.packet(block.id, packet),
                MSIC if size >= MUSIC_HEADER => reader.packet(block.id, packet),
                SHOC if size >= 20 => match r.u32(packet + 16) {
                    SHDR if size >= PROGRAMS => self.header(r, reader, packet),
                    SDAT => self.data(r, reader, packet + 20, size - 20, block.nodes, completed),
                    _ => {}
                },
                _ => {}
            }
            // Script and media callbacks may have changed the block.
            r.set_u32(offset, r.u32(offset).wrapping_add(size));
        }
    }

    fn header(&mut self, r: Records<'_>, reader: &impl Reader, source: u32) {
        let extra = if r.u32(source + TAG) == CSAC {
            // Actor templates retain both programs inline, padded together.
            let bytes = r.u32(source + 48).wrapping_add(r.u32(source + 52));
            (bytes.wrapping_add(3) & !3).wrapping_add(8)
        } else {
            let condition = source + PROGRAMS;
            let prepare = condition.wrapping_add(r.u32(source + 48));
            if reader.program(r, condition) as u8 == 0 {
                return;
            }
            reader.program(r, prepare);
            0
        };
        let class = source + CLASS;
        match r.u32(source + TAG) {
            CBMP | CPYR => r.set_u32(class, 1),
            CACT => r.set_u32(class, 3),
            _ => {}
        }
        let kind = r.u32(class);
        let prefix = DESCRIPTOR.wrapping_add(extra);
        let resource = if let Some(route) = Route::from_code(kind) {
            self.current = reader.allocate(r.u32(source + LENGTH).wrapping_add(prefix), route);
            self.current
        } else if matches!(kind, VOICE | PORTRAIT) {
            self.current = reader.media(kind);
            self.current
        } else {
            // Other classes rewrite the header in place, keeping the
            // previous destination selected for the next data packet.
            source
        };
        self.filled = 0;
        r.copy(class, resource + CLASS, prefix.wrapping_sub(CLASS) as usize);
        r.set_u32(resource, resource.wrapping_add(prefix));
        r.clear(resource + 4, 16);
    }

    fn data(
        &mut self,
        r: Records<'_>,
        reader: &impl Reader,
        source: u32,
        bytes: u32,
        nodes: u32,
        completed: &mut Completed,
    ) {
        let item = self.current;
        if item == 0 {
            return;
        }
        let target = r.u32(item).wrapping_add(self.filled);
        r.copy(source, target, bytes as usize);
        self.filled = self.filled.wrapping_add(bytes);
        if self.filled != r.u32(item + LENGTH) {
            return;
        }
        let kind = r.u32(item + CLASS);
        if kind <= 3 {
            completed.push(r, nodes, item);
        } else {
            reader.finish(item, kind);
        }
        self.current = 0;
    }
}

#[cfg(test)]
mod tests;

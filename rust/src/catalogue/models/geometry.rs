//! FRD3 maps each frame to an indexed geometry block. Four lookup
//! banks share the terrain scratch buffer. Only entries seen in this
//! model may be followed, even if a previous model left a valid pointer.
use super::{Error, Span};
use crate::records::Records;

pub const BANKS: [u32; 4] = [0x4a0574, 0x4a059c, 0x4a0594, 0x4a058c];
const SLOTS: usize = 256;
pub const BANK_BYTES: u32 = 4 * SLOTS as u32;

#[derive(Clone, Copy, PartialEq, Eq)]
enum Bank {
    Vertices,
    Normals,
    Radii,
    References,
}

impl Bank {
    fn geometry(tag: u32) -> Option<Self> {
        match &tag.to_le_bytes() {
            b"LVD4" => Some(Self::Vertices),
            b"LND4" => Some(Self::Normals),
            b"LRD3" => Some(Self::Radii),
            _ => None,
        }
    }

    fn key(self, r: Records<'_>) -> u32 {
        r.u32(BANKS[self as usize])
    }

    fn bit(self) -> u8 {
        1 << (self as u8)
    }
}

pub(super) struct Tables([u8; SLOTS]);

impl Tables {
    pub fn new() -> Self {
        Self([0; SLOTS])
    }

    pub fn remember(&mut self, r: Records<'_>, chunk: Span) -> Result<(), Error> {
        let (bank, prefix, stride) = if chunk.tag == u32::from_le_bytes(*b"FRD3") {
            (Bank::References, 20, 4)
        } else if let Some(bank) = Bank::geometry(chunk.tag) {
            (bank, 16, if bank == Bank::Radii { 2 } else { 8 })
        } else {
            // Unknown chunks advance by their declared span.
            return Ok(());
        };
        let index = r.u32(chunk.key + 8);
        let mask = self.0.get_mut(index as usize).ok_or(Error::Bank)?;
        if chunk.span < prefix || r.u32(chunk.key + prefix - 4) > (chunk.span - prefix) / stride {
            return Err(if bank == Bank::References {
                Error::References
            } else {
                Error::Geometry
            });
        }
        let table = bank.key(r);
        if !r.readable(table, BANK_BYTES as usize) {
            return Err(Error::Storage);
        }
        r.set_u32(table + 4 * index, chunk.key + 12);
        *mask |= bank.bit();
        Ok(())
    }

    fn locate(&self, r: Records<'_>, bank: Bank, index: u32) -> Result<u32, Error> {
        let seen = self.0.get(index as usize).ok_or(Error::Table)?;
        if seen & bank.bit() == 0 {
            return Err(Error::Table);
        }
        Ok(r.u32(bank.key(r) + 4 * index))
    }

    pub fn bind(&self, r: Records<'_>, field: u32, frames: u32, radii: bool) -> Result<(), Error> {
        let table = self.locate(r, Bank::References, r.u32(field))?;
        let source = Bank::geometry(r.u32(table)).ok_or(Error::Table)?;
        let count = r.u32(table + 4);
        // A radius block may contain only one halfword per sample.
        // It cannot supply the eight-byte records used by mesh vectors.
        if (!radii && source == Bank::Radii) || count < frames {
            return Err(Error::Table);
        }
        for i in 0..count {
            let frame = table + 8 + 4 * i;
            let block = self.locate(r, source, r.u32(frame))?;
            r.set_u32(frame, block);
        }
        // The live model retains the count followed by relocated pointers.
        r.set_u32(field, table + 4);
        Ok(())
    }
}

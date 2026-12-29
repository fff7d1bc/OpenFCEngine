//! A section contains cell geometry, optional animation lists and a
//! light-grid selector. Publish new links only after every chunk succeeds.
use super::{SECTION_COUNT, SECTION_HEADER, SECTIONS, level::LIGHT_COUNT, lighting};
use crate::{
    actors::grid,
    catalogue::{
        chunks::{Chunks, Span},
        descriptors, materials,
    },
    records::Records,
};
use core::ops::Range;

pub(super) const LIGHT_SLOT: u32 = 879;
pub(crate) const ROW_COUNT: u32 = 970;
pub(super) const LIGHT_GRIDS: u32 = 0x50dc64;
pub(super) const CAPACITY: usize = ((grid::FIELDS - LIGHT_GRIDS) / 4) as usize;

#[derive(Debug, PartialEq, Eq)]
pub enum Error {
    Directory,
    Data,
    Grids,
    Header,
    Length,
    Cells,
    Animations,
    Light,
    Missing,
}

struct Section {
    key: u32,
    cells: Range<u32>,
}

impl Section {
    fn bind(r: Records<'_>, chunk: Span) -> Result<Self, Error> {
        if chunk.span < SECTION_HEADER {
            return Err(Error::Cells);
        }
        let key = chunk.key;
        let rows = r.u16(key + ROW_COUNT) as i16;
        let words = r.u16(key + 10) as i16;
        if rows < 0 || words < 0 {
            return Err(Error::Cells);
        }
        // Capture all lengths before the three pointers replace the header.
        let first = SECTION_HEADER + 4 * rows as u32;
        let second = first + 2 * words as u32;
        let third = second + 2 * u32::from(r.u16(key + 8));
        if third > chunk.span {
            return Err(Error::Cells);
        }
        r.set_u32(key + 8, key + first);
        r.set_u32(key, key + second);
        r.set_u32(key + 4, key + third);
        r.set_u8(key + LIGHT_SLOT, u8::MAX);
        Ok(Self {
            key,
            cells: key + first..key + chunk.span,
        })
    }
}

struct Lights {
    keys: [u32; CAPACITY],
    count: usize,
    dynamic: bool,
}

impl Lights {
    fn read(r: Records<'_>) -> Result<Self, Error> {
        let count = usize::from(r.u8(LIGHT_COUNT));
        let mut keys = [0; CAPACITY];
        for (i, slot) in keys
            .get_mut(..count)
            .ok_or(Error::Grids)?
            .iter_mut()
            .enumerate()
        {
            *slot = r.u32(LIGHT_GRIDS + 4 * i as u32);
        }
        Ok(Self {
            keys,
            count,
            dynamic: false,
        })
    }

    fn slot(&mut self, mut key: u32) -> Result<u8, Error> {
        if key >> 28 == 1 {
            self.dynamic = true;
            key &= 0xffff_ff03;
        }
        // Duplicate light grids are legal. The last matching slot wins.
        if let Some(slot) = self.keys[..self.count].iter().rposition(|&x| x == key) {
            return Ok(slot as u8);
        }
        let slot = self.count;
        *self.keys.get_mut(slot).ok_or(Error::Light)? = key;
        self.count += 1;
        Ok(slot as u8)
    }

    fn publish(self, r: Records<'_>) {
        let existing = usize::from(r.u8(LIGHT_COUNT));
        for (i, key) in self.keys[..self.count].iter().enumerate().skip(existing) {
            r.set_u32(LIGHT_GRIDS + 4 * i as u32, *key);
        }
        r.set_u8(LIGHT_COUNT, self.count as u8);
        if self.dynamic {
            r.set_u8(lighting::DYNAMIC, 1);
        }
    }
}

pub fn install(r: Records<'_>, item: u32) -> Result<(), Error> {
    let directory = r.u32(SECTIONS);
    let id = r.u32(item + descriptors::ID);
    if id >= SECTION_COUNT || !r.readable(directory, 4 * SECTION_COUNT as usize) {
        return Err(Error::Directory);
    }
    let (base, bytes) = descriptors::data(r, item, 1).ok_or(Error::Data)?;
    let mut chunks = Chunks::new(r, base, bytes).map_err(|_| Error::Data)?;
    let mut lights = Lights::read(r)?;
    let mut current = None;
    let mut animations = r.u32(materials::TERRAIN);
    while let Some(chunk) = chunks.next_span().map_err(|_| {
        if chunks.remaining() < 8 {
            Error::Header
        } else {
            Error::Length
        }
    })? {
        match &chunk.tag.to_be_bytes() {
            b"Sect" => current = Some(Section::bind(r, chunk)?),
            b"ScTA" => {
                let section = current.as_ref().ok_or(Error::Animations)?;
                materials::bind(r, &chunk, section.cells.clone()).ok_or(Error::Animations)?;
                r.set_u32(chunk.key, animations);
                animations = chunk.key;
            }
            b"SLFX" => {
                let section = current.as_ref().ok_or(Error::Light)?;
                if chunk.span < 12 {
                    return Err(Error::Light);
                }
                r.set_u8(section.key + LIGHT_SLOT, lights.slot(r.u32(chunk.key + 8))?);
            }
            _ => {}
        }
    }
    let section = current.ok_or(Error::Missing)?;
    r.set_u32(directory + 4 * id, section.key);
    r.set_u32(materials::TERRAIN, animations);
    lights.publish(r);
    descriptors::add(r, item);
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    const ITEM: u32 = 0x4a5000;
    const BASE: u32 = ITEM + 64;
    const DIRECTORY: u32 = BASE + 4096;

    fn start(r: Records<'_>, bytes: u32) {
        r.set_u32(SECTIONS, DIRECTORY);
        r.set_u32(ITEM, BASE);
        r.set_u32(ITEM + 32, bytes);
    }
    fn tag(r: Records<'_>, key: u32, kind: [u8; 4], bytes: u32) {
        r.set_u32(key, u32::from_be_bytes(kind));
        r.set_u32(key + 4, bytes);
    }

    #[test]
    fn short_chunks_and_negative_counts_leave_the_directory_alone() {
        fixture(0x4a0000, 0x80000, |r| {
            for length in 0..SECTION_HEADER {
                start(r, length);
                tag(r, BASE, *b"Sect", length);
                let error = match length {
                    0 => Error::Data,
                    1..8 => Error::Header,
                    _ => Error::Cells,
                };
                assert_eq!(install(r, ITEM), Err(error));
            }
            start(r, SECTION_HEADER);
            for (offset, value) in [(ROW_COUNT, -1), (10, -1), (8, 1), (ROW_COUNT, 1)] {
                tag(r, BASE, *b"Sect", SECTION_HEADER);
                r.set_u16(BASE + offset, value as u16);
                assert_eq!(install(r, ITEM), Err(Error::Cells));
                r.set_u16(BASE + offset, 0);
            }
            assert_eq!(r.u32(DIRECTORY), 0);
        });
    }

    #[test]
    fn lights_require_a_preceding_section_and_fit_exactly_seven_slots() {
        fixture(0x4a0000, 0x80000, |r| {
            start(r, 12);
            tag(r, BASE, *b"SLFX", 12);
            assert_eq!(install(r, ITEM), Err(Error::Light));
            start(r, SECTION_HEADER + 12);
            r.set_u8(LIGHT_COUNT, 7);
            let light = BASE + SECTION_HEADER;
            tag(r, light, *b"SLFX", 12);
            r.set_u32(light + 8, 0x10000103);
            tag(r, BASE, *b"Sect", SECTION_HEADER);
            assert_eq!(install(r, ITEM), Err(Error::Light));
            assert_eq!(r.u8(lighting::DYNAMIC), 0);
            assert_eq!(r.u32(DIRECTORY), 0);

            r.set_u8(LIGHT_COUNT, 6);
            // Relocation consumed the rejected header. Supply fresh file bytes.
            r.set_u32(BASE + 8, 0);
            tag(r, BASE, *b"Sect", SECTION_HEADER);
            install(r, ITEM).unwrap();
            assert_eq!(r.u8(LIGHT_COUNT), 7);
            assert_eq!(r.u8(BASE + LIGHT_SLOT), 6);
            assert_eq!(r.u32(LIGHT_GRIDS + 24), 0x10000103);
            assert_eq!(r.u8(lighting::DYNAMIC), 1);
        });
    }

    #[test]
    fn animation_binds_to_the_latest_section_even_across_unknown_chunks() {
        fixture(0x4a0000, 0x80000, |r| {
            let second = BASE + SECTION_HEADER + 8;
            let list = second + SECTION_HEADER + 6;
            start(r, list - BASE + 34);
            tag(r, BASE, *b"Sect", SECTION_HEADER);
            tag(r, BASE + SECTION_HEADER, *b"????", 8);
            tag(r, second, *b"Sect", SECTION_HEADER + 6);
            tag(r, list, *b"ScTA", 34);
            r.set_u32(list + 8, 1);
            r.set_u8(list + 12, 1);
            install(r, ITEM).unwrap();
            assert_eq!(r.u32(DIRECTORY), second);
            assert_eq!(r.u32(list + 24), second + SECTION_HEADER);
            assert_eq!(r.u32(materials::TERRAIN), list);
        });
    }
}

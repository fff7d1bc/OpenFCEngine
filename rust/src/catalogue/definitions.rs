//! Cact instances and Csac templates share their definition and reference
//! chunks. The first word of each is the resource ID. Resolution replaces
//! that word in aRSL with the number of tag/key pairs.

use super::{
    chunks::{Chunks, HEADER},
    descriptors,
};
use crate::records::Records;

const DEFINITION: u32 = u32::from_be_bytes(*b"tACT");
const REFERENCES: u32 = u32::from_be_bytes(*b"aRSL");
const ORDER: u32 = u32::from_be_bytes(*b"tSAC");
const PAIR: u32 = 8;

#[derive(Default)]
#[repr(C)]
pub struct ActorResource {
    pub item: u32,
    pub definition: u32,
    pub bytes: u32,
    pub references: u32,
    pub count: u32,
    pub order: u32,
    pub bank: u32,
}

impl ActorResource {
    pub fn read(r: Records<'_>, item: u32) -> Option<Self> {
        let mut chunks = Chunks::new(r, r.u32(item), r.u32(item + 32)).ok()?;
        let id = r.u32(item + descriptors::ID);
        let mut actor = Self {
            item,
            ..Self::default()
        };
        while let Some(chunk) = chunks.next().ok()? {
            if chunk.id != id {
                continue;
            }
            match chunk.tag {
                DEFINITION => {
                    // Every definition needs at least the class byte.
                    if actor.definition != 0 || chunk.span == HEADER {
                        return None;
                    }
                    actor.definition = chunk.key + 8;
                    actor.bytes = chunk.span - 8;
                }
                REFERENCES => {
                    let bytes = chunk.span - HEADER;
                    if actor.references != 0 || !bytes.is_multiple_of(PAIR) {
                        return None;
                    }
                    actor.references = chunk.key + 8;
                    actor.count = bytes / PAIR;
                }
                ORDER => {
                    // The last sixteen bytes hold a complete construction request.
                    if actor.order != 0 || chunk.span < 48 {
                        return None;
                    }
                    actor.order = chunk.key;
                }
                _ => {}
            }
        }
        (actor.definition != 0).then_some(actor)
    }

    pub fn resolve(&self, r: Records<'_>) -> u32 {
        let table = self.references;
        r.set_u32(table, self.count);
        for index in 0..self.count {
            let pair = table + 4 + PAIR * index;
            let id = r.u32(pair + 4);
            if id != 0 {
                r.set_u32(pair + 4, descriptors::find(r, r.u32(pair), id));
            }
        }
        table
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn unrelated_ids_and_unknown_chunks_survive_but_duplicate_definitions_fail() {
        let item = 0x10000;
        let base = item + 48;
        fixture(item, 512, |r| {
            r.set_u32(item, base);
            r.set_u32(item + 32, 3 * 13);
            for (index, tag) in [DEFINITION, 99, DEFINITION].into_iter().enumerate() {
                let key = base + 13 * index as u32;
                r.set_u32(key, tag);
                r.set_u32(key + 4, 13);
            }
            assert!(ActorResource::read(r, item).is_none());
            r.set_u32(base + 8, 1);
            let record = ActorResource::read(r, item).unwrap();
            assert_eq!(record.definition, base + 26 + 8);
            assert_eq!(record.bytes, 5);
            // A partial reference pair is never an empty reference list.
            r.set_u32(base + 13, REFERENCES);
            assert!(ActorResource::read(r, item).is_none());
        });
    }
}

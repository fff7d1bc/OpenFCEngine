//! Route graphs are converted in place. Script flags and vehicle motion
//! both use the same node keys after registration.

use super::{chunks::HEADER, descriptors};
use crate::{geometry::Vec3, records::Records, terrain};

const TABLE: u32 = 0x4a2b60;
pub(crate) const COUNT: u32 = 0x4a2be0;
const CAPACITY: u32 = (COUNT - TABLE) / 4;
const HEAD: u32 = 4;
const NODE_BYTES: u32 = 12;
pub const CLOSED: u8 = 2;
pub const TAIL: u32 = 4;
pub const POINT: u32 = 6;

#[derive(Clone, Copy)]
pub struct Graph(pub u32);

impl Graph {
    pub fn node(self, index: i32) -> u32 {
        // A missing start or exit still gets a pose from the graph header.
        (self.0 + HEAD).wrapping_add_signed(index * NODE_BYTES as i32)
    }

    pub fn count(self, r: Records<'_>) -> i32 {
        i32::from(r.u16(self.0 + 2) as i16)
    }
}

pub fn load(r: Records<'_>, entry: u32, ranked: impl Fn(Records<'_>, Vec3, i32) -> i32) -> bool {
    let Some((base, bytes)) = descriptors::data(r, entry, HEADER + HEAD) else {
        return false;
    };
    let slot = r.u32(COUNT);
    let graph = Graph(base + HEADER);
    let count = graph.count(r);
    // The following word in the directory is the count itself. A signed
    // nonpositive count still publishes a graph and resolves no nodes.
    if slot >= CAPACITY || count > ((bytes - HEADER - HEAD) / NODE_BYTES) as i32 {
        return false;
    }
    descriptors::publish(r, entry);
    r.set_u32(TABLE + 4 * slot, graph.0);
    r.set_u32(COUNT, slot + 1);
    for index in 0..count {
        let node = graph.node(index);
        let point = node + POINT;
        // The file stores Z, X and a height selector in the same three
        // halfwords that will hold X, Y, Z in graph units.
        let [z, x, raw] = [0, 2, 4].map(|offset| i32::from(r.u16(point + offset) as i16));
        let layer = raw & 15;
        let y = if layer == 5 {
            raw << 4
        } else {
            ranked(r, [x << 8, 0, z << 8], terrain::layer_rank(layer))
        };
        r.set_u16(point, x as u16);
        r.set_u16(point + 2, (y.wrapping_add(127) >> 8) as u16);
        r.set_u16(point + 4, z as u16);
        r.set_u8(node + TAIL, r.u8(node + TAIL) & 0xf0);
    }
    true
}

pub fn set_closed(r: Records<'_>, slot: u32, command: u32, index: u32) {
    if command > 1 || slot >= CAPACITY || slot >= r.u32(COUNT) {
        return;
    }
    let graph = Graph(r.u32(TABLE + 4 * slot));
    if index >= graph.count(r).max(0) as u32 {
        return;
    }
    let links = graph.node(index as i32);
    let flags = r.u8(links);
    r.set_u8(
        links,
        if command == 0 {
            flags & !CLOSED
        } else {
            flags | CLOSED
        },
    );
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn publish_before_floor_lookup_and_preserve_links_changed_by_the_caller() {
        fixture(0x4a0000, 0x10000, |r| {
            let entry = 0x4a0000;
            let base = entry + 48;
            let graph = Graph(base + HEADER);
            let node = graph.node(0);
            r.set_u32(entry, base);
            r.set_u32(entry + 32, 28);
            r.set_u16(graph.0 + 2, 1);
            r.set_u16(node + POINT + 4, 3);
            r.set_u8(node + TAIL, 0x3f);
            assert!(load(r, entry, |r, point, rank| {
                assert_eq!((point, rank), ([0; 3], 1));
                assert_eq!(r.u32(TABLE), graph.0);
                assert_eq!(r.u32(COUNT), 1);
                set_closed(r, 0, 1, 0);
                r.set_u8(node + TAIL, 0x9a);
                i32::MAX
            }));
            assert_eq!(r.u8(node), CLOSED);
            assert_eq!(r.u8(node + TAIL), 0x90);
            assert_eq!(r.u16(node + POINT + 2), 0);
            set_closed(r, 0, 1, 1);
            assert_eq!(r.u8(graph.node(1)), 0);
        });
    }
}

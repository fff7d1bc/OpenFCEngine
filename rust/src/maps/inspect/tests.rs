use super::*;
use std::io::{Cursor, Read, Seek};
struct File(Cursor<Vec<u8>>);
impl Input for File {
    fn read(&mut self, bytes: &mut [u8]) -> bool {
        self.0.read_exact(bytes).is_ok()
    }
    fn length(&mut self) -> Option<i64> {
        Some(self.0.get_ref().len() as i64)
    }
    fn rewind(&mut self) -> bool {
        self.0.rewind().is_ok()
    }
}
fn put(row: &mut [u8], at: usize, value: u32) {
    row[at..at + 4].copy_from_slice(&value.to_le_bytes());
}
fn tagged(row: &mut [u8], tag: &[u8; 4], size: u32) {
    put(row, 0, u32::from_be_bytes(*tag));
    put(row, 4, size);
}
// Every split leaves the team byte in a second block.
fn split(at: usize, id: u32) -> File {
    let mut data = vec![0; 2 * BLOCK];
    tagged(&mut data, b"CTRL", 24);
    put(&mut data, 20, (BLOCK * 2) as u32);
    let pos = BLOCK - at - 20 - 56;
    tagged(&mut data[24..], b"FILL", (pos - 24) as u32);
    let def = &mut data[pos..];
    tagged(def, b"SHOC", 56);
    put(def, 16, u32::from_be_bytes(*b"SHDR"));
    put(def, 24, u32::from_be_bytes(*b"Cact"));
    put(def, 28, 2);
    put(def, 32, 37);
    let mut bytes = [0; 37];
    tagged(&mut bytes, b"tACT", 37);
    put(&mut bytes, 8, id);
    put(&mut bytes, 12, 1);
    bytes[36] = 1;
    for (p, body) in [(pos + 56, &bytes[..at]), (BLOCK, &bytes[at..])] {
        let row = &mut data[p..];
        tagged(row, b"SHOC", (20 + body.len()) as u32);
        put(row, 16, u32::from_be_bytes(*b"SDAT"));
        row[20..20 + body.len()].copy_from_slice(body);
    }
    let fill = BLOCK + 57 - at;
    tagged(&mut data[fill..], b"FILL", (2 * BLOCK - fill) as u32);
    File(Cursor::new(data))
}

#[test]
fn actor_identity_and_category_survive_every_packet_split() {
    for at in 0..37 {
        let mut file = split(at, 2);
        let mut found = Vec::new();
        actors(&mut file, |template, id, class| {
            found.push((template, id, class));
            true
        })
        .unwrap();
        assert_eq!(found, [(false, 2, 1)]);
        assert_eq!(file.0.position(), 0);
        assert_eq!(assault(&mut file), Err(c"PA REQUIRES TWO OPPOSING STARTS."));
        assert_eq!(
            actors(&mut split(at, 3), |_, _, _| panic!()),
            Err(c"ZERO OR MISMATCHED ACTOR ID.")
        );
    }
}
#[test]
fn sizes_cannot_wrap_to_a_short_header() {
    let mut file = split(5, 2);
    let bytes = file.0.get_mut();
    let pos = BLOCK - 5 - 20 - 56;
    put(bytes, pos + 48, u32::MAX);
    put(bytes, pos + 52, 1);
    assert_eq!(assault(&mut file), Err(c"INVALID RESOURCE HEADER."));
    let mut file = split(2, 2);
    let bytes = file.0.get_mut();
    put(bytes, 12, u32::MAX);
    put(bytes, 16, 1);
    assert_eq!(assault(&mut file), Err(c"INCOMPLETE PC MISSION FILE."));
}

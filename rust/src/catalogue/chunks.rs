//! Tagged records in a descriptor's byte range. A span includes its tag
//! and size. Most records have a third header word for the ID. Terrain
//! also accepts eight-byte chunks. Neither form requires aligned fields.

use crate::records::Records;

pub const HEADER: u32 = 12;

pub struct Span {
    pub key: u32,
    pub span: u32,
    pub tag: u32,
}

pub struct Chunk {
    pub key: u32,
    pub span: u32,
    pub tag: u32,
    pub id: u32,
}

pub struct Chunks<'a> {
    records: Records<'a>,
    cursor: u32,
    end: u32,
}

#[derive(Debug)]
pub struct Malformed;

impl<'a> Chunks<'a> {
    pub fn new(records: Records<'a>, base: u32, bytes: u32) -> Result<Self, Malformed> {
        let end = base.checked_add(bytes).ok_or(Malformed)?;
        if bytes != 0 && !records.readable(base, bytes as usize) {
            return Err(Malformed);
        }
        Ok(Self {
            records,
            cursor: base,
            end,
        })
    }

    pub fn remaining(&self) -> u32 {
        self.end - self.cursor
    }

    pub fn next_span(&mut self) -> Result<Option<Span>, Malformed> {
        let key = self.cursor;
        let remaining = self.remaining();
        if remaining == 0 {
            return Ok(None);
        }
        if remaining < 8 {
            return Err(Malformed);
        }
        let span = self.records.u32(key + 4);
        if !(8..=remaining).contains(&span) {
            return Err(Malformed);
        }
        self.cursor += span;
        Ok(Some(Span {
            key,
            span,
            tag: self.records.u32(key),
        }))
    }

    pub fn next(&mut self) -> Result<Option<Chunk>, Malformed> {
        let Some(Span { key, span, tag }) = self.next_span()? else {
            return Ok(None);
        };
        if span < HEADER {
            return Err(Malformed);
        }
        Ok(Some(Chunk {
            key,
            span,
            tag,
            id: self.records.u32(key + 8),
        }))
    }
}

/// A miss has two distinct results in the mission loader. Header lookup
/// returns the last visited record. Body lookup skips another header at
/// the end cursor. These are legacy addresses, not proof of a match.
fn search(
    r: Records<'_>,
    base: u32,
    bytes: u32,
    tag: u32,
    id: u32,
) -> Result<(u32, u32), Malformed> {
    let mut chunks = Chunks::new(r, base, bytes)?;
    let mut last = 0;
    let mut cursor = base;
    while let Some(chunk) = chunks.next()? {
        last = chunk.key;
        if chunk.id == id && chunk.tag == tag {
            break;
        }
        cursor += chunk.span;
    }
    Ok((last, cursor))
}

pub fn header(r: Records<'_>, base: u32, bytes: u32, tag: u32, id: u32) -> u32 {
    search(r, base, bytes, tag, id).map_or(0, |(last, _)| last)
}

pub fn body(r: Records<'_>, base: u32, bytes: u32, tag: u32, id: u32) -> u32 {
    if id == 0 {
        return 0;
    }
    search(r, base, bytes, tag, id).map_or(0, |(_, cursor)| cursor.wrapping_add(HEADER))
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn only_a_complete_header_and_its_declared_span_can_match() {
        let key = 0x1_fffb;
        fixture(0x1_0000, 0x1_0020, |r| {
            r.set_u32(key, 9);
            r.set_u32(key + 8, 41);
            for span in (0..=32).chain([u32::MAX]) {
                r.set_u32(key + 4, span);
                for bytes in 0..=32 {
                    let valid = (HEADER..=bytes).contains(&span);
                    assert_eq!(header(r, key, bytes, 9, 41) == key, valid);
                }
            }
            assert_eq!(header(r, key, 38, 9, 41), 0);
            assert_eq!(header(r, u32::MAX - 4, 12, 9, 41), 0);
            assert_eq!(body(r, key, 0, 9, 41), key + HEADER);
        });
    }
}

//! A saved replay is a new v1 stream. Preserve fields byte for byte,
//! inserting notes at the original command boundaries. The same encoder
//! gives live and edited files the same row and size limits.
use super::{LINE, MARKS, MAX_FILE, Mark, v1};
use crate::file_crc::crc32;
use core::fmt::{self, Write};

pub struct Line {
    buf: [u8; LINE],
    len: usize,
}

impl Line {
    fn new() -> Self {
        Self {
            buf: [0; LINE],
            len: 9,
        }
    }

    fn finish(&mut self) -> &[u8] {
        let crc = crc32(&self.buf[9..self.len]);
        for (i, c) in self.buf[..8].iter_mut().enumerate() {
            *c = b"0123456789abcdef"[((crc >> (28 - 4 * i)) & 15) as usize];
        }
        self.buf[8] = b' ';
        self.buf[self.len] = b'\n';
        &self.buf[..=self.len]
    }
}
impl Write for Line {
    fn write_str(&mut self, s: &str) -> fmt::Result {
        let end = self.len + s.len();
        if end + 2 > LINE {
            return Err(fmt::Error);
        }
        self.buf[self.len..end].copy_from_slice(s.as_bytes());
        self.len = end;
        Ok(())
    }
}

#[derive(Default)]
pub struct Output {
    pub rows: u32,
    pub bytes: usize,
}

impl Output {
    pub fn push(
        &mut self,
        kind: u8,
        fields: fmt::Arguments<'_>,
        write: &mut impl FnMut(&[u8]) -> bool,
    ) -> Option<()> {
        let mut line = Line::new();
        write!(line, "{} n={} {}", char::from(kind), self.rows, fields).ok()?;
        let row = line.finish();
        if self.bytes + row.len() > MAX_FILE || !write(row) {
            return None;
        }
        self.rows += 1;
        self.bytes += row.len();
        Some(())
    }
}

pub(crate) struct Note<'a>(pub(crate) &'a Mark);
impl fmt::Display for Note<'_> {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "tick={} kind=bookmark", self.0.tick)?;
        let len = self.0.text.iter().position(|&c| c == 0).ok_or(fmt::Error)?;
        if len != 0 {
            f.write_str(" text=")?;
            for &c in &self.0.text[..len] {
                if !v1::note_char(c) {
                    return Err(fmt::Error);
                }
                write!(f, "{c:02x}")?;
            }
        }
        Ok(())
    }
}

pub fn annotate(
    mut rows: v1::Lines<impl FnMut(&mut [u8]) -> bool>,
    marks: &[Mark],
    mut write: impl FnMut(&[u8]) -> bool,
) -> Option<Output> {
    if marks.is_empty() || marks.len() > MARKS {
        return None;
    }
    let mut order = [0usize; MARKS];
    for (i, mark) in marks.iter().enumerate() {
        let at = order[..i].partition_point(|&j| marks[j].tick <= mark.tick);
        order.copy_within(at..i, at + 1);
        order[at] = i;
    }
    let mut pending = order[..marks.len()].iter().map(|&i| &marks[i]).peekable();
    let mut buf = [0; LINE];
    let mut out = Output::default();
    let mut tick = 0;
    while rows.more() {
        let row = rows.read(&mut buf)?;
        // A seed published before any input belongs to the bootstrap.
        if matches!(row.kind, b'T' | b'D' | b'A' | b'Z') || (row.kind == b'S' && tick != 0) {
            while let Some(mark) = pending.next_if(|m| m.tick == tick) {
                out.push(b'E', format_args!("{}", Note(mark)), &mut write)?;
            }
        }
        out.push(row.kind, format_args!("{}", row.fields), &mut write)?;
        if row.kind == b'T' {
            tick += 1;
        }
    }
    pending.next().is_none().then_some(out)
}

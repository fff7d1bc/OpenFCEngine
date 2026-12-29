//! A Cshd catalogue maps local events and positional requests to Cwav
//! groups. Aliases from 70 onwards share the same namespace in both maps.
use super::{Mixer, Records};
use core::ops::{Index, IndexMut};

pub(super) const GROUPS: usize = 130;
pub(super) const VARIANTS: usize = 4;
const LOCAL: usize = 70;
const UNASSIGNED: u8 = 255;

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub(super) struct Sample(pub usize);

#[derive(Clone, Copy)]
pub(super) struct Variant {
    pub buffer: u32,
    pub borrowed: bool,
}
impl Variant {
    const EMPTY: Self = Self {
        buffer: 0,
        borrowed: false,
    };
}

#[derive(Clone, Copy)]
pub(super) struct Group {
    pub variants: [Variant; VARIANTS],
    pub count: usize,
    pub cursor: usize,
    pub priority: u8,
    pub limit: usize,
    pub looped: bool,
    pub prefix: Option<Sample>,
    number: u8,
}
impl Group {
    const EMPTY: Self = Self {
        variants: [Variant::EMPTY; VARIANTS],
        count: 0,
        cursor: 0,
        priority: 1,
        limit: 0,
        looped: false,
        prefix: None,
        number: UNASSIGNED,
    };
    fn vacant(&self) -> bool {
        self.limit != 0 && self.count < VARIANTS
    }
}

pub(super) struct Bank {
    groups: [Group; GROUPS],
    count: usize,
    next_prefix: u8,
    events: [u8; LOCAL],
    requests: [u8; LOCAL],
    shared: [u8; GROUPS - LOCAL],
}
impl Index<Sample> for Bank {
    type Output = Group;
    fn index(&self, s: Sample) -> &Self::Output {
        &self.groups[s.0]
    }
}
impl IndexMut<Sample> for Bank {
    fn index_mut(&mut self, s: Sample) -> &mut Self::Output {
        &mut self.groups[s.0]
    }
}

struct Wave {
    data: u32,
    bytes: u32,
    prefix: u32,
}
impl Wave {
    fn read(r: Records<'_>, base: u32, length: u32) -> Option<Self> {
        if length < 12
            || !r.readable(base, length as usize)
            || r.u32(base) != u32::from_le_bytes(*b"RIFF")
            || r.u32(base + 8) != u32::from_le_bytes(*b"WAVE")
        {
            return None;
        }
        let size = r.u32(base + 4);
        if !(4..=length - 8).contains(&size) {
            return None;
        }
        let end = base.checked_add(8 + size)?;
        let mut pos = base + 12;
        let mut format = None;
        let mut points = None;
        let mut wave = Self {
            data: 0,
            bytes: 0,
            prefix: 0,
        };
        while pos < end {
            if end - pos < 8 {
                return None;
            }
            let tag = r.u32(pos).to_le_bytes();
            let bytes = r.u32(pos + 4);
            pos += 8;
            if bytes > end - pos {
                return None;
            }
            match &tag {
                b"fmt " if format.is_none() => {
                    if bytes < 14 {
                        return None;
                    }
                    format = Some((pos, bytes));
                }
                b"data" if wave.bytes == 0 => {
                    wave.data = pos;
                    wave.bytes = bytes;
                }
                b"smpl" => points = (bytes >= 52).then_some(pos),
                _ => {}
            }
            pos += bytes;
            if pos < end {
                pos += bytes & 1;
            }
        }
        let (format, size) = format?;
        if let Some(at) = points
            && r.u32(at + 44) != 0
        {
            if size < 16 {
                return None;
            }
            let width = u32::from(r.u16(format + 14) >> 3);
            let start = r.u32(at + 44);
            let last = r.u32(at + 48);
            if width == 0 || start > wave.bytes / width || last < start {
                return None;
            }
            wave.prefix = start * width;
            let span = (u64::from(last - start) + 1) * u64::from(width);
            wave.bytes = span.min(u64::from(wave.bytes - wave.prefix)) as u32;
        }
        (wave.bytes != 0).then_some(wave)
    }
}

/// The source bit depth sets loop boundaries. Playback always uses 16-bit mono.
fn upload(r: Records<'_>, mixer: &impl Mixer, data: u32, bytes: u32) -> Option<Variant> {
    let buffer = mixer.create(bytes, 1, 16, 22050);
    if buffer == 0 {
        return None;
    }
    if !mixer.upload(r, buffer, 0, data, bytes) {
        mixer.release(buffer);
        return None;
    }
    Some(Variant {
        buffer,
        borrowed: false,
    })
}

impl Bank {
    pub const fn new() -> Self {
        Self {
            groups: [Group::EMPTY; GROUPS],
            count: 0,
            next_prefix: 100,
            events: [UNASSIGNED; LOCAL],
            requests: [UNASSIGNED; LOCAL],
            shared: [UNASSIGNED; GROUPS - LOCAL],
        }
    }
    pub fn reset(&mut self) {
        self.count = 0;
        self.groups.fill(Group::EMPTY);
        self.events.fill(UNASSIGNED);
        self.requests.fill(UNASSIGNED);
        self.shared.fill(UNASSIGNED);
    }
    pub fn clear(&mut self, mixer: &impl Mixer) {
        for group in &mut self.groups[..self.count] {
            while group.count != 0 {
                // Remove the first entry and fill its place from the tail.
                mixer.release(group.variants[0].buffer);
                group.count -= 1;
                group.variants[0] = group.variants[group.count];
            }
        }
        self.next_prefix = 100;
    }
    pub fn lookup(&self, event: u32, request: bool) -> Option<Sample> {
        let n = event as usize;
        let id = match n {
            0 => return None,
            LOCAL..GROUPS => self.shared[n - LOCAL],
            1..LOCAL if request => self.requests[n],
            1..69 => self.events[n],
            _ => return None,
        };
        let id = Sample(usize::from(id));
        (id.0 < self.count && self[id].count != 0).then_some(id)
    }

    fn register(&mut self, h: &mut [u8; 12], number: u8) -> Option<Sample> {
        // A zero limit terminates the searchable prefix of the catalogue.
        if let Some(id) = self.groups[..self.count]
            .iter()
            .take_while(|g| g.limit != 0)
            .position(|g| g.number == number)
        {
            return Some(Sample(id));
        }
        if self.count == GROUPS {
            return None;
        }
        let id = Sample(self.count);
        self.count += 1;
        h[0] = id.0 as u8;
        h[1] = 0;
        h[4] = h[4].clamp(1, 10);
        h[5] = h[5].min(4);
        self[id] = Group {
            number,
            priority: h[4],
            limit: usize::from(h[5]),
            looped: h[6] != 0,
            ..Group::EMPTY
        };
        for &alias in &h[8..] {
            match usize::from(alias) {
                1..LOCAL if h[7] == 1 => self.requests[usize::from(alias)] = h[0],
                1..LOCAL => self.events[usize::from(alias)] = h[0],
                LOCAL..GROUPS => self.shared[usize::from(alias) - LOCAL] = h[0],
                _ => {}
            }
        }
        Some(id)
    }

    fn prefix(
        &mut self,
        r: Records<'_>,
        mixer: &impl Mixer,
        source: &[u8; 12],
        wave: &Wave,
    ) -> Option<Sample> {
        let mut h = [0; 12];
        h[..6].copy_from_slice(&source[..6]);
        h[7] = source[7];
        let number = self.next_prefix;
        self.next_prefix = self.next_prefix.wrapping_add(1);
        let id = self.register(&mut h, number)?;
        let group = &mut self[id];
        if !group.vacant() {
            return None;
        }
        group.variants[group.count] = upload(r, mixer, wave.data, wave.prefix)?;
        group.count += 1;
        Some(id)
    }

    pub(super) fn load(
        &mut self,
        r: Records<'_>,
        mixer: &impl Mixer,
        header: u32,
        source: u32,
        size: u32,
    ) -> Option<Sample> {
        let mut h = core::array::from_fn(|i| r.u8(header + i as u32));
        let number = h[0];
        let id = self.register(&mut h, number)?;
        for i in [0, 1, 4, 5] {
            r.set_u8(header + i, h[i as usize]);
        }
        if !self[id].vacant() {
            return None;
        }
        let wave = Wave::read(r, source, size)?;
        let body = upload(r, mixer, wave.data + wave.prefix, wave.bytes)?;
        let first = self[id].count;
        self[id].variants[first] = body;
        if wave.prefix != 0
            && let Some(prefix) = self.prefix(r, mixer, &h, &wave)
        {
            self[id].prefix = Some(prefix);
            // A generated number can resolve to the original group and
            // overwrite this slot. Release the otherwise unowned buffer.
            if prefix == id {
                mixer.release(body.buffer);
            }
        }
        let group = &mut self[id];
        if group.count == VARIANTS {
            return None;
        }
        group.count += 1;
        Some(id)
    }

    pub fn find(
        &mut self,
        r: Records<'_>,
        mixer: &impl Mixer,
        book: u32,
        key: u32,
        wave: u32,
        size: u32,
    ) -> bool {
        let base = r.u32(book);
        let bytes = r.u32(book + 32);
        if bytes < 4 || !r.readable(base, bytes as usize) {
            return false;
        }
        let groups = u32::from(r.u16(base + 2));
        if groups > (bytes - 4) / 6 {
            return false;
        }
        for i in 0..groups {
            let group = base + 4 + i * 6;
            let count = u32::from(r.u16(group + 2));
            let offset = u32::from(r.u16(group + 4));
            if offset > bytes || count > (bytes - offset) / 12 {
                return false;
            }
            for j in 0..count {
                let header = base + offset + j * 12;
                if u32::from(r.u16(header + 2)) == key {
                    // A matching record consumes the request, even on failure.
                    self.load(r, mixer, header, wave, size);
                    return true;
                }
            }
        }
        false
    }
}

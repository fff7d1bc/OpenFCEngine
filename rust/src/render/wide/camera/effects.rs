//! Cloud cells are already projected. Copy just their draw values
//! before simulation can reuse them. A missed glow still needs a single
//! projection, using the original result for distance and ownership.
use super::{
    BASE, CURSOR, Camera, Display, MAX_PACKETS, MAX_SPLICES, ORIGINAL_LIMIT, SPLIT, STRIDE, Splice,
    players, restore::Pass,
};
use crate::{
    effects::{
        WIDTH,
        particles::{RED, cloud},
    },
    records::Records,
    render::{
        effects::pass::{cell_blend, cell_size, light_shape},
        packet::{self, Packet},
        projection,
    },
};
use core::ops::Range;

const LIMIT: usize = cloud::LIMIT as usize;
#[derive(Clone, Copy)]
struct Point {
    cursor: u32,
    xy: [i16; 2],
    depth: i16,
    size: u8,
    command: u8,
    blend: u8,
    tint: [u8; 3],
}
impl Point {
    const EMPTY: Self = Self {
        cursor: 0,
        xy: [0; 2],
        depth: 0,
        size: 0,
        command: 0,
        blend: 0,
        tint: [0; 3],
    };
    fn write(self, r: Records<'_>, dest: u32) {
        let packet = Packet(dest);
        r.clear(dest, STRIDE as usize);
        r.set_u32(dest, self.depth as u32);
        r.set_u8(dest + packet::COMMAND, self.command);
        r.set_u8(dest + packet::BLEND, self.blend);
        r.write_bytes(packet.colour(0) + 1, &self.tint);
        packet.set_xy(r, 0, self.xy.map(i32::from));
        packet.set_xy(r, 1, [i32::from(self.size); 2]);
    }
}

pub(super) struct Cloud {
    points: [Point; LIMIT],
    pub count: usize,
    at: usize,
}
impl Cloud {
    pub const EMPTY: Self = Self {
        points: [Point::EMPTY; LIMIT],
        count: 0,
        at: 0,
    };
}

impl Camera {
    pub fn cloud(&mut self, r: Records<'_>, owner: u32, cell: u32, [x, y, z]: [i16; 3], flag: u8) {
        if self.margin == 0
            || self.cloud.count >= LIMIT
            || !players(r)
            || i32::from(x as u16) < projection::WIDTH
            || i32::from(y as u16) >= projection::HEIGHT
            || i32::from(z) <= projection::LIST_NEAR
        {
            return;
        }
        // Kind 5 packs whole source pixels. Round negative quarters down.
        // In split play the source still accepts the full 2560 quarters.
        let margin = self.margin as i32;
        let px = x >> 2;
        let left = i32::from(px) * 4;
        if left >= 2 * projection::center(r) + margin
            || left + 4 * 7 <= -margin
            || !self.check.valid(r, cell, cloud::BYTES)
            || !self.check.valid(r, owner, cloud::DRAW + 1)
        {
            return;
        }
        let size = cell_size(r, cell);
        if left + i32::from(size) * 4 <= -margin {
            return;
        }

        let cursor = r.u32(CURSOR);
        let cloud = &mut self.cloud;
        let previous = if cloud.count == 0 {
            cloud.at = self.len;
            self.changes[self.len - 1].end
        } else {
            cloud.points[cloud.count - 1].cursor
        };
        if cloud.at != self.len
            || cursor < previous
            || cursor - self.original > ORIGINAL_LIMIT * STRIDE
            || !(cursor - self.original).is_multiple_of(STRIDE)
        {
            return;
        }
        let mut tint = [0; 3];
        r.read_bytes(cell + RED, &mut tint);
        cloud.points[cloud.count] = Point {
            cursor,
            xy: [px, y / 4],
            depth: z - 256,
            size,
            command: 0x35 | (flag & 8),
            blend: cell_blend(r, owner),
            tint,
        };
        cloud.count += 1;
    }

    /// The terrain span ends with the optional decals. Under pressure
    /// trim only those, keeping all other replacements at their offsets.
    pub(super) fn fit_cloud(&mut self, r: Records<'_>, end: u32) {
        let cells = &self.cloud.points[..self.cloud.count];
        if cells.is_empty() && self.changes[0].count == self.terrain_count {
            return;
        }
        let mut retained = (end - self.original) / STRIDE;
        for span in &self.changes[..self.len] {
            retained = retained.wrapping_sub(span.replaced());
        }
        if retained > MAX_PACKETS - self.used {
            self.changes[0].count = self.terrain_count;
            return;
        }
        let Some(last) = cells.last() else { return };
        let mut at = self.cloud.at;
        if last.cursor > self.changes[..self.len].get(at).map_or(end, |g| g.begin) {
            return;
        }
        let groups = 1 + cells
            .windows(2)
            .filter(|pair| pair[0].cursor != pair[1].cursor)
            .count();
        if self.len + groups > MAX_SPLICES
            || retained + self.used + cells.len() as u32 > MAX_PACKETS
        {
            return;
        }
        // Clouds are collected before the glow pass. Consecutive misses
        // at the same original cursor share one insertion.
        self.changes.copy_within(at..self.len, at + groups);
        self.len += groups;
        for (i, &point) in cells.iter().enumerate() {
            if i == 0 || point.cursor != cells[i - 1].cursor {
                self.changes[at] = Splice {
                    begin: point.cursor,
                    end: point.cursor,
                    first: self.used,
                    count: 0,
                };
                at += 1;
            }
            self.changes[at - 1].count += 1;
            point.write(r, BASE + self.used * STRIDE);
            self.used += 1;
        }
    }

    /// A new extremum could move unrelated geometry into different
    /// buckets. Only the original gaps between replacements survive.
    fn covered(&self, r: Records<'_>, key: i32, cursor: u32) -> bool {
        let mut below = false;
        let mut above = false;
        let mut sample = |range: Range<u32>| {
            for p in range.step_by(STRIDE as usize) {
                let k = r.u32(p) as i32;
                if k == 0 {
                    continue;
                }
                below |= k <= key;
                above |= k >= key;
                if below && above {
                    return true;
                }
            }
            false
        };
        if sample(BASE..BASE + self.used * STRIDE) {
            return true;
        }
        let mut next = self.changes[0].end;
        if cursor < next || !self.check.valid(r, next, cursor - next) {
            return false;
        }
        let mut found = false;
        for span in &self.changes[1..self.len] {
            if span.begin < next || span.end < span.begin || span.end > cursor {
                return false;
            }
            found |= sample(next..span.begin);
            next = span.end;
        }
        found || sample(next..cursor)
    }

    fn marginal_fan(&self, r: Records<'_>, [x, y, z]: [i32; 3], radius: i32) -> bool {
        if z <= projection::LIST_NEAR || radius <= 0 || radius > z {
            return false;
        }
        let size = radius * 16;
        if y.abs() * 1024 > 64 * size + ((111 * size) >> 6) + 240 * z {
            return false;
        }
        // Fixed-point precision doubles horizontally in local split play.
        let split = r.u8(SPLIT) != 0;
        let dx = if split {
            x.abs() * 512 - (32 * size + ((3 * size) >> 3) + 80 * z)
        } else {
            x.abs() * 256 - (16 * size + ((3 * size) >> 2) + 80 * z)
        };
        dx > 0 && dx <= self.margin as i32 * z / if split { 8 } else { 16 }
    }

    pub fn glow(
        &mut self,
        r: Records<'_>,
        display: &impl Display,
        owner: u32,
        mut point: [i16; 3],
    ) -> u32 {
        if self.margin == 0
            || !players(r)
            || self.len == MAX_SPLICES
            || !self.check.valid(r, owner, 146)
        {
            return 0;
        }
        let radius = i32::from(r.u16(owner + WIDTH) as i16);
        if !self.marginal_fan(r, point.map(i32::from), radius) {
            return 0;
        }
        let glow = light_shape(r, owner, radius);
        if glow.star || !matches!(glow.cap, 4 | 8 | 12 | 16 | 20) {
            return 0;
        }
        let source = r.u32(CURSOR);
        let depth = i32::from(point[2]);
        if source < self.changes[self.len - 1].end
            || !(source - self.original).is_multiple_of(STRIDE)
            || source - self.original > ORIGINAL_LIMIT * STRIDE
            || !self.covered(r, depth - 512, source)
        {
            return 0;
        }
        // Leave enough space for every possible later source packet.
        if self.used + glow.cap + ORIGINAL_LIMIT - self.changes[0].replaced() > MAX_PACKETS {
            return 0;
        }
        let first = BASE + self.used * STRIDE;
        let saved = self.snapshot.save(r, Pass::Glow);
        let Some(end) = saved.draw(display, self.margin, || {
            r.set_u32(CURSOR, first);
            projection::project_slice(r, core::slice::from_mut(&mut point), &mut [0], self.margin);
            let [x, y, _] = point.map(i32::from);
            let reach = radius * 4096 / depth;
            let extent = 2 * projection::center(r);
            let margin = self.margin as i32;
            if reach > 0
                && (x + reach <= 0 || x - reach >= extent)
                && x + reach > -margin
                && x - reach < extent + margin
                && y + reach > 0
                && y - reach < projection::HEIGHT
            {
                glow.draw(r, point);
            }
            r.u32(CURSOR)
        }) else {
            return 0;
        };
        if end <= first || end > first + glow.cap * STRIDE || !(end - first).is_multiple_of(STRIDE)
        {
            return 0;
        }
        let count = (end - first) / STRIDE;
        self.append(source..source, count);
        self.counts.glows = self.counts.glows.wrapping_add(1);
        self.counts.glow_packets = self.counts.glow_packets.wrapping_add(count);
        self.tags.flash(r, true, first, end, owner, depth);
        first
    }
}

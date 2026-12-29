//! Assemble a display by replacing disjoint runs of original packets.
//! Remap HUD boundaries only when the entire group survived and retained
//! its length. Focused scenes retain the original vertical field of view.
use super::{
    BASE, CURSOR, Camera, Group, MAX_HUD, MAX_PACKETS, MERGED, ORIGINAL_LIMIT, PilotView, RECORDS,
    Records, STRIDE, pilot_view, playable, players,
};
use crate::render::packet::Packet;

impl Camera {
    /// Radio strips can start before terrain. Tag them by producer order,
    /// before the sort changes traversal order.
    pub fn hud_next(&mut self, r: Records<'_>, side: i32) {
        let n = self.hud.used;
        if !playable(r) || !players(r) || n > MAX_HUD {
            return;
        }
        let cursor = r.u32(CURSOR);
        if n > 0 && self.hud.pending[n - 1].end == 0 {
            self.hud.pending[n - 1].end = cursor;
        }
        if side != 0 {
            // The extra count invalidates the entire group list on overflow.
            self.hud.used += 1;
            if n < MAX_HUD {
                self.hud.pending[n] = Group {
                    first: cursor,
                    end: 0,
                    side,
                };
            }
        }
    }
    pub fn hud_side(&self, address: u32) -> i32 {
        for g in &self.hud.groups[..self.hud.count] {
            if address < g.first {
                break;
            }
            if address < g.end {
                return g.side;
            }
        }
        0
    }

    /// The first byte of a replacement names its new beginning. Interior
    /// offsets have no equivalent. An insertion consumes no source bytes,
    /// so its own boundary advances past the inserted packets.
    pub fn address(&self, key: u32) -> u32 {
        if key == 0 || self.head.is_none() || !(self.original..=self.end).contains(&key) {
            return key;
        }
        let mut offset = key - self.original;
        for change in &self.changes[..self.len] {
            if key < change.begin || (key == change.begin && change.begin != change.end) {
                break;
            }
            if key < change.end {
                return 0;
            }
            offset = offset - (change.end - change.begin) + change.count * STRIDE;
        }
        MERGED + offset
    }
    pub fn head(&self) -> Option<u32> {
        self.head
    }

    fn map_hud(&mut self, n: usize, base: u32, end: u32) {
        if n > MAX_HUD || end < base || end - base > ORIGINAL_LIMIT * STRIDE {
            return;
        }
        let mut previous = base;
        for i in 0..n {
            let mut group = self.hud.pending[i];
            if group.first < previous
                || group.end < group.first
                || group.end > end
                || !(group.first - base).is_multiple_of(STRIDE)
                || !(group.end - group.first).is_multiple_of(STRIDE)
            {
                return;
            }
            previous = group.end;
            if self.head.is_some() {
                if self.changes[..self.len]
                    .iter()
                    .any(|span| group.first < span.end && group.end > span.begin)
                {
                    return;
                }
                let first = self.address(group.first);
                let last = self.address(group.end);
                if first == 0
                    || last == 0
                    || last.checked_sub(first) != Some(group.end - group.first)
                {
                    return;
                }
                group.first = first;
                group.end = last;
            }
            self.hud.groups[i] = group;
        }
        self.hud.count = n;
    }

    fn copy(&mut self, r: Records<'_>, dest: u32, source: u32, count: u32, extra: bool) {
        if count == 0 {
            return;
        }
        r.copy(source, dest, (count * STRIDE) as usize);
        self.tags.merge(extra, dest, source, count);
    }
    fn assemble(&mut self, r: Records<'_>, end: u32) -> Option<u32> {
        let mut count = 0;
        let mut source = self.original;
        for i in 0..self.len {
            let change = self.changes[i];
            if change.begin < source || change.end < change.begin || change.end > end {
                return None;
            }
            let before = (change.begin - source) / STRIDE;
            if before + change.count > MAX_PACKETS - count {
                return None;
            }
            self.copy(r, MERGED + count * STRIDE, source, before, false);
            count += before;
            self.copy(
                r,
                MERGED + count * STRIDE,
                BASE + change.first * STRIDE,
                change.count,
                true,
            );
            count += change.count;
            source = change.end;
        }
        let after = (end - source) / STRIDE;
        if after > MAX_PACKETS - count {
            return None;
        }
        self.copy(r, MERGED + count * STRIDE, source, after, false);
        Some(MERGED + (count + after) * STRIDE)
    }
    pub fn capture(&mut self, r: Records<'_>, enabled: bool, full_width: bool) {
        let groups = core::mem::take(&mut self.hud.used);
        let world = core::mem::take(&mut self.world);
        self.hud.count = 0;
        self.head = None;
        self.tags.reset_merge();
        let base = r.u32(RECORDS);
        let end = r.u32(CURSOR);
        if core::mem::take(&mut self.margin) != 0 && enabled {
            self.expand(r, base, end, full_width);
            if self.head.is_none() && pilot_view(r) != PilotView::Selected {
                return;
            }
        }
        // A refused expansion still needs a centered picture. In that
        // case translate the stock packets at the handoff to the painters.
        // No HUD, map or radio strip shares the world coordinate system.
        if !full_width
            && !world.is_empty()
            && pilot_view(r) == PilotView::Selected
            && base <= world.start
            && world.end <= end
            && end - base <= ORIGINAL_LIMIT * STRIDE
        {
            let first = self.address(world.start);
            let last = self.address(world.end);
            if first != 0 && last > first && (last - first).is_multiple_of(STRIDE) {
                for p in (first..last).step_by(STRIDE as usize) {
                    Packet(p).center_split(r);
                }
            }
        }
        // Fitted and tactical views use the original keys, including
        // split radio strips on frames without a terrain pass.
        self.map_hud(groups, base, end);
    }

    fn expand(&mut self, r: Records<'_>, base: u32, end: u32, full_width: bool) {
        if full_width
            || base != self.original
            || end < self.changes[0].end
            || end - base > ORIGINAL_LIMIT * STRIDE
            || !(end - base).is_multiple_of(STRIDE)
            || !self.check.valid(r, base, end - base)
        {
            return;
        }
        self.fit_cloud(r, end);
        let Some(limit) = self.assemble(r, end) else {
            return self.refuse("merged GPU packet capacity");
        };
        let Some(head) = self.sort.link(r, base..end, MERGED..limit) else {
            return self.refuse("unsupported bucket key domain");
        };
        self.end = end;
        self.head = Some(head);
        self.counts.submitted = self.counts.submitted.wrapping_add(1);
    }
}

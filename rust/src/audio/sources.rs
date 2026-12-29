//! Actor sources compete for eight audible places. Keep the sample that
//! was resolved when the source appeared, even if its alias is rebound.
use super::{
    Audio, Emitter, Kind, Mix, Mixer, Point, Sample,
    spatial::Levels,
    voices::{Handle, Order, score},
};

const CAPACITY: usize = 30;
const BUDGET: usize = 8;
const FREE: u32 = u32::MAX;

#[derive(Clone, Copy)]
struct Row {
    owner: u32,
    sample: Sample,
    point: Point,
    priority: i32,
    levels: Option<Levels>,
    handle: Option<Handle>,
}
impl Row {
    const EMPTY: Self = Self {
        owner: FREE,
        sample: Sample(0),
        point: [0; 2],
        priority: 0,
        levels: None,
        handle: None,
    };
}

pub(super) struct Sources {
    rows: [Row; CAPACITY],
    free: Order<CAPACITY>,
    order: Order<CAPACITY>,
}
impl Sources {
    pub const fn new() -> Self {
        Self {
            rows: [Row::EMPTY; CAPACITY],
            free: Order::EMPTY,
            order: Order::EMPTY,
        }
    }
    pub fn reset(&mut self) {
        self.rows.fill(Row::EMPTY);
        self.free.reset();
        self.order = Order::EMPTY;
    }
    fn rank(&mut self, id: usize) {
        let priority = self.rows[id].priority;
        let order = self.order.all();
        let at = order
            .iter()
            .position(|&i| priority != 0 && priority > self.rows[i].priority)
            .unwrap_or(order.len());
        self.order.insert(at, id);
    }
}

impl Audio {
    pub fn add_source(&mut self, event: u32, owner: u32, point: Point) -> i32 {
        let Some(sample) = self.pool.bank.lookup(event, true) else {
            return -1;
        };
        let Some(id) = self.sources.free.pop() else {
            return -1;
        };
        self.sources.rows[id] = Row {
            owner,
            sample,
            point,
            ..Row::EMPTY
        };
        self.sources.rank(id);
        id as i32
    }
    pub fn move_source(&mut self, index: i32, point: Point) {
        if let Some(row) = self.sources.rows.get_mut(index as usize) {
            row.point = point;
        }
    }
    pub fn audible(&self, index: i32) -> bool {
        self.sources
            .rows
            .get(index as usize)
            .is_some_and(|row| row.owner != FREE && row.priority != 0)
    }
    pub fn stop_source(&mut self, mixer: &impl Mixer, index: i32) {
        let id = index as usize;
        let Some(row) = self.sources.rows.get_mut(id) else {
            return;
        };
        if row.owner == FREE {
            return;
        }
        row.owner = FREE;
        if let Some(slot) = self.pool.resolve(row.handle.take()) {
            self.pool.stop(mixer, slot);
        }
        self.sources.order.remove(id);
        self.sources.free.insert(0, id);
    }
    fn update_source(&mut self, cx: &Mix<'_, impl Mixer>, id: usize, used: usize) -> bool {
        let row = self.sources.rows[id];
        let voice = self.pool.resolve(row.handle);
        if used >= BUDGET || row.priority == 0 {
            if let Some(slot) = voice {
                self.pool.stop(cx.mixer, slot);
            }
            self.sources.rows[id].handle = None;
            return false;
        }
        let levels = row.levels.expect("ranked sound");
        if let Some(slot) = voice {
            let levels = self.listeners.pan(cx.r, levels);
            self.pool.levels(cx.mixer, slot, levels);
            self.pool.rescore(slot, row.priority);
            return true;
        }
        let Some(slot) = self
            .pool
            .take(cx.mixer, levels.gain, Kind::Spatial, Some(row.sample))
        else {
            return false;
        };
        self.pool.own(slot);
        let levels = self.listeners.pan(cx.r, levels);
        if !self.pool.play(cx.mixer, row.sample, slot, levels) {
            self.pool.stop(cx.mixer, slot);
            return false;
        }
        self.sources.rows[id].handle = Some(self.pool.hold(slot));
        self.prefix(cx, row.sample, Emitter::new(row.point, 0));
        true
    }
    pub(super) fn tick_sources(&mut self, cx: &Mix<'_, impl Mixer>) {
        if !self.enabled {
            return;
        }
        // Stable insertion from the previous tail reverses ties on each pass.
        let prior = core::mem::replace(&mut self.sources.order, Order::EMPTY);
        for &id in prior.all().iter().rev() {
            let row = &mut self.sources.rows[id];
            row.levels = self.listeners.prepare(cx.r, row.point, 0);
            row.priority = row
                .levels
                .map_or(0, |l| score(l.gain, self.pool.bank[row.sample].priority));
            self.sources.rank(id);
        }
        let order = self.sources.order;
        let mut used = 0;
        for &id in order.all() {
            used += usize::from(self.update_source(cx, id, used));
        }
    }
}
#[cfg(test)]
mod tests {
    use crate::audio::{
        Kind, Output,
        tests::{HEADER, WAVE, visit, wave},
    };
    #[test]
    fn reversed_ties_find_eight_surviving_sources_after_a_rejection() {
        visit(|r, bus| {
            bus.enable(true);
            bus.with(|a, cx| {
                a.listeners.count = 1;
                a.set_effects(cx.mixer, 13);
                assert!(!a.audible(-1));
                for id in 0..11 {
                    let bytes = wave(r, 20 + id, false);
                    r.set_u8(HEADER + 4, 3);
                    r.set_u8(HEADER + 5, 1);
                    let sample = a.pool.bank.load(r, cx.mixer, HEADER, WAVE, bytes).unwrap();
                    assert_eq!(
                        a.add_source(
                            69,
                            300 + u32::from(id),
                            [100 + i32::from(id), 200 + i32::from(id)]
                        ),
                        i32::from(id)
                    );
                    assert_eq!(a.sources.rows[id as usize].sample, sample);
                    assert!(!a.audible(i32::from(id)));
                }
                a.move_source(-1, [1, 2]);
                a.move_source(9, [0x20000, 0]);
                for i in [0, 8] {
                    let row = &mut a.sources.rows[i];
                    let slot = a
                        .pool
                        .take(cx.mixer, 1, Kind::Spatial, Some(row.sample))
                        .unwrap();
                    a.pool.own(slot);
                    assert!(a.pool.play(
                        cx.mixer,
                        row.sample,
                        slot,
                        Output::Shared { gain: 1, pan: 0 }
                    ));
                    row.handle = Some(a.pool.hold(slot));
                }
                let held = a.sources.rows[8].handle;
                let blocker = a
                    .pool
                    .take(
                        cx.mixer,
                        127,
                        Kind::Spatial,
                        Some(a.sources.rows[10].sample),
                    )
                    .unwrap();
                a.tick_sources(cx);
                assert_eq!(a.sources.order.all(), &[10, 8, 7, 6, 5, 4, 3, 2, 1, 0, 9]);
                assert_eq!(a.sources.rows[8].handle, held);
                for i in 0..11 {
                    let row = a.sources.rows[i];
                    assert_eq!(row.priority, if i == 9 { 0 } else { 61 });
                    assert_eq!(a.audible(i as i32), i != 9);
                    assert_eq!(a.pool.resolve(row.handle).is_some(), (1..=8).contains(&i));
                }
                a.pool.stop(cx.mixer, blocker);
                a.tick_sources(cx);
                assert_eq!(a.sources.order.all(), &[0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 9]);
                for i in 0..11 {
                    a.stop_source(cx.mixer, i);
                    assert!(!a.audible(i));
                }
                assert!(a.pool.lane(Kind::Spatial).all().is_empty());
                assert!(a.sources.order.all().is_empty());
            });
        });
    }
}

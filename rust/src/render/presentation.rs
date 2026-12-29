//! A camera can arrive a frame ahead of its window swap. Keep submission,
//! display and comparison lifetimes separate. A left view owns no output
//! image until a right view has completed it.
use super::{
    decoder::Stats,
    mode::{self, Pixels},
    output::{FrameResult, PresentResult},
};

/// A split frame needs both players. During setup and teardown the split
/// flag can outlive the second player, so never present half a pair.
#[cfg(any(test, not(feature = "module-tests")))]
pub(crate) fn camera_count(phase: u32, split: bool, players: u32) -> u32 {
    if phase != crate::mission::phase::PLAY {
        0
    } else if !split {
        1
    } else if players == 2 {
        2
    } else {
        0
    }
}

#[cfg(test)]
mod tests;

#[derive(Clone, Copy, Default)]
pub struct Comparison {
    pub armed: bool,
    pub pending: bool,
    pub ready: bool,
    pub tick: u32,
    pub serial: u32,
}
impl Comparison {
    pub fn arm(&mut self, on: bool) {
        self.armed = on;
        self.pending = false;
        self.ready = false;
    }
    pub fn wait_for_pixels(&mut self, tick: u32, serial: u32) {
        self.pending = true;
        self.tick = tick;
        self.serial = serial;
    }
    pub fn hold(&mut self, serial: u32, present: bool) -> bool {
        if !core::mem::take(&mut self.pending) || !present || self.serial != serial {
            return false;
        }
        self.ready = true;
        true
    }
}

#[derive(Clone, Copy, Default)]
pub struct View {
    pub wide: bool,
    pub map: bool,
    pub stats: Stats,
}

#[derive(Clone, Copy, Default)]
pub struct Image {
    pub tick: u32,
    pub maps: u8,
    pub wide: bool,
    pub msaa: u32,
}

#[derive(Clone, Copy, Default)]
pub struct Counts {
    pub submitted: u32,
    pub shown: u32,
    pub skipped: u32,
}
impl Counts {
    pub fn since(self, before: Self) -> Self {
        Self {
            submitted: self.submitted.wrapping_sub(before.submitted),
            shown: self.shown.wrapping_sub(before.shown),
            skipped: self.skipped.wrapping_sub(before.skipped),
        }
    }
}

#[derive(Clone, Copy, Default)]
pub struct Visit {
    pub pairs: u32,
    pub left_wide: u32,
    pub right_wide: u32,
    pub expanded: u32,
    pub uploads: u32,
    pub draws: u32,
    pub failures: u32,
    pub deferred: u32,
    pub sources: u32,
    pub faces: u32,
    pub glows: u32,
    pub seen_lamps: u32,
}
impl Visit {
    pub fn uploaded(&mut self, stats: &Stats) {
        self.uploads = self.uploads.wrapping_add(stats.art_uploads);
        self.failures = self.failures.wrapping_add(stats.art_failures);
    }
    fn rendered(&mut self, stats: &Stats) {
        self.uploaded(stats);
        self.draws = self.draws.wrapping_add(stats.art_draws);
        self.deferred = self.deferred.wrapping_add(stats.art_deferred);
        self.sources = self.sources.wrapping_add(stats.light_sources);
        self.faces = self.faces.wrapping_add(stats.lit_faces);
        self.glows = self.glows.wrapping_add(stats.soft_glows);
    }
}

#[derive(Clone, Copy, Default)]
pub struct Timeline {
    pub target: Pixels,
    pub expanded: bool,
    pub map: bool,
    pub generation: u32,
    pub viewer_tick: u32,
    pub omit: bool,
    pub omitted: u32,
    pub first: Option<View>,
    pub image: Option<Image>,
    pub comparison: Comparison,
    pub counts: Counts,
    pub previous: Counts,
    pub displayed: u32,
    pub display_texture: u32,
    pub visit: Visit,
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Pause {
    Original,
    Current,
    Displayed(u32),
}

#[derive(Debug, PartialEq, Eq)]
pub(crate) enum Swap {
    /// Let the screen present the software surface.
    Software,
    /// Keep the front buffer through pause, an incomplete pair or a skipped swap.
    Held,
    /// The backend showed this submission. The serial can wrap to zero.
    Shown(u32),
}

impl Timeline {
    pub fn finish_visit(&mut self) -> Self {
        let old = *self;
        self.previous = old.counts;
        self.visit = Visit::default();
        old
    }
    pub fn set_target(&mut self, target: Pixels, aspect: i32) {
        self.target = target;
        self.expanded = target.h != 0 && aspect != 0;
    }
    pub fn active(&self, backend: bool) -> bool {
        self.target.h != 0 && backend
    }
    pub fn capturing(&self, backend: bool) -> bool {
        backend && (self.target.h != 0 || self.comparison.armed)
    }
    pub fn compare_ready(&self, decoded: bool, tick: u32) -> bool {
        self.comparison.ready
            && decoded
            && self.viewer_tick == tick
            && (tick == 0 || self.comparison.tick == tick)
    }
    pub fn release(&mut self) {
        self.comparison.arm(false);
        self.first = None;
        self.image = None;
        self.display_texture = 0;
    }
    pub fn discard(&mut self) {
        self.release();
        self.generation = self.generation.wrapping_add(1);
        self.map = false;
        self.viewer_tick = 0;
        self.omit = false;
    }
    pub fn step(&mut self, tick: u32, omit: bool) {
        self.viewer_tick = tick;
        self.omit = omit;
        if omit {
            self.release()
        }
    }
    pub fn play_ready(&self, backend: bool, tick: u32) -> bool {
        !self.active(backend) || (self.first.is_none() && !self.omit && self.replayable(tick))
    }
    pub fn replayable(&self, tick: u32) -> bool {
        self.image
            .is_some_and(|image| image.tick == tick && image.maps == 0)
    }
    pub fn margin(&self, backend: bool) -> i32 {
        if !backend || self.omit || !(self.expanded || self.comparison.armed) {
            return 0;
        }
        // Extra columns in the original 640-wide projection. The split
        // cameras use ceiling division so neither loses the last column.
        if self.comparison.armed || self.target.widescreen() {
            427
        } else {
            256
        }
    }
    pub fn camera_margin(margin: i32, cameras: impl FnOnce() -> u32) -> i32 {
        if margin == 0 {
            return 0;
        }
        match cameras() {
            1 => margin,
            2 => (margin + 1) / 2,
            _ => 0,
        }
    }
    /// Consume the previous half even if the new list is null or invalid.
    /// No later right camera may reuse a left camera from an earlier frame.
    pub fn begin(&mut self) -> Option<View> {
        self.image = None;
        self.comparison.pending = false;
        self.comparison.ready = false;
        self.first.take()
    }
    pub fn omit_view(&mut self, left: bool) {
        if left {
            self.first = Some(View::default())
        } else {
            self.omitted = self.omitted.wrapping_add(1)
        }
    }
    pub fn can_pair(&self, first: Option<View>, wide: bool) -> bool {
        let compare = self.comparison.armed || (self.viewer_tick != 0 && self.target.widescreen());
        compare && !self.map && wide && first.is_none_or(|left| left.wide && !left.map)
    }
    pub fn skip(&mut self) -> u32 {
        let previous = self.counts.skipped;
        self.counts.skipped = previous.wrapping_add(1);
        previous
    }
    pub fn frame(
        &mut self,
        result: FrameResult,
        tick: u32,
        first: Option<View>,
        view: View,
    ) -> Option<(Image, Stats)> {
        match result {
            FrameResult::Complete => return Some(self.submit(tick, first, view)),
            FrameResult::Buffered => self.first = Some(view),
            FrameResult::Refused | FrameResult::Failed => {
                self.skip();
            }
        }
        None
    }
    /// The backend accounts for art on the final view. Only the four
    /// draw-list counters are additive across decoded left and right lists.
    fn submit(&mut self, tick: u32, first: Option<View>, view: View) -> (Image, Stats) {
        let mut stats = view.stats;
        self.visit.rendered(&stats);
        let mut image = Image {
            tick,
            maps: u8::from(view.map),
            wide: view.wide,
            msaa: stats.msaa,
        };
        if let Some(left) = first {
            self.visit.pairs = self.visit.pairs.wrapping_add(1);
            self.visit.left_wide = self.visit.left_wide.wrapping_add(left.wide.into());
            self.visit.right_wide = self.visit.right_wide.wrapping_add(view.wide.into());
            image.wide |= left.wide;
            image.maps = (image.maps << 1) | u8::from(left.map);
            stats.packets = stats.packets.wrapping_add(left.stats.packets);
            stats.triangles = stats.triangles.wrapping_add(left.stats.triangles);
            stats.cache_hits = stats.cache_hits.wrapping_add(left.stats.cache_hits);
            stats.skipped = stats.skipped.wrapping_add(left.stats.skipped);
        }
        self.visit.expanded = self.visit.expanded.wrapping_add(image.wide.into());
        self.image = Some(image);
        self.counts.submitted = self.counts.submitted.wrapping_add(1);
        (image, stats)
    }
    pub fn present(&mut self, result: PresentResult, texture: u32) -> Swap {
        match result {
            PresentResult::Shown => {
                self.counts.shown = self.counts.shown.wrapping_add(1);
                self.displayed = self.counts.submitted;
                self.display_texture = texture;
                Swap::Shown(self.displayed)
            }
            PresentResult::Hidden => {
                self.skip();
                Swap::Held
            }
            PresentResult::Retry => {
                self.skip();
                Swap::Software
            }
            PresentResult::Failed => Swap::Software,
        }
    }
    pub fn pause(&self, backend: bool, decoded: bool) -> Option<Pause> {
        let pair = self.compare_ready(decoded, self.viewer_tick);
        if !self.active(backend) {
            return pair.then_some(Pause::Original);
        }
        if self.viewer_tick != 0 || pair {
            let tick = if pair {
                self.comparison.tick
            } else {
                self.viewer_tick
            };
            return (self.image?.tick == tick).then_some(Pause::Current);
        }
        // The backend owns two images. Two newer submissions mean the
        // previously displayed slot has already been overwritten.
        (self.display_texture != 0 && self.counts.submitted.wrapping_sub(self.displayed) <= 1)
            .then_some(Pause::Displayed(self.display_texture))
    }
    pub fn dimensions(&self) -> Pixels {
        if self.target.h == 0 {
            mode::COMPARISON
        } else {
            self.target
        }
    }
}

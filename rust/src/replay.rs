//! A recording describes one mission visit. Inspection never drives play.
//! The browser and the viewer use the same stream rules and separate cursors.
#![forbid(unsafe_code)]
use crate::profile::{progress::Progress, settings::Camera};

pub mod catalogue;
#[cfg(any(test, not(feature = "module-tests")))]
pub mod continuation;
pub mod cursor;
pub mod endpoint;
#[cfg(any(test, not(feature = "module-tests")))]
pub mod inputs;
pub mod output;
pub mod pause;
pub mod review;
pub mod shelf;
#[cfg(test)]
mod tests;
pub mod transport;
pub mod v1;

pub const MAX_FILE: usize = 256 * 1024 * 1024;
pub const LINE: usize = 1024;
pub const NOTE: usize = 256;
pub const MARKS: usize = 128;
pub const TRACK: usize = 1000;

#[derive(Clone, Copy)]
#[repr(C)]
pub struct Mark {
    pub tick: u32,
    pub elapsed: u64,
    pub text: [u8; NOTE + 1],
}

#[repr(C)]
pub struct Details {
    pub ticks: u32,
    pub custom_bytes: u32,
    pub elapsed: u64,
    pub count: u32,
    pub total: u32,
    pub marks: [Mark; MARKS],
}

impl Details {
    fn remember(&mut self, tick: u32, text: [u8; NOTE + 1]) {
        self.total += 1;
        if let Some(place) = self.marks.get_mut(self.count as usize) {
            *place = Mark {
                tick,
                elapsed: self.elapsed,
                text,
            };
            self.count += 1;
        }
    }
}

#[derive(Clone, Copy, Default, PartialEq, Eq, Debug)]
#[repr(C)]
pub struct Point {
    pub elapsed: u64,
    pub tick: u32,
}

/// A fixed time index keeps a long recording as cheap to seek as a short one.
/// Ticks with no clock advancement remain reachable at the right edge.
#[repr(C)]
pub struct Timeline {
    pub point: [Point; TRACK + 1],
    pub last: Point,
    pub duration: u64,
    pub ticks: u32,
    pub next: u32,
}

impl Timeline {
    pub(crate) fn advance(&mut self, tick: u32, delta: u32) {
        self.last = Point {
            elapsed: self.last.elapsed + u64::from(delta),
            tick,
        };
        let (span, now) = if self.duration == 0 {
            (u64::from(self.ticks), u64::from(tick))
        } else {
            (self.duration, self.last.elapsed)
        };
        while let Some(p) = self.point.get_mut(self.next as usize) {
            if u64::from(self.next) * span > now * TRACK as u64 {
                break;
            }
            *p = self.last;
            self.next += 1;
        }
    }

    pub(crate) fn finish(&mut self) -> Option<()> {
        if self.next as usize != TRACK + 1
            || self.last.elapsed != self.duration
            || self.last.tick != self.ticks
        {
            return None;
        }
        self.point[TRACK] = self.last;
        Some(())
    }
}

/// The validated plan for playback. Counters consumed during play never
/// participate in file validation. The file supplies no pointers.
#[repr(C)]
pub struct Recording {
    pub cameras: [Camera; 2],
    pub carry: [u32; 8],
    pub ticks: u32,
    pub states: u32,
    pub map_clocks: u32,
    pub batch_count: u32,
    pub close_tick: u32,
    pub close_in_pause: u8,
    /// A complete, unmarked endpoint. File ownership is checked separately.
    pub complete: u8,
    pub assisted: u8,
    pub custom: u8,
    pub pads: u8,
    pub spawns: u8,
    pub debris: u8,
    pub has_cameras: u8,
    pub has_carry: u8,
    /// Two-player results use an agreed command instead of pilot button latches.
    pub ballot: u8,
    pub close_reason: [u8; 13],
    pub progress: Progress,
    pub archive: [u8; 16],
    pub sha: [u8; 65],
    pub exe: [u8; 65],
    pub batches: [u8; 2048],
}

impl Recording {
    pub fn empty() -> Self {
        Self {
            cameras: [Camera::ORIGINAL; 2],
            carry: [0; 8],
            ticks: 0,
            states: 0,
            map_clocks: 0,
            batch_count: 0,
            close_tick: 0,
            close_in_pause: 0,
            complete: 0,
            assisted: 0,
            custom: 0,
            pads: 0,
            spawns: 0,
            debris: 0,
            has_cameras: 0,
            has_carry: 0,
            ballot: 0,
            close_reason: [0; 13],
            progress: [0; 68],
            archive: [0; 16],
            sha: [0; 65],
            exe: [0; 65],
            batches: [0; 2048],
        }
    }
}

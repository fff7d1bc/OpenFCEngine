//! A camera owns one immutable original draw and a separate arena for
//! wider projections. Failed replacements leave the original intact.
//! Gameplay always sees the original packets. A focused pilot uses the
//! same expanded scene for software and HD.
use super::{BASE, BYTES, Columns, MAX_PACKETS, PilotView, pilot_view, sort::Buckets};
use crate::{
    actors::PLAYER_COUNT,
    geometry::Basis,
    mission::phase::{PHASE, PLAY},
    records::Records,
    render::{
        packet::{BYTES as STRIDE, CURSOR},
        projection::SPLIT,
    },
};
use core::{cell::Cell, ops::Range};
mod actors;
mod compose;
mod depth;
mod effects;
mod mesh;
mod models;
mod restore;
mod terrain;
use super::Impacts;
pub use depth::Occluders;
use depth::Tags;
use effects::Cloud;
pub use models::Attributes;
use restore::Snapshot;

const WORLD_START: u32 = 0x480000;
const WORLD_END: u32 = 0x522000;
use crate::render::RGB565;
use crate::render::packet::{CAPACITY as ORIGINAL_LIMIT, RECORDS};
const MAX_SPLICES: usize = 129;
const MAX_HUD: usize = 7;

// The two packet arrays, camera table and all pose scratch share
// one page-aligned drawing allocation, separate from the simulation.
const MERGED: u32 = BASE + BYTES;
const TABLE: u32 = MERGED + BYTES;
const TABLE_BYTES: u32 = 5 * 5 * 20;
const BASIS: u32 = TABLE + TABLE_BYTES;
const POINTS: u32 = BASIS + 36;
const POINT_BYTES: u32 = 6936;
const INSTANCE: u32 = POINTS + POINT_BYTES;
const VERTICES: u32 = INSTANCE + 128;
const MASKS: u32 = VERTICES + 2048;
const SCRATCH: u32 = (MASKS + 256 - BASE).next_multiple_of(65536);

/// The engine supplies the physical arena and the short-lived camera
/// observers. Geometry, packet selection and publication stay local.
pub trait Display {
    fn allocate(&self, size: u32) -> bool;
    fn clear(&self);
    fn margin(&self) -> i32;
    fn capturing(&self) -> bool;
    fn begin(&self, margin: u32);
    fn finish(&self) -> bool;
    fn terrain(
        &self,
        r: Records<'_>,
        z: u32,
        x: u32,
        table: u32,
        basis: &Basis,
        margin: u32,
    ) -> bool;
    fn decals(&self, r: Records<'_>, z: u32, x: u32, mask: u32, margin: u32);
    fn project(
        &self,
        r: Records<'_>,
        points: u32,
        masks: u32,
        count: u32,
        margin: u32,
        capture: Option<(&Columns, u32, u32)>,
    );
}

struct Validation(Cell<u32>);
impl Validation {
    fn valid(&self, r: Records<'_>, key: u32, bytes: u32) -> bool {
        if key == 0 || bytes == 0 || bytes > 4 * 1024 * 1024 || key > 0x7f000000 - bytes {
            return false;
        }
        self.0.set(self.0.get().wrapping_add(1));
        r.readable(key, bytes as usize)
    }
}

fn playable(r: Records<'_>) -> bool {
    r.u32(PHASE) == PLAY && r.u8(RGB565) != 0
}
fn players(r: Records<'_>) -> bool {
    r.u32(PLAYER_COUNT) == 1 + u32::from(r.u8(SPLIT) != 0)
}
pub fn policy(r: Records<'_>, margin: i32) -> u32 {
    // Terrain precedes the software lock. The transient pitch can be
    // zero here. The presenter checks it just before reading the frame.
    if !playable(r) {
        return 0;
    }
    match (pilot_view(r), r.u8(SPLIT) != 0, margin) {
        (PilotView::Selected, _, _) => super::selected_margin(margin) as u32,
        (PilotView::Shared, true, 128 | 214) | (PilotView::Shared, false, 256 | 427) => {
            margin as u32
        }
        _ => 0,
    }
}
pub fn room(r: Records<'_>, count: u32) -> bool {
    let relative = r.u32(CURSOR).wrapping_sub(BASE);
    count <= MAX_PACKETS && relative <= BYTES - count * STRIDE && relative.is_multiple_of(STRIDE)
}

#[derive(Clone, Copy)]
struct Splice {
    begin: u32,
    end: u32,
    first: u32,
    count: u32,
}
impl Splice {
    const EMPTY: Self = Self {
        begin: 0,
        end: 0,
        first: 0,
        count: 0,
    };
    fn replaced(self) -> u32 {
        (self.end - self.begin) / STRIDE
    }
}

#[derive(Clone, Copy)]
struct Group {
    first: u32,
    end: u32,
    side: i32,
}
impl Group {
    const EMPTY: Self = Self {
        first: 0,
        end: 0,
        side: 0,
    };
}
struct Hud {
    pending: [Group; MAX_HUD],
    used: usize,
    groups: [Group; MAX_HUD],
    count: usize,
}
impl Hud {
    const EMPTY: Self = Self {
        pending: [Group::EMPTY; MAX_HUD],
        used: 0,
        groups: [Group::EMPTY; MAX_HUD],
        count: 0,
    };
}

#[derive(Default)]
struct Counts {
    frames: u32,
    submitted: u32,
    refused: u32,
    models: u32,
    model_packets: u32,
    model_skips: u32,
    articulated: u32,
    with_effects: u32,
    extra_packets: u32,
    glows: u32,
    glow_packets: u32,
}
impl Counts {
    const EMPTY: Self = Self {
        frames: 0,
        submitted: 0,
        refused: 0,
        models: 0,
        model_packets: 0,
        model_skips: 0,
        articulated: 0,
        with_effects: 0,
        extra_packets: 0,
        glows: 0,
        glow_packets: 0,
    };
}

pub struct Camera {
    field: Option<terrain::Field>,
    check: Validation,
    allocated: bool,
    margin: u32,
    original: u32,
    end: u32,
    world: Range<u32>,
    terrain_count: u32,
    changes: [Splice; MAX_SPLICES],
    len: usize,
    used: u32,
    hud: Hud,
    cloud: Cloud,
    tags: Tags,
    model_id: u32,
    attempts: u32,
    columns: Columns,
    snapshot: Snapshot,
    sort: Buckets,
    head: Option<u32>,
    counts: Counts,
}
impl Camera {
    pub const fn new() -> Self {
        Self {
            field: None,
            check: Validation(Cell::new(0)),
            allocated: false,
            margin: 0,
            original: 0,
            end: 0,
            world: 0..0,
            terrain_count: 0,
            changes: [Splice::EMPTY; MAX_SPLICES],
            len: 0,
            used: 0,
            hud: Hud::EMPTY,
            cloud: Cloud::EMPTY,
            tags: Tags::EMPTY,
            model_id: 0,
            attempts: 0,
            columns: Columns {
                clip: [const { Cell::new(0) }; crate::catalogue::models::POINT_CAPACITY as usize],
                captured: Cell::new(0),
            },
            snapshot: Snapshot::EMPTY,
            sort: Buckets::EMPTY,
            head: None,
            counts: Counts::EMPTY,
        }
    }
    #[cfg(feature = "module-tests")]
    pub fn audit(&mut self, full: bool) {
        self.snapshot.configure(full);
    }
    fn refuse(&mut self, reason: &str) {
        if self.counts.refused < 8 {
            crate::log!("wide refused: {reason}");
        }
        self.counts.refused = self.counts.refused.wrapping_add(1);
    }
    fn begin(&mut self, capture: u32) {
        self.field = None;
        self.margin = 0;
        self.world = 0..0;
        self.head = None;
        self.len = 0;
        self.used = 0;
        self.attempts = 0;
        self.model_id = 0;
        self.cloud.count = 0;
        self.tags.begin(capture);
    }
    /// The HUD is already laid out at full width. Only the terrain,
    /// actors and effects between these two cursors share a split origin.
    pub fn world_end(&mut self, r: Records<'_>) {
        self.world.end = r.u32(CURSOR);
    }
    fn append(&mut self, span: Range<u32>, count: u32) {
        self.changes[self.len] = Splice {
            begin: span.start,
            end: span.end,
            first: self.used,
            count,
        };
        self.len += 1;
        self.used += count;
    }
    pub fn impacts(&self, expanded: bool) -> Option<&Impacts> {
        if expanded && self.head.is_none() {
            return None;
        }
        self.tags.impacts(expanded)
    }
    pub fn occluders(&self, expanded: bool) -> &Occluders {
        self.tags.occluders(expanded)
    }
    pub fn fragment(&mut self, packet: u32, link: u32, depths: &[i16]) {
        self.tags.fragment(packet, link, depths);
    }
    pub fn flash(&mut self, r: Records<'_>, first: u32, end: u32, instance: u32, depth: i32) {
        self.tags.flash(r, false, first, end, instance, depth);
    }
    pub fn close(&mut self, display: &impl Display) {
        crate::log!("wide validation checks={} queries=0", self.check.0.get());
        #[cfg(feature = "module-tests")]
        self.snapshot.report();
        let c = &self.counts;
        crate::log!(
            "wide totals frames={} submitted={} refused={} models={} model_packets={} model_skips={} articulated={} models_with_effects={} extra_packets={} glows={} glow_packets={}",
            c.frames,
            c.submitted,
            c.refused,
            c.models,
            c.model_packets,
            c.model_skips,
            c.articulated,
            c.with_effects,
            c.extra_packets,
            c.glows,
            c.glow_packets
        );
        if self.allocated {
            display.clear();
        }
        // Clear ownership and publication counts. Large scratch arrays
        // remain private, and are overwritten before their next read.
        self.begin(0);
        self.allocated = false;
        self.check.0.set(0);
        self.hud = Hud::EMPTY;
        self.counts = Counts::default();
    }
}

//! Both HD backends consume the same camera. Capture a complete immutable
//! snapshot, including the page generations and draw order that pause needs.
//! Each local camera retains its own pages even when the game reuses a slot.
use super::{
    output::FrameResult,
    overlay::{self, Face, FirePass, LightPass, Occlusion},
    packet,
    wide::{self, Impacts},
};
use crate::profile::settings;
use alloc::vec::Vec;
use core::fmt::{self, Write};

mod fades;
mod geometry;
mod impact;
mod lighting;
#[cfg(test)]
mod tests;
mod textures;
mod visibility;
pub use super::camera::{Camera, Draw, LightWalls, Presentation, Texture, Vertex};
use geometry::Packet;
use lighting::Lighting;
use textures::Pages;
use visibility::Surface;

const MAX_DRAWS: usize = wide::MAX_PACKETS as usize;
const MAX_VERTICES: usize = MAX_DRAWS * 6;
const CORNERS: [usize; 6] = [0, 1, 2, 0, 2, 3];
const INDEXED: u8 = 7;
const PACKED: u8 = 3;
const WEDGES: usize = 20;
const LEFT: i32 = 1;
const RIGHT: i32 = 2;

#[derive(Clone, Copy, Default)]
#[repr(C)]
pub struct Stats {
    pub packets: u32,
    pub triangles: u32,
    pub lines: u32,
    pub points: u32,
    pub textures: u32,
    pub uploads: u32,
    pub cache_hits: u32,
    pub skipped: u32,
    pub msaa: u32,
    pub art_uploads: u32,
    pub art_draws: u32,
    pub art_failures: u32,
    pub art_bytes: u32,
    pub art_deferred: u32,
    pub light_sources: u32,
    pub lit_faces: u32,
    pub soft_glows: u32,
    pub missing_details: u32,
    pub refused_address: u32,
    pub reason: Reason,
}
#[derive(Clone, Copy)]
#[repr(transparent)]
pub struct Reason(pub [u8; 160]);
impl Default for Reason {
    fn default() -> Self {
        Self([0; 160])
    }
}
impl Write for Reason {
    fn write_str(&mut self, s: &str) -> fmt::Result {
        let start = self.0.iter().position(|&b| b == 0).unwrap_or(159);
        let count = s.len().min(159 - start);
        self.0[start..start + count].copy_from_slice(&s.as_bytes()[..count]);
        Ok(())
    }
}
impl Stats {
    pub fn refuse(&mut self, va: u32, reason: impl fmt::Display) -> Refusal {
        self.refused_address = va;
        let _ = write!(self.reason, "{reason}");
        Refusal
    }
}
#[derive(Debug)]
pub struct Refusal;
type Result<T = ()> = core::result::Result<T, Refusal>;

impl Presentation {
    pub fn view_width(self) -> i32 {
        if self.view != 0 {
            self.width / 2
        } else {
            self.width
        }
    }
    pub fn source_extent(self) -> i32 {
        if self.view != 0 { 1280 } else { 2560 }
    }
    pub fn scale(self) -> f32 {
        let vertical = self.height as f32 / 1920.;
        if self.aspect == 1 {
            vertical
        } else {
            vertical.min(self.view_width() as f32 / self.source_extent() as f32)
        }
    }
    pub fn preview(self, look: i32, mode: i32) -> Self {
        Self {
            texture_mode: mode,
            details: look & settings::MATERIALS,
            edge_hud: look & settings::HUD,
            surface_shadows: look & settings::SHADOW,
            smooth_textures: look & settings::SMOOTH,
            antialias: look & settings::AA,
            ..self
        }
    }
    pub fn resized(self, width: i32, height: i32) -> Self {
        Self {
            width,
            height,
            aspect: i32::from(i64::from(width) * 3 > i64::from(height) * 4),
            ..self
        }
    }
    pub fn reframe(self, from: Self, draws: &[Draw], original: &[Vertex], out: &mut [Vertex]) {
        // Invert the projection about the local camera centre, leaving the
        // vertical field of view, HUD groups and all shading tags intact.
        let scale = self.height as f64 / from.height as f64;
        let width = self.view_width();
        let old = from.view_width();
        for (src, dst) in original.iter().zip(out.iter_mut()) {
            *dst = *src;
            dst.xy = [
                ((src.xy[0] as f64 - old as f64 * 0.5) * scale + width as f64 * 0.5) as f32,
                (src.xy[1] as f64 * scale) as f32,
            ];
        }
        for d in draws.iter().filter(|d| d.full_view != 0) {
            for i in d.range() {
                out[i].xy[0] = if original[i].xy[0] > 0. {
                    width as f32
                } else {
                    0.
                };
            }
        }
    }
}

impl Draw {
    fn range(self) -> core::ops::Range<usize> {
        self.first as usize..(self.first + self.count) as usize
    }
}

#[derive(Clone, Copy)]
pub struct Terrain<'a> {
    pub base: u32,
    pub faces: &'a [Face],
}
fn slot(va: u32, base: u32) -> Option<usize> {
    let offset = va.checked_sub(base)?;
    offset
        .is_multiple_of(packet::BYTES)
        .then_some((offset / packet::BYTES) as usize)
}
impl Terrain<'_> {
    fn face(&self, va: u32) -> Option<&Face> {
        self.faces.get(slot(va, self.base)?)
    }
}
pub struct Frame<'a> {
    pub display: Presentation,
    pub source_width: i32,
    pub source_height: i32,
    pub serial: u32,
    pub head: u32,
    pub world_begin: u32,
    pub world_end: u32,
    pub radio_image: u32,
    pub casters: Option<&'a [[f32; 8]]>,
    pub terrain: Option<Terrain<'a>>,
    pub occlusion: Option<&'a Occlusion>,
    pub lights: Option<&'a LightPass>,
    pub fire: Option<&'a FirePass>,
    pub impacts: Option<&'a Impacts>,
}
// All packet reads are by value. For large pages the source resolves both
// spans before lending them together, just for comparison and capture.
pub trait Source {
    fn read<const N: usize>(&self, address: u32) -> Option<[u8; N]>;
    fn page(
        &self,
        indices: (u32, usize),
        palette: (u32, usize),
    ) -> core::result::Result<(&[u8], &[u8]), u32>;
    fn originals(&self) -> bool;
    fn original(
        &self,
        sheet: u32,
        pixels: u32,
        indices: &[u8],
        palette: &[u8],
        serial: u64,
        out: &mut [u16],
    ) -> u64;
    fn hud_side(&self, address: u32) -> i32;
    fn shadow(&self, address: u32, count: usize) -> Option<&[overlay::Vertex]>;
}

fn word(bytes: &[u8], offset: usize) -> u32 {
    u32::from_le_bytes(bytes[offset..offset + 4].try_into().unwrap())
}
fn half(bytes: &[u8], offset: usize) -> u16 {
    u16::from_le_bytes(bytes[offset..offset + 2].try_into().unwrap())
}
/// Sorting prepends an empty bucket and two viewport controls. Read the
/// smallest valid prefix for each, including unaligned list nodes.
pub fn split_head(source: &impl Source, head: u32, view: i32) -> Option<u32> {
    if !matches!(view, LEFT | RIGHT) {
        return None;
    }
    const COMMAND: usize = packet::COMMAND as usize;
    const XY: usize = packet::XY as usize;
    let bucket = source.read::<{ COMMAND + 1 }>(head)?;
    if bucket[COMMAND] != 0 {
        return None;
    }
    let extent = source.read::<{ XY + 4 }>(word(&bucket, 0))?;
    if extent[COMMAND] != 8 || word(&extent, XY) != (480 << 16 | 320) {
        return None;
    }
    let origin = source.read::<{ XY + 4 }>(word(&extent, 0))?;
    (origin[COMMAND] == 16 && word(&origin, XY) == if view == RIGHT { 320 } else { 0 })
        .then(|| word(&origin, 0))
}

fn reserve<T>(capacity: usize) -> Option<Vec<T>> {
    let mut v = Vec::new();
    v.try_reserve_exact(capacity).ok()?;
    Some(v)
}
fn filled<T: Default + Clone>(count: usize) -> Option<Vec<T>> {
    let mut v = reserve(count)?;
    v.resize(count, T::default());
    Some(v)
}

// The two cameras share traversal scratch. Full addresses are significant
// even for filtered links. An odd step probes the entire power-of-two table.
const VISIT_BITS: usize = 14;
const SLOTS: usize = 1 << VISIT_BITS;
const _: () = assert!(SLOTS >= 2 * MAX_DRAWS);
struct Traversal {
    address: Vec<u32>,
    occupied: [u32; SLOTS / 32],
    surfaces: Vec<Surface>,
}
impl Traversal {
    fn visit(&mut self, va: u32) -> bool {
        let h = va.wrapping_mul(0x9e3779b1) as usize;
        let mut i = h >> (32 - VISIT_BITS);
        loop {
            let word = &mut self.occupied[i / 32];
            let flag = 1 << (i % 32);
            if *word & flag == 0 {
                *word |= flag;
                self.address[i] = va;
                return true;
            }
            if self.address[i] == va {
                return false;
            }
            i = i.wrapping_add(h | 1) & (SLOTS - 1);
        }
    }
}
struct Mesh {
    vertices: Vec<Vertex>,
    draws: Vec<Draw>,
    order: Vec<u16>,
}
struct Storage {
    result: Camera,
    mesh: Mesh,
    pages: Pages,
    casters: [[f32; 8]; overlay::LIMIT],
    lighting: Lighting,
    wedges: usize,
}
impl Storage {
    // Keep the published camera and uniform arrays at a stable address
    // even if a backend moves its scene. Reserve exactly one owner so
    // allocation failure can select the software fallback.
    fn allocate() -> Option<Vec<Self>> {
        let mut slot = reserve(1)?;
        slot.push(Self {
            result: Camera::default(),
            mesh: Mesh {
                vertices: reserve(MAX_VERTICES)?,
                draws: reserve(MAX_DRAWS)?,
                order: reserve(MAX_DRAWS)?,
            },
            pages: Pages::new()?,
            casters: [[0.; 8]; overlay::LIMIT],
            lighting: Lighting::default(),
            wedges: 0,
        });
        Some(slot)
    }
    fn decode(
        &mut self,
        walk: &mut Traversal,
        source: &impl Source,
        f: &Frame<'_>,
        stats: &mut Stats,
    ) -> Result {
        self.lighting = Lighting::snapshot(f);
        self.pages.begin();
        self.mesh.vertices.clear();
        self.mesh.draws.clear();
        self.mesh.order.clear();
        self.wedges = 0;
        walk.occupied.fill(0);
        walk.surfaces.clear();
        let mut va = f.head;
        let mut nodes = 0;
        while va != 0 {
            if nodes == MAX_DRAWS {
                return Err(stats.refuse(va, "linked traversal capacity"));
            }
            if !walk.visit(va) {
                return Err(stats.refuse(va, "linked traversal cycle"));
            }
            nodes += 1;
            const COMMAND: usize = packet::COMMAND as usize;
            let prefix = source
                .read::<{ COMMAND + 1 }>(va)
                .ok_or_else(|| stats.refuse(va, "unreadable command prefix"))?;
            if prefix[COMMAND] != 0 {
                if va < f.world_begin || (f.world_end != 0 && va >= f.world_end) {
                    stats.skipped += 1;
                } else {
                    let bytes = source
                        .read(va)
                        .ok_or_else(|| stats.refuse(va, "unreadable command"))?;
                    self.packet(source, f, Packet { va, bytes }, stats, &mut walk.surfaces)?;
                }
            }
            va = word(&prefix, 0);
        }
        if self.mesh.draws.is_empty() {
            return Err(stats.refuse(0, "no admitted commands"));
        }
        if f.occlusion.is_some() {
            visibility::order(&walk.surfaces, &mut self.mesh.order);
        }
        let scale = f.display.scale();
        let glows = if self.wedges >= WEDGES {
            fades::glows(f.terrain, &mut self.mesh, scale)
        } else {
            0
        };
        if let Some(impacts) = f.impacts.filter(|p| p.count != 0 && self.wedges != 0) {
            let old = self.mesh.vertices.len();
            self.mesh.impact(impacts, scale);
            stats.triangles += ((self.mesh.vertices.len() - old) / 3) as u32;
        }
        let casters = f
            .casters
            .ok_or_else(|| stats.refuse(0, "shadow count exceeds capacity"))?;
        self.casters[..casters.len()].copy_from_slice(casters);
        if let (Some(fire), Some(terrain)) = (f.fire, f.terrain) {
            fades::fire(fire, terrain, &mut self.mesh, &self.pages, scale);
        }
        let m = &self.mesh;
        self.result = Camera {
            presentation: f.display,
            source_width: f.source_width,
            source_height: f.source_height,
            serial: f.serial,
            vertices: m.vertices.as_ptr(),
            draws: m.draws.as_ptr(),
            textures: self.pages.active.as_ptr(),
            order: if m.order.is_empty() {
                core::ptr::null()
            } else {
                m.order.as_ptr()
            },
            vertex_count: m.vertices.len() as u32,
            draw_count: m.draws.len() as u32,
            texture_count: self.pages.active.len() as u32,
            casters: self.casters.as_ptr(),
            caster_count: casters.len() as u32,
            soft_glows: glows,
            lamps: self.lighting.lamps.as_ptr(),
            lamp_count: self.lighting.count as u32,
            walls: self.lighting.walls(),
            lit_terrain: self.lighting.terrain,
            lit_units: self.lighting.units,
        };
        Ok(())
    }
}
#[derive(PartialEq)]
enum State {
    Empty,
    Pending,
    Single,
    Pair,
}
pub struct Scene {
    main: Vec<Storage>,
    // Allocate on the first split frame. The first camera remains at its
    // own stable address while decoding its partner.
    left: Vec<Storage>,
    walk: Traversal,
    max_size: i32,
    state: State,
}
impl Scene {
    pub fn new(max_size: i32) -> Option<Self> {
        if max_size < 1 {
            return None;
        }
        Some(Self {
            main: Storage::allocate()?,
            left: Vec::new(),
            max_size,
            state: State::Empty,
            walk: Traversal {
                address: filled(SLOTS)?,
                occupied: [0; SLOTS / 32],
                surfaces: reserve(MAX_DRAWS)?,
            },
        })
    }
    pub fn reset(&mut self) {
        self.state = State::Empty;
        self.main[0].pages.reset();
        self.left = Vec::new();
    }
    pub fn camera(&self, view: i32) -> Option<&Camera> {
        match (&self.state, view) {
            (State::Single, 0) | (State::Pair, RIGHT) => Some(&self.main[0].result),
            (State::Pending | State::Pair, LEFT) => Some(&self.left[0].result),
            _ => None,
        }
    }
    pub fn decode(
        &mut self,
        input: Option<(&impl Source, Frame<'_>)>,
        stats: &mut Stats,
    ) -> Result<FrameResult> {
        let pending = self.state == State::Pending;
        self.state = State::Empty;
        let Some((source, f)) = input.filter(|(_, f)| {
            let d = f.display;
            (1..=self.max_size).contains(&d.width)
                && (1..=self.max_size).contains(&d.height)
                && f.source_width > 0
                && f.source_height > 0
                && matches!(d.aspect, 0 | 1)
                && matches!(d.view, 0 | LEFT | RIGHT)
                && (d.view == 0 || d.width & 1 == 0)
        }) else {
            return Err(stats.refuse(0, "invalid frame configuration"));
        };
        match f.display.view {
            LEFT => {
                if self.left.is_empty() {
                    self.left = Storage::allocate()
                        .ok_or_else(|| stats.refuse(0, "second camera allocation failed"))?;
                }
                self.left[0].decode(&mut self.walk, source, &f, stats)?;
                self.state = State::Pending;
                return Ok(FrameResult::Buffered);
            }
            RIGHT => {
                if !pending {
                    return Err(stats.refuse(0, "missing first camera"));
                }
                let left = &self.left[0].result;
                if left.serial != f.serial
                    || left.presentation.width != f.display.width
                    || left.presentation.height != f.display.height
                    || left.source_width != f.source_width
                    || left.source_height != f.source_height
                {
                    return Err(stats.refuse(0, "mismatched camera pair"));
                }
            }
            _ => {}
        }
        self.main[0].decode(&mut self.walk, source, &f, stats)?;
        self.state = if f.display.view == RIGHT {
            State::Pair
        } else {
            State::Single
        };
        Ok(FrameResult::Complete)
    }
}

#[cfg(not(test))]
use crate::render_ffi::decoder::{hypot, sqrt, sqrt64};
#[cfg(test)]
fn sqrt(x: f32) -> f32 {
    x.sqrt()
}
#[cfg(test)]
fn hypot(x: f32, y: f32) -> f32 {
    x.hypot(y)
}
#[cfg(test)]
fn sqrt64(x: f64) -> f64 {
    x.sqrt()
}

// A single zero index inside the UV rectangle is enough to preserve a
// light or fire through the holes of a fence, grate or window.
fn cutout(bounds: [u8; 4], indices: &[u8]) -> bool {
    let [left, top, right, bottom] = bounds.map(usize::from);
    (top..=bottom).any(|y| indices[256 * y + left..=256 * y + right].contains(&0))
}

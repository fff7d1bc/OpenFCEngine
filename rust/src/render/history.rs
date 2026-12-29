//! Pictures age out strictly from the front. That makes the last picture
//! using a texture the natural owner of its pixels. A hit moves the buffers
//! forward, leaving every earlier camera's read-only pointers in place.
//! New revisions get fresh buffers. There is no global page reference count.
use super::camera::{Camera, Draw, LightWalls, Texture, Vertex};
use crate::replay::{Point, transport::RETAIN};
use alloc::{collections::VecDeque, vec::Vec};
use core::ptr;

#[cfg(test)]
mod tests;

pub const SLOTS: usize = 128;
pub const ORIGINAL_BYTES: usize = 640 * 480 * 2;
pub const INDICES: usize = 256 * 256;

#[derive(Clone, Copy, Default)]
#[repr(C)]
pub struct Picture {
    pub tick: u32,
    pub previous: u32,
    pub elapsed: u64,
    pub main: *const Camera,
    pub left: *const Camera,
    pub classic: *const u8,
}

impl Picture {
    pub fn point(&self) -> Point {
        Point {
            tick: self.tick,
            elapsed: self.elapsed,
        }
    }
}

/// A temporary read lease on a single decode. No borrowed address survives
/// capture. Both split-screen cameras have separate texture namespaces.
pub struct Image<'a> {
    pub info: Texture,
    pub indices: &'a [u8],
    pub palette: &'a [u16],
}
pub struct View<'a> {
    pub info: Camera,
    pub vertices: &'a [Vertex],
    pub draws: &'a [Draw],
    pub order: &'a [u16],
    pub casters: &'a [[f32; 8]],
    pub lamps: &'a [[f32; 8]],
    pub walls: &'a [LightWalls],
    pub images: Vec<Image<'a>>,
}
pub enum Capture<'a> {
    Original(&'a [u8]),
    Hd(&'a [View<'a>]),
}

fn bytes<T>(v: &Vec<T>) -> usize {
    v.capacity() * size_of::<T>()
}
fn data<T>(v: &[T]) -> *const T {
    if v.is_empty() {
        ptr::null()
    } else {
        v.as_ptr()
    }
}
pub fn reserve<T>(count: usize) -> Option<Vec<T>> {
    let mut v = Vec::new();
    v.try_reserve_exact(count).ok()?;
    Some(v)
}
fn copy<T: Copy>(source: &[T]) -> Option<Vec<T>> {
    let mut v = reserve(source.len())?;
    v.extend_from_slice(source);
    Some(v)
}

struct Ink {
    indices: Vec<u8>,
    palette: Vec<u16>,
}
impl Ink {
    fn bytes(&self) -> usize {
        bytes(&self.indices) + bytes(&self.palette)
    }
}
struct Page {
    slot: usize,
    revision: u64,
    format: u32,
    ink: Option<Ink>,
}
struct Snapshot {
    camera: Camera,
    vertices: Vec<Vertex>,
    draws: Vec<Draw>,
    order: Vec<u16>,
    casters: Vec<[f32; 8]>,
    lamps: Vec<[f32; 8]>,
    walls: Vec<LightWalls>,
    textures: Vec<Texture>,
}
impl Snapshot {
    fn bytes(&self) -> usize {
        bytes(&self.vertices)
            + bytes(&self.draws)
            + bytes(&self.order)
            + bytes(&self.casters)
            + bytes(&self.lamps)
            + bytes(&self.walls)
            + bytes(&self.textures)
    }
}
#[derive(Default)]
struct Frame {
    picture: Picture,
    original: Vec<u8>,
    views: Vec<Snapshot>,
    pages: Vec<Page>,
}
impl Frame {
    fn bytes(&self) -> usize {
        bytes(&self.original)
            + bytes(&self.views)
            + bytes(&self.pages)
            + self.views.iter().map(Snapshot::bytes).sum::<usize>()
            + self
                .pages
                .iter()
                .filter_map(|p| p.ink.as_ref())
                .map(Ink::bytes)
                .sum::<usize>()
    }

    fn view(&mut self, view: &View<'_>, bank: usize, history: &Frames) -> Option<usize> {
        let mut shared = 0;
        let mut textures = reserve(view.images.len())?;
        let mut used = [false; SLOTS];
        for image in &view.images {
            let mut t = image.info;
            let index = t.slot as usize;
            if core::mem::replace(used.get_mut(index)?, true) {
                return None;
            }
            let slot = bank * SLOTS + index;
            let mut page = Page {
                slot,
                revision: t.revision,
                format: t.format,
                ink: None,
            };
            let old = history.latest(slot);
            if let Some(prior) = old
                && (prior.revision > t.revision
                    || prior.format != t.format
                    || prior.ink.as_ref()?.palette.len() != image.palette.len())
            {
                return None;
            }
            let ink = if let Some(prior) = old.filter(|prior| prior.revision == t.revision) {
                let ink = prior.ink.as_ref()?;
                shared += ink.bytes();
                ink
            } else {
                page.ink.insert(Ink {
                    indices: copy(image.indices)?,
                    palette: copy(image.palette)?,
                })
            };
            t.indices = ink.indices.as_ptr();
            t.palette = ink.palette.as_ptr();
            t.original = ptr::null();
            self.pages.push(page);
            textures.push(t);
        }
        let vertices = copy(view.vertices)?;
        let draws = copy(view.draws)?;
        let order = copy(view.order)?;
        let casters = copy(view.casters)?;
        let lamps = copy(view.lamps)?;
        let walls = copy(view.walls)?;
        let camera = Camera {
            vertices: data(&vertices),
            draws: data(&draws),
            order: data(&order),
            casters: data(&casters),
            lamps: data(&lamps),
            walls: data(&walls),
            textures: data(&textures),
            ..view.info
        };
        self.views.push(Snapshot {
            camera,
            vertices,
            draws,
            order,
            casters,
            lamps,
            walls,
            textures,
        });
        Some(shared)
    }
}

#[derive(Clone, Copy, Default)]
struct Location {
    tick: u32,
    index: usize,
}

pub struct Frames {
    limit: usize,
    allocated: usize,
    rows: VecDeque<Frame>,
    last: [Location; SLOTS * 2],
}

impl Frames {
    pub fn new(limit: usize) -> Option<Self> {
        if limit < size_of::<Self>() {
            return None;
        }
        Some(Self {
            limit,
            allocated: 0,
            rows: VecDeque::new(),
            last: [Location::default(); SLOTS * 2],
        })
    }
    pub fn bytes(&self) -> usize {
        size_of::<Self>() + self.rows.capacity() * size_of::<Frame>() + self.allocated
    }
    fn index(&self, tick: u32) -> Option<usize> {
        self.rows
            .binary_search_by_key(&tick, |row| row.picture.tick)
            .ok()
    }
    pub fn find(&self, tick: u32) -> Option<&Picture> {
        Some(&self.rows.get(self.index(tick)?)?.picture)
    }
    pub fn next(&self, tick: u32) -> Option<&Picture> {
        Some(&self.rows.get(self.index(tick)? + 1)?.picture)
    }
    fn latest(&self, slot: usize) -> Option<&Page> {
        let Location { tick, index } = self.last[slot];
        if tick == 0 {
            return None;
        }
        self.rows.get(self.index(tick)?)?.pages.get(index)
    }
    fn evict(&mut self) {
        if let Some(row) = self.rows.pop_front() {
            for p in &row.pages {
                if self.last[p.slot].tick == row.picture.tick {
                    self.last[p.slot].tick = 0;
                }
            }
            self.allocated -= row.bytes();
        }
    }

    /// A duplicate can arrive without a new camera. Check the clock first.
    pub fn repeat(&self, p: Point) -> Option<bool> {
        if p.tick == 0 {
            return Some(false);
        }
        let last = self.rows.back()?.picture.point();
        if last == p {
            return Some(true);
        }
        (p.tick <= last.tick || p.elapsed < last.elapsed).then_some(false)
    }

    pub fn push(&mut self, p: Point, previous: u32, capture: Capture<'_>) -> Option<()> {
        if let Some(ok) = self.repeat(p) {
            return ok.then_some(());
        }
        let mut frame = Frame {
            picture: Picture {
                tick: p.tick,
                elapsed: p.elapsed,
                previous,
                ..Picture::default()
            },
            ..Frame::default()
        };
        let mut shared = 0;
        match capture {
            Capture::Original(rgb) => {
                if rgb.len() != ORIGINAL_BYTES || rgb.len() > self.limit {
                    return None;
                }
                frame.original = copy(rgb)?;
                frame.picture.classic = frame.original.as_ptr();
            }
            Capture::Hd(views) => {
                if !(1..=2).contains(&views.len()) {
                    return None;
                }
                frame.views = reserve(views.len())?;
                frame.pages = reserve(views.iter().map(|view| view.images.len()).sum())?;
                for (bank, view) in views.iter().enumerate() {
                    shared += frame.view(view, bank, self)?;
                }
                frame.picture.main = &frame.views[0].camera;
                if let Some(left) = frame.views.get(1) {
                    frame.picture.left = &left.camera;
                }
            }
        }
        let fresh = frame.bytes();
        if shared + fresh + size_of::<Self>() + size_of::<Frame>() > self.limit {
            return None;
        }
        // Many tiny pictures can leave a large index. A new picture which
        // alone needs that space forces all older pictures out of history.
        let reset = shared + fresh + size_of::<Self>() + self.rows.capacity() * size_of::<Frame>()
            > self.limit;
        let mut replace = VecDeque::new();
        if reset {
            replace.try_reserve_exact(1).ok()?;
        } else if self.bytes() + fresh + size_of::<Frame>() <= self.limit {
            self.rows.try_reserve_exact(1).ok()?;
        }
        // No allocation or rejection after transferring ownership. Pin each
        // repeated page even when its old frame must be evicted immediately.
        for (index, page) in frame.pages.iter_mut().enumerate() {
            if page.ink.is_none() {
                let old = self.last[page.slot];
                let pos = self
                    .index(old.tick)
                    .expect("a validated page has a live owner");
                page.ink = self.rows[pos].pages[old.index].ink.take();
            }
            self.last[page.slot] = Location {
                tick: p.tick,
                index,
            };
        }
        while let Some(first) = self.rows.front() {
            if !reset
                && self.rows.len() < self.rows.capacity()
                && self.bytes() + fresh <= self.limit
                && p.elapsed - first.picture.elapsed <= RETAIN
            {
                break;
            }
            self.evict();
        }
        if reset {
            self.rows = replace;
        }
        self.allocated += fresh;
        self.rows.push_back(frame);
        Some(())
    }
}

//! C effect callers pass packed vertices from stack arrays or mission
//! pages. Read and write scalar groups without imposing alignment or
//! non-overlap on those buffers.
#[cfg(feature = "module-tests")]
use crate::records::enter;
use crate::render::wide::Columns;
use crate::{geometry::Vec3, render::projection};
use core::cell::Cell;

pub(crate) mod atlas;
pub(crate) mod decoder;
mod effects;
mod gpu;
pub(crate) mod texture;
pub(crate) use effects::Display;
pub(crate) mod hud;
#[cfg(not(feature = "module-tests"))]
mod scene;
pub(crate) use effects::emit;
pub(crate) mod bitmap;
pub(crate) mod camera;
pub(crate) mod display;
mod gl;
pub(crate) mod history;
mod model;
mod overlay;
pub(crate) mod pages;
pub(crate) mod player;
#[cfg(not(feature = "module-tests"))]
pub(crate) mod presentation;
#[cfg(feature = "module-tests")]
pub(crate) mod presentation {
    pub(crate) mod backend;
}
mod shadow;
pub(crate) mod software;
mod sprites;
mod terrain;
pub(crate) mod wide;
#[cfg(not(feature = "module-tests"))]
pub(crate) use crate::render::model::set_uv;
#[cfg(not(feature = "module-tests"))]
pub(crate) use model::pieces;
#[cfg(feature = "module-tests")]
pub(crate) use model::set_uv;

#[cfg(feature = "module-tests")]
unsafe extern "C" {
    fn fc_wide_packet_room() -> i32;
    fn fc_wide_margin() -> i32;
}

// Each packed list has a vertex buffer and one byte per vertex for the
// game clip. Models can also reserve a slice of the second view's masks.
type Capture<'a> = (&'a Columns, u32, u32);

struct Packed<'a> {
    vertices: *mut u8,
    masks: *mut u8,
    margin: Option<u32>,
    capture: Option<Capture<'a>>,
    columns: &'a [Cell<u8>],
}

impl projection::Points for Packed<'_> {
    fn position(&self, index: u32) -> Vec3 {
        // SAFETY: the loop only visits complete vertices.
        unsafe {
            self.vertices
                .add(8 * index as usize)
                .cast::<[i16; 3]>()
                .read_unaligned()
                .map(i32::from)
        }
    }
    fn set_xy(&mut self, index: u32, screen: [i16; 2]) {
        // SAFETY: only the first two fields change. Depth and flags survive.
        unsafe {
            self.vertices
                .add(8 * index as usize)
                .cast::<[i16; 2]>()
                .write_unaligned(screen)
        }
    }
    fn margin(&self) -> u32 {
        #[cfg(not(feature = "module-tests"))]
        return self.margin.unwrap_or(0);
        #[cfg(feature = "module-tests")]
        self.margin.unwrap_or_else(|| {
            // SAFETY: the packed fixture supplies a synchronous override.
            unsafe { fc_wide_margin() as u32 }
        })
    }
    fn begin_columns(&mut self, count: u32) -> Option<u32> {
        let (columns, offset, margin) = self.capture?;
        self.columns = columns.claim(offset, count)?;
        Some(margin)
    }
    fn set_mask(&mut self, index: u32, game: u8, display: Option<u8>) {
        if let Some(code) = display {
            self.columns[index as usize].set(code);
        }
        // SAFETY: the original list has a byte for each vertex.
        unsafe { self.masks.add(index as usize).write(game) }
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_project_points(vertices: *mut u8, masks: *mut u8, count: u32) {
    let mut points = Packed {
        vertices,
        masks,
        margin: None,
        capture: None,
        columns: &[],
    };
    // SAFETY: render thread, live page directory, buffers as specified above.
    unsafe { enter(|r| projection::project(r, &mut points, count)) }
}

pub(crate) fn video(r: crate::records::Records<'_>, actor: crate::actors::Actor) {
    use crate::hud::radio::Speech;
    if Display.destination().on_screen(r, actor) {
        crate::render::video::draw(r, actor, || Display.palette(r));
    }
}

// Stack effects carry their own points and masks. Only meshes in the
// mission projection buffers contribute to the second camera's columns.
pub(crate) fn project(r: crate::records::Records<'_>, points: &mut [[i16; 3]], masks: &mut [u8]) {
    projection::project_slice(r, points, masks, 0);
}

pub(crate) fn project_records(r: crate::records::Records<'_>, points: u32, masks: u32, count: u32) {
    project_mesh(r, points, masks, count, 0, None);
}

fn project_mesh(
    r: crate::records::Records<'_>,
    points: u32,
    masks: u32,
    count: u32,
    margin: u32,
    capture: Option<Capture<'_>>,
) {
    if count == 0 {
        return;
    }
    let mut batch = Packed {
        vertices: r.host_buffer(points, 8 * count as usize),
        masks: r.host_buffer(masks, count as usize),
        margin: Some(margin),
        capture,
        columns: &[],
    };
    projection::project(r, &mut batch, count);
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_check_columns(
    vertices: *mut u8,
    masks: *mut u8,
    count: u32,
    columns: *const Columns,
    margin: u32,
) {
    // SAFETY: the fixture supplies one complete packed list and a
    // separate column capture with the same layout as the renderer.
    unsafe {
        enter(|r| {
            let mut batch = Packed {
                vertices,
                masks,
                margin: Some(0),
                capture: Some((&*columns, 0, margin)),
                columns: &[],
            };
            projection::project(r, &mut batch, count);
        })
    }
}

/// Caller-owned centers belong to the original view.
#[cfg(feature = "module-tests")]
pub(crate) fn glow(
    r: crate::records::Records<'_>,
    point: [i16; 3],
    glow: crate::render::glow::Glow,
) {
    #[cfg(feature = "module-tests")]
    {
        unsafe extern "C" {
            fn fc_wide_running() -> i32;
            fn fc_wide_fan_room(cap: u32) -> i32;
        }
        // SAFETY: the isolated fixture can inject a full private arena.
        if !glow.star && unsafe { fc_wide_running() != 0 && fc_wide_fan_room(glow.cap) == 0 } {
            return;
        }
    }
    glow.draw(r, point);
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_draw_glow(
    style: i32,
    projected: *const [i16; 3],
    primary: u32,
    secondary: u32,
    cap: u32,
    size: u32,
    bias: u32,
    phase: u32,
) {
    let source = crate::render::glow::Glow {
        star: style == 1,
        primary,
        secondary,
        cap,
        size,
        bias,
        phase,
    };
    // SAFETY: C lends three packed coordinates until this draw returns.
    unsafe { enter(|r| glow(r, projected.read_unaligned(), source)) }
}

pub(crate) fn project_point(r: crate::records::Records<'_>, point: &mut [i16; 3]) -> u8 {
    let mut mask = [0];
    project(r, core::slice::from_mut(point), &mut mask);
    mask[0]
}

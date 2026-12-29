//! OpenGL scene owner. GPU names belong to one context. A lost context
//! can still release the decoder and host memory without issuing GL calls.
use super::{
    camera,
    decoder::{self, Frame},
};
use crate::render::{
    atlas::{Page, SHEETS},
    camera::{Camera, TEXTURES, Vertex},
    decoder::{Scene, Stats},
    output::FrameResult,
};
use alloc::{boxed::Box, vec::Vec};
use core::ptr::NonNull;

mod api;
mod draw;
mod images;
#[cfg(feature = "module-tests")]
mod module_tests;
mod program;
mod shaders;
mod state;
mod targets;
mod warm;
#[cfg(not(feature = "module-tests"))]
mod window;
#[cfg(not(feature = "module-tests"))]
pub(super) use window::open;

use api::*;
use draw::Eye;
use images::{Enlarger, Images};
use program::{Diagnostic, Programs};
use state::UNITS;
use targets::{Samples, Target};

struct Commands {
    vao: u32,
    vbo: u32,
    targets: [Target; 2],
    published: usize,
    programs: Programs,
    images: Images,
    samples: Samples,
}

impl Commands {
    fn initialize(&mut self, g: &Api, error: &mut Diagnostic) -> bool {
        if self.programs.get(g, 0, Some(error)).is_none() {
            return false;
        }
        if !self.images.initialize(g) {
            error.set("cannot allocate integer sampler textures");
            return false;
        }
        let attributes = [
            (2, FLOAT, core::mem::offset_of!(Vertex, xy)),
            (2, FLOAT, core::mem::offset_of!(Vertex, uv)),
            (3, FLOAT, core::mem::offset_of!(Vertex, rgb)),
            (1, FLOAT, core::mem::offset_of!(Vertex, row)),
            (4, FLOAT, core::mem::offset_of!(Vertex, shadow.surface)),
            (4, UNSIGNED_BYTE, core::mem::offset_of!(Vertex, shadow.ids)),
            (4, UNSIGNED_BYTE, core::mem::offset_of!(Vertex, bounds)),
            (1, UNSIGNED_SHORT, core::mem::offset_of!(Vertex, lights)),
        ];
        // SAFETY: the active array buffer interprets each final argument
        // as a byte offset within one packed camera vertex.
        unsafe {
            (g.gen_vertex_arrays)(1, &mut self.vao);
            (g.gen_buffers)(1, &mut self.vbo);
            (g.bind_vertex_array)(self.vao);
            (g.bind_buffer)(ARRAY_BUFFER, self.vbo);
            for (i, (lanes, kind, at)) in attributes.into_iter().enumerate() {
                (g.enable_vertex_attrib_array)(i as u32);
                (g.vertex_attrib_pointer)(
                    i as u32,
                    lanes,
                    kind,
                    0,
                    size_of::<Vertex>() as i32,
                    core::ptr::without_provenance(at),
                );
            }
        }
        true
    }

    fn drop_targets(&mut self, g: &Api) {
        self.samples.release(g);
        self.samples.disabled = false;
        for target in &mut self.targets {
            target.release(g);
        }
    }

    fn shutdown(&mut self, g: &Api) {
        self.images.reset(g);
        self.drop_targets(g);
        // SAFETY: shutdown runs with the original context current and
        // consumes every successfully created object exactly once.
        unsafe {
            (g.delete_textures)(UNITS as i32, self.images.standby.as_ptr());
            if self.vbo != 0 {
                (g.delete_buffers)(1, &self.vbo);
            }
            if self.vao != 0 {
                (g.delete_vertex_arrays)(1, &self.vao);
            }
            for p in &self.programs.0 {
                if p.id != 0 {
                    (g.delete_program)(p.id);
                }
            }
        }
    }
}

struct Renderer {
    api: Api,
    commands: Commands,
    scene: NonNull<Scene>,
    retained: Option<i32>,
}

impl Drop for Renderer {
    fn drop(&mut self) {
        // SAFETY: the renderer owns this single decoder independently of
        // the GL context. This also covers abandonment after context loss.
        unsafe { decoder::hd_scene_destroy(self.scene.as_ptr()) }
    }
}

impl Renderer {
    fn new(g: Api, enlarge: Option<Enlarger>, error: &mut Diagnostic) -> Option<Box<Self>> {
        let mut slot = Vec::new();
        slot.try_reserve_exact(1).ok()?;
        // SAFETY: each integer query is a scalar GL context parameter.
        let (major, minor, max) = unsafe {
            (
                g.integer(MAJOR_VERSION),
                g.integer(MINOR_VERSION),
                g.integer(MAX_TEXTURE_SIZE),
            )
        };
        if (major, minor) < (3, 3) {
            error.set("OpenGL3.3 required");
            return None;
        }
        let mut commands = Commands {
            vao: 0,
            vbo: 0,
            targets: Default::default(),
            published: 0,
            programs: Programs::default(),
            images: Images::new(max, enlarge),
            samples: Samples::default(),
        };
        if !g.scoped(|| commands.initialize(&g, error)) {
            commands.shutdown(&g);
            return None;
        }
        let Some(scene) = NonNull::new(decoder::hd_scene_create(max)) else {
            error.set("renderer storage allocation failed");
            commands.shutdown(&g);
            return None;
        };
        slot.push(Self {
            api: g,
            commands,
            scene,
            retained: None,
        });
        // SAFETY: the boxed slice contains exactly one complete renderer.
        Some(unsafe { Box::from_raw(Box::into_raw(slot.into_boxed_slice()).cast()) })
    }

    fn reset(&mut self) {
        self.retained = None;
        self.commands.images.reset(&self.api);
        // SAFETY: no borrowed camera survives a reset.
        unsafe { decoder::hd_scene_reset(self.scene.as_ptr()) }
    }

    fn image(&self) -> u32 {
        self.commands.targets[self.commands.published].texture
    }

    unsafe fn prepare(&mut self, mode: i32, pages: *const Page, s: &mut Stats) {
        // SAFETY: a non-null input is always a complete array of terrain
        // pages, with its source views retained until the call returns.
        if let Some(pages) = unsafe { pages.cast::<[Page; SHEETS]>().as_ref() } {
            unsafe {
                self.commands.images.prepare(&self.api, mode, pages, s);
            }
        }
    }

    /// The caller retains every decoded array through this draw.
    unsafe fn eye(camera: &Camera, style: Option<(i32, i32)>) -> Option<Eye<'_>> {
        // SAFETY: the live decoder or paused replay owns these spans.
        let view = unsafe { camera::borrow(camera) }?;
        if view.textures.iter().any(|t| {
            t.slot as usize >= TEXTURES || (!t.original.is_null() && t.sheet as usize >= SHEETS)
        }) {
            return None;
        }
        let style = style.map_or(camera.presentation, |(look, mode)| {
            camera.presentation.preview(look, mode)
        });
        Some(Eye { view, style })
    }

    fn draw(&mut self, view: i32, style: Option<(i32, i32)>, s: &mut Stats) -> bool {
        // SAFETY: the decoder is read-only throughout the synchronous draw.
        let decoder = unsafe { self.scene.as_ref() };
        let Some(main) = decoder
            .camera(view)
            .and_then(|v| unsafe { Self::eye(v, style) })
        else {
            return false;
        };
        let left = decoder
            .camera(1)
            .and_then(|v| unsafe { Self::eye(v, style) });
        self.commands
            .draw(&self.api, main, left, s, style.is_some())
    }

    unsafe fn frame(&mut self, frame: *const Frame, s: &mut Stats) -> FrameResult {
        // A pending left or failed right submission invalidates previews.
        // Leave the published texture intact until the whole draw succeeds.
        self.retained = None;
        // SAFETY: the owner lends the frame and an exclusive decoder.
        let result = unsafe { decoder::hd_scene_decode(self.scene.as_ptr(), frame, s) };
        if result != FrameResult::Complete {
            return result;
        }
        // SAFETY: a successful decode required a non-null frame.
        let view = unsafe { (*frame).view };
        if !self.draw(view, None, s) {
            return FrameResult::Failed;
        }
        self.retained = Some(view);
        self.commands.published = 1 - self.commands.published;
        FrameResult::Complete
    }

    fn preview(&mut self, look: i32, mode: i32, s: &mut Stats) -> u32 {
        let Some(view) = self.retained else {
            return 0;
        };
        if !(0..5).contains(&mode) || !self.draw(view, Some((look, mode)), s) {
            return 0;
        }
        self.commands.targets[1 - self.commands.published].texture
    }
}

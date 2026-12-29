//! Bridge for the synchronous HD capture and borrowed renderer views.
//! The engine borrows immutable spans from the current visit. A camera
//! never stores a pointer to input or overlay data across submissions.
use super::overlay::{ShadowView, TerrainView};
use crate::render::{
    decoder::{
        self, Camera, Draw, LightWalls, Presentation, Scene, Source, Stats, Terrain, Vertex,
    },
    output::FrameResult,
    overlay::{self, FirePass, LightPass, Occlusion},
    packet,
    wide::Impacts,
};
use alloc::{boxed::Box, vec::Vec};
#[cfg(feature = "module-tests")]
use core::ffi::c_void;
use core::{ptr, slice};

#[cfg(feature = "module-tests")]
pub(super) type Read = unsafe extern "C" fn(*mut c_void, u32, usize) -> *const u8;
type Original = unsafe extern "C" fn(u32, u32, *const u8, *const u8, u64, *mut u16) -> u64;
#[repr(C)]
#[derive(Default)]
pub(crate) struct Frame {
    #[cfg(feature = "module-tests")]
    pub read: Option<Read>,
    #[cfg(feature = "module-tests")]
    pub opaque: *mut c_void,
    pub head: u32,
    pub world_begin: u32,
    pub world_end: u32,
    pub width: i32,
    pub height: i32,
    pub source_width: i32,
    pub source_height: i32,
    pub aspect: i32,
    pub clear_rgba: [u8; 4],
    pub smooth_textures: i32,
    pub antialias: i32,
    pub surface_shadows: i32,
    pub shadows: *const ShadowView,
    pub edge_hud: i32,
    pub hud_side: Option<unsafe extern "C" fn(u32) -> i32>,
    pub occlusion: *const Occlusion,
    pub view: i32,
    pub serial: u32,
    pub original: Option<Original>,
    pub texture_mode: i32,
    pub details: i32,
    pub terrain: *const TerrainView,
    pub lights: *const LightPass,
    pub impacts: *const Impacts,
    pub fire: *const FirePass,
    pub radio_image: u32,
}
const _: () = {
    assert!(size_of::<Vertex>() == 60 && size_of::<Draw>() == 44);
    assert!(size_of::<Stats>() == 236 && size_of::<Presentation>() == 44);
    assert!(size_of::<LightWalls>() == 368);
    #[cfg(feature = "module-tests")]
    if size_of::<usize>() == 8 {
        assert!(
            size_of::<Frame>() == 160
                && size_of::<Camera>() == 152
                && size_of::<decoder::Texture>() == 64
        );
        assert!(
            core::mem::offset_of!(Frame, shadows) == 64 && core::mem::offset_of!(Frame, view) == 96
        );
    }
};

// The presentation pass constructs a Capture. The caller guarantees that
// the optional passes and callbacks remain valid until this call returns.
struct Capture<'a>(&'a Frame);
impl Capture<'_> {
    fn span(&self, address: u32, n: usize) -> *const u8 {
        if address == 0 || n > (u32::MAX - address) as usize {
            return ptr::null();
        }
        #[cfg(feature = "module-tests")]
        {
            let Some(read) = self.0.read else {
                return ptr::null();
            };
            // SAFETY: the fixture supplies this reader and its matching context.
            unsafe { read(self.0.opaque, address, n) }
        }
        #[cfg(not(feature = "module-tests"))]
        {
            if n > 1024 * 1024 {
                return ptr::null();
            }
            // SAFETY: the simulation cannot change the directory or reuse
            // the packet arena during this synchronous scene traversal.
            unsafe { crate::records::enter(|r| r.packet(address, n)) }
        }
    }
    fn input(&self) -> Option<(&Self, decoder::Frame<'_>)> {
        let f = self.0;
        #[cfg(feature = "module-tests")]
        f.read?;
        let display = Presentation {
            width: f.width,
            height: f.height,
            aspect: f.aspect,
            view: f.view,
            clear_rgba: f.clear_rgba,
            smooth_textures: f.smooth_textures,
            antialias: f.antialias,
            surface_shadows: f.surface_shadows,
            edge_hud: f.edge_hud,
            texture_mode: f.texture_mode,
            details: f.details,
        };
        // SAFETY: the optional C passes live throughout this capture.
        // All counts index their respective arrays. A null face pointer
        // does not supply any terrain or light receiver data.
        unsafe {
            // A capture with zero terrain faces can still record a
            // model impact. Lighting alone requires a live face array.
            let pass = f.terrain.as_ref();
            let terrain = pass.map(|v| Terrain {
                base: v.base,
                faces: if v.faces.is_null() {
                    &[]
                } else {
                    slice::from_raw_parts(v.faces, v.count as usize)
                },
            });
            let lights = if pass.is_some_and(|v| !v.faces.is_null()) {
                f.lights.as_ref()
            } else {
                None
            };
            let casters = match f.shadows.as_ref() {
                None => Some(&[][..]),
                Some(pass) => pass.transforms.get(..pass.count as usize),
            };
            Some((
                self,
                decoder::Frame {
                    display,
                    source_width: f.source_width,
                    source_height: f.source_height,
                    serial: f.serial,
                    head: f.head,
                    world_begin: f.world_begin,
                    world_end: f.world_end,
                    radio_image: f.radio_image,
                    casters,
                    terrain,
                    occlusion: f.occlusion.as_ref(),
                    lights,
                    fire: f.fire.as_ref(),
                    impacts: f.impacts.as_ref(),
                },
            ))
        }
    }
}
impl Source for Capture<'_> {
    fn read<const N: usize>(&self, address: u32) -> Option<[u8; N]> {
        let p = self.span(address, N);
        // SAFETY: the byte array has alignment one. Copy the full span
        // before any further calls to the supplied reader.
        (!p.is_null()).then(|| unsafe { p.cast::<[u8; N]>().read() })
    }
    fn page(&self, indices: (u32, usize), palette: (u32, usize)) -> Result<(&[u8], &[u8]), u32> {
        let a = self.span(indices.0, indices.1);
        let b = self.span(palette.0, palette.1);
        if a.is_null() {
            return Err(indices.0);
        }
        if b.is_null() {
            return Err(palette.0);
        }
        // SAFETY: both immutable spans are available for this capture.
        unsafe {
            Ok((
                slice::from_raw_parts(a, indices.1),
                slice::from_raw_parts(b, palette.1),
            ))
        }
    }
    fn originals(&self) -> bool {
        self.0.original.is_some()
    }
    fn original(
        &self,
        sheet: u32,
        pixels: u32,
        indices: &[u8],
        palette: &[u8],
        serial: u64,
        out: &mut [u16],
    ) -> u64 {
        // SAFETY: a complete indexed bank and one writable 256-square
        // bitmap are provided for this synchronous snapshot only.
        unsafe {
            self.0.original.unwrap()(
                sheet,
                pixels,
                indices.as_ptr(),
                palette.as_ptr(),
                serial,
                out.as_mut_ptr(),
            )
        }
    }
    fn hud_side(&self, address: u32) -> i32 {
        // SAFETY: optional observer of the current list node.
        self.0.hud_side.map_or(0, |side| unsafe { side(address) })
    }
    fn shadow(&self, address: u32, count: usize) -> Option<&[overlay::Vertex]> {
        // SAFETY: each populated slot describes this exact triangle
        // or quad in expanded vertex order. Empty slots are null.
        unsafe {
            let pass = self.0.shadows.as_ref()?;
            let off = address.checked_sub(pass.base)?;
            if !off.is_multiple_of(packet::BYTES) {
                return None;
            }
            let p = *pass.packet.get((off / packet::BYTES) as usize)?;
            (!p.is_null()).then(|| slice::from_raw_parts(p, count))
        }
    }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) unsafe extern "C" fn hd_split_head(frame: *const Frame) -> u32 {
    // SAFETY: the caller holds the frame and immutable packet source.
    let Some(f) = (unsafe { frame.as_ref() }) else {
        return 0;
    };
    decoder::split_head(&Capture(f), f.head, f.view).unwrap_or(0)
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn hd_scene_create(max_size: i32) -> *mut Scene {
    let Some(scene) = Scene::new(max_size) else {
        return ptr::null_mut();
    };
    // A one-element boxed slice gives the opaque owner a stable address
    // and lets us report allocation failure to the graphics fallback.
    let mut slot = Vec::new();
    if slot.try_reserve_exact(1).is_err() {
        return ptr::null_mut();
    }
    slot.push(scene);
    Box::into_raw(slot.into_boxed_slice()).cast()
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) unsafe extern "C" fn hd_scene_decode(
    scene: *mut Scene,
    frame: *const Frame,
    stats: *mut Stats,
) -> FrameResult {
    let mut local = Stats::default();
    // SAFETY: the host passes an exclusive scene, optional independent
    // statistics and a synchronous borrowed frame, or null for a refusal.
    unsafe {
        let stats = stats.as_mut().unwrap_or(&mut local);
        *stats = Stats::default();
        let Some(scene) = scene.as_mut() else {
            stats.refuse(0, "missing scene");
            return FrameResult::Refused;
        };
        let source = frame.as_ref().map(Capture);
        scene
            .decode(source.as_ref().and_then(Capture::input), stats)
            .unwrap_or(FrameResult::Refused)
    }
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) unsafe extern "C" fn hd_scene_camera(scene: *const Scene, view: i32) -> *const Camera {
    // SAFETY: the caller retains this owner until the view expires. Only
    // the matching right capture can keep a previously issued view live.
    unsafe { scene.as_ref() }
        .and_then(|s| s.camera(view))
        .map_or(ptr::null(), ptr::from_ref)
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) unsafe extern "C" fn hd_scene_reset(scene: *mut Scene) {
    // SAFETY: the host relinquishes all views before reset.
    if let Some(scene) = unsafe { scene.as_mut() } {
        scene.reset();
    }
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) unsafe extern "C" fn hd_scene_destroy(scene: *mut Scene) {
    if !scene.is_null() {
        // SAFETY: consume the exact boxed slice allocated by create.
        unsafe { drop(Box::from_raw(ptr::slice_from_raw_parts_mut(scene, 1))) }
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn hd_view_width(view: *const Presentation) -> i32 {
    // SAFETY: the caller supplies an initialized presentation.
    unsafe { (*view).view_width() }
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) unsafe extern "C" fn hd_reframe(
    out: *mut Camera,
    buffer: *mut Vertex,
    camera: *const Camera,
    width: i32,
    height: i32,
    look: i32,
    mode: i32,
) {
    // SAFETY: the caller retains the original camera and provides a
    // separate output buffer for all vertices when dimensions change.
    unsafe {
        let mut result = camera.read();
        let original = result.presentation;
        let display = original.preview(look, mode).resized(width, height);
        result.presentation = display;
        if original.width != width || original.height != height {
            if result.vertex_count != 0 {
                let n = result.vertex_count as usize;
                let draws = if result.draw_count == 0 {
                    &[][..]
                } else {
                    slice::from_raw_parts(result.draws, result.draw_count as usize)
                };
                display.reframe(
                    original,
                    draws,
                    slice::from_raw_parts(result.vertices, n),
                    slice::from_raw_parts_mut(buffer, n),
                );
            }
            result.vertices = buffer;
        }
        out.write(result);
    }
}

// Use the same scalar operations as the host renderer, including the
// rounded single-precision hypot used for projected fan measurements.
unsafe extern "C" {
    fn hypotf(x: f32, y: f32) -> f32;
    fn sqrtf(x: f32) -> f32;
    #[link_name = "sqrt"]
    fn root(x: f64) -> f64;
}
pub(crate) fn hypot(x: f32, y: f32) -> f32 {
    // SAFETY: pure scalar C math.
    unsafe { hypotf(x, y) }
}
pub(crate) fn sqrt(x: f32) -> f32 {
    // SAFETY: pure scalar C math.
    unsafe { sqrtf(x) }
}
pub(crate) fn sqrt64(x: f64) -> f64 {
    // SAFETY: pure scalar C math.
    unsafe { root(x) }
}

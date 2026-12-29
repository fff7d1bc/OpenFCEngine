//! The camera finishes each capture synchronously. Publish all views at
//! once, after the last mutation of the terrain, light and receiver lists.
//! C consumes the borrowed faces and vertices before the next capture.
use crate::{
    exclusive::State,
    records::{Records, enter},
    render::{
        overlay::{Face, FirePass, Frame, LIMIT, LightPass, Occlusion, Shadows, Vertex},
        wide::Impacts,
    },
};
use core::ptr;

#[cfg(feature = "module-tests")]
mod module_tests;
#[cfg(not(feature = "module-tests"))]
use super::wide::address;
#[cfg(feature = "module-tests")]
use module_tests::address;

static FRAME: State<Frame> = State::new(Frame::new());
static DEPTH: State<Occlusion> = State::new(Occlusion::new());
static SHADOW: State<Shadows> = State::new(Shadows::new());

pub(super) fn with<T>(f: impl FnOnce(&mut Frame) -> T) -> T {
    FRAME.try_with(f).expect("nested terrain capture")
}

pub(super) fn observe(f: impl FnOnce(&mut Frame)) {
    with(|frame| {
        if frame.active {
            f(frame)
        }
    });
}

#[repr(C)]
pub(crate) struct TerrainView {
    pub(crate) base: u32,
    pub(crate) count: u32,
    pub(crate) faces: *const Face,
}

#[repr(C)]
pub(crate) struct ShadowView {
    pub(crate) transforms: [[f32; 8]; LIMIT],
    pub(crate) count: u32,
    pub(crate) base: u32,
    pub(crate) packet: [*const Vertex; 8192],
}

#[repr(C)]
pub(crate) struct Overlays {
    pub(crate) terrain: TerrainView,
    pub(crate) shadows: ShadowView,
    pub(crate) lights: LightPass,
    pub(crate) fire: FirePass,
    pub(crate) occlusion: *const Occlusion,
    pub(crate) impacts: Impacts,
    pub(crate) has_impacts: i32,
}

const _: () = {
    assert!(size_of::<LightPass>() == 484 && size_of::<FirePass>() == 1540);
    assert!(size_of::<Face>() == 68 && size_of::<Vertex>() == 20);
    assert!(size_of::<Impacts>() == 165128 && size_of::<Occlusion>() == 131076);
    assert!(size_of::<ShadowView>() == 3080 + 8192 * size_of::<*const Vertex>());
};

fn close(
    r: Records<'_>,
    frame: &mut Frame,
    expanded: bool,
    tick: u32,
    out: &mut ShadowView,
) -> bool {
    if !frame.active {
        return false;
    }
    let summary = SHADOW
        .try_with(|work| {
            if !frame.close(r, expanded, work, |key| address(r, key)) {
                return None;
            }
            if work.count != 0 {
                out.base = work.base;
                out.count = work.count as u32;
                out.transforms[..work.count].copy_from_slice(&work.transforms[..work.count]);
                for (dest, vertices) in out.packet.iter_mut().zip(work.packets()) {
                    *dest = vertices.map_or(ptr::null(), |v| v.as_ptr());
                }
            }
            Some((work.receivers, work.count))
        })
        .expect("nested shadow submission");
    let Some((receivers, count)) = summary else {
        return false;
    };
    if tick == 1 || tick.is_multiple_of(1000) {
        crate::log!(
            "terrain shadows tick={} receivers={} casters={} conformed={}",
            tick,
            receivers,
            frame.casters.len(),
            count
        );
    }
    count != 0
}

fn depth(expanded: bool, base: u32, faces: &[Face]) -> *const Occlusion {
    DEPTH
        .try_with(|pass| {
            #[cfg(not(feature = "module-tests"))]
            let visible = super::wide::with(|camera| {
                pass.prepare(base, faces, camera.occluders(expanded).iter())
            });
            #[cfg(feature = "module-tests")]
            let visible = module_tests::depth(pass, expanded, base, faces);
            if visible {
                ptr::from_ref(pass)
            } else {
                ptr::null()
            }
        })
        .expect("nested depth submission")
}

fn prepare(
    r: Records<'_>,
    frame: &mut Frame,
    expanded: bool,
    tick: u32,
    mode: i32,
    out: &mut Overlays,
) {
    out.terrain.count = 0;
    out.shadows.count = 0;
    out.lights.count = 0;
    out.fire.count = 0;
    out.occlusion = ptr::null();
    out.has_impacts = 0;
    if mode != 0
        && let Some((base, faces)) = frame.terrain(expanded, |key| address(r, key))
    {
        out.occlusion = depth(expanded, base, faces);
        // A tactical map still observes depth but needs no dynamic lighting.
        if mode == 2 {
            out.terrain.base = base;
            out.terrain.count = faces.len() as u32;
            super::wide::with(|camera| {
                if let Some(pass) = camera.impacts(expanded) {
                    // SAFETY: the C display provides an independent copy. Its
                    // HUD-side lookup can borrow the wide camera during decoding.
                    unsafe { ptr::copy_nonoverlapping(pass, &raw mut out.impacts, 1) };
                    out.has_impacts = 1;
                }
            });
            if let Some(lights) = frame.fire.lights(r) {
                out.lights = *lights;
            }
            if let Some(fire) = frame.fire.billboards(expanded, |key| address(r, key)) {
                out.fire = *fire;
            }
        }
    }
    close(r, frame, expanded, tick, &mut out.shadows);
    if out.terrain.count != 0 {
        out.terrain.faces = frame.faces(expanded).as_ptr();
    }
}

#[cfg(not(feature = "module-tests"))]
pub(super) fn capture(expanded: bool, tick: u32, mode: i32, out: &mut Overlays) {
    // SAFETY: the active display owns these tables until submit returns.
    unsafe { enter(|r| with(|frame| prepare(r, frame, expanded, tick, mode, out))) }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_prepare_overlays(expanded: i32, tick: u32, mode: i32, out: *mut Overlays) {
    // SAFETY: the display owns the zero-initialized output, the live record
    // directory and the entire synchronous decode on this thread.
    unsafe { enter(|r| with(|frame| prepare(r, frame, expanded != 0, tick, mode, &mut *out))) }
}

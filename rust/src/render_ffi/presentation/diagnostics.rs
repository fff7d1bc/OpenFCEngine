//! Optional replay diagnostics. A requested comparison reuses the same
//! decoded cameras for each art mode without a simulation step or a swap.
use super::*;
use crate::{
    profile::settings::{ACTORS, DYNAMIC},
    render_ffi::decoder::Frame,
};
use alloc::{ffi::CString, string::String, vec::Vec};
use core::ffi::c_ulong;

unsafe extern "C" {
    fn getenv(name: *const c_char) -> *const c_char;
    fn atoi(number: *const c_char) -> i32;
    fn strtoul(number: *const c_char, end: *mut *mut c_char, base: i32) -> c_ulong;
    fn SDL_SaveBMP(surface: *mut Surface, path: *const c_char) -> bool;
    fn SDL_FlipSurface(surface: *mut Surface, flip: i32) -> bool;
}

struct Probe {
    logs: CString,
    shots: Option<Vec<c_ulong>>,
    compare: bool,
}
static PROBE: State<Option<Probe>> = State::new(None);
fn probe<T>(f: impl FnOnce(&Probe) -> T) -> Option<T> {
    PROBE.try_with(|p| p.as_ref().map(f)).flatten()
}
pub(super) fn clear() {
    PROBE.try_with(|p| *p = None);
}
pub(super) fn logging() -> bool {
    probe(|_| ()).is_some()
}
pub(super) fn picked(tick: u32) -> bool {
    probe(|p| {
        p.shots
            .as_ref()
            .is_some_and(|s| s.contains(&(tick as c_ulong)))
    })
    .unwrap_or(false)
}

fn env(name: &CStr) -> Option<CString> {
    // SAFETY: startup reads and copies environment variables synchronously.
    unsafe {
        let value = getenv(name.as_ptr());
        (!value.is_null()).then(|| CStr::from_ptr(value).into())
    }
}
pub(super) unsafe fn configure(
    mut height: i32,
    mut aspect: i32,
    probe: bool,
    logs: *const c_char,
) -> (i32, i32) {
    let Some(test) = probe.then(|| env(c"FC_HD_TEST")).flatten() else {
        return (height, aspect);
    };
    if test.as_c_str() != c"profile" {
        // SAFETY: the owned value is terminated.
        let n = unsafe { atoi(test.as_ptr()) };
        height = n / 10;
        aspect = n % 10;
    }
    let mut compare = false;
    if let Some(texture) = env(c"FC_TEXTURE_TEST") {
        match texture.as_bytes() {
            b"compare" => {
                compare = true;
                set_texture(0)
            }
            [digit] if digit.is_ascii_digit() => set_texture(i32::from(*digit - b'0')),
            _ => {}
        }
    }
    if !logs.is_null() {
        // SAFETY: the caller keeps the log path readable through this call.
        let logs = unsafe { CStr::from_ptr(logs) }.into();
        let shots = env(c"FC_SHOTS").map(|list| {
            let mut values = Vec::new();
            for i in 0..list.as_bytes().len() {
                if i == 0 || list.as_bytes()[i - 1] == b',' {
                    // SAFETY: the suffix still includes the final terminator.
                    let number = unsafe { strtoul(list.as_ptr().add(i), ptr::null_mut(), 10) };
                    values.push(number);
                }
            }
            values
        });
        PROBE.try_with(|p| {
            *p = Some(Probe {
                logs,
                shots,
                compare,
            })
        });
    }
    (height, aspect)
}

pub(super) unsafe fn lights(tick: u32, frame: &Frame, picked: bool) {
    if frame.details & (ACTORS | DYNAMIC) == 0
        || frame.lights.is_null()
        || !probe(|p| p.shots.is_some()).unwrap_or(false)
    {
        return;
    }
    const NAMES: [&str; 9] = [
        "flash", "beacon", "glow", "wide", "trail", "flame", "burn", "laser", "electric",
    ];
    // SAFETY: the caller retains this prepared light pass for the entire draw.
    let lights = unsafe { &*frame.lights };
    for (kind, center, reach, rgb) in lights.samples() {
        let bit = 1 << kind;
        let seen = update(|s| {
            let previous = s.timeline.visit.seen_lamps;
            s.timeline.visit.seen_lamps |= bit;
            previous & bit != 0
        });
        if !picked && seen {
            continue;
        }
        crate::log!(
            "light sample tick={tick} view={} kind={} origin={},{},{} reach={reach:.0} rgb={:.2},{:.2},{:.2}",
            frame.view,
            NAMES[kind],
            center[0],
            center[1],
            center[2],
            rgb[0],
            rgb[1],
            rgb[2]
        );
    }
}
pub(super) fn materials(tick: u32, frame: &Frame, stats: &Stats, previous: u32) {
    if frame.details != 0
        && (stats.soft_glows != 0 || previous == 0)
        && probe(|p| p.shots.as_ref().is_some_and(|s| !s.is_empty())).unwrap_or(false)
    {
        crate::log!(
            "HD details tick={tick} lights={} faces={} glows={}",
            stats.light_sources,
            stats.lit_faces,
            stats.soft_glows
        );
    }
    if stats.art_uploads != 0
        || stats.art_failures != 0
        || (stats.art_draws != 0 && stats.art_draws == state().timeline.visit.draws)
    {
        crate::log!(
            "texture frame={tick} mode={} uploads={} bytes={} draws={} failures={}",
            texture(),
            stats.art_uploads,
            stats.art_bytes,
            stats.art_draws,
            stats.art_failures
        );
    }
}
pub(super) fn refusal(tick: u32, stats: &Stats) {
    let reason = stats.reason.0.split(|&v| v == 0).next().unwrap_or_default();
    let address = stats.refused_address;
    crate::log!(
        "scene fallback tick={tick} packet={address:x} reason={}",
        String::from_utf8_lossy(reason)
    );
    if !logging() {
        return;
    }
    // SAFETY: diagnostics run before the painter reuses the packet list.
    let bytes = unsafe {
        crate::records::enter(|r| {
            let mut packet = [0u8; 56];
            if !r.readable(address, packet.len()) {
                return None;
            }
            r.read_bytes(address, &mut packet);
            Some(packet)
        })
    };
    if let Some(packet) = bytes {
        let mut line = String::new();
        for byte in packet {
            use core::fmt::Write;
            let _ = write!(line, "{byte:02x}");
        }
        crate::log!("scene record={line}");
    }
}

fn save(tick: u32, mode: i32, output: Backend, image: u32) -> bool {
    let Some(mut bytes) = probe(|p| p.logs.as_bytes().to_vec()) else {
        return false;
    };
    use core::fmt::Write;
    let mut name = String::new();
    if mode == 0 {
        let _ = write!(name, "/scene-{tick:07}.bmp");
    } else {
        let _ = write!(name, "/art-{mode}-{tick:07}.bmp");
    }
    bytes.extend_from_slice(name.as_bytes());
    bytes.truncate(2047);
    bytes.push(0);
    let frame = output.read(image);
    if frame.is_null() {
        return false;
    }
    // SAFETY: readback returns a caller-owned bottom-up surface. The save
    // path is terminated and neither SDL operation retains its arguments.
    unsafe {
        let saved = SDL_FlipSurface(frame, 2) && SDL_SaveBMP(frame, bytes.as_ptr().cast());
        SDL_DestroySurface(frame);
        saved
    }
}
pub(super) fn capture(tick: u32, maps: u8, output: Backend) {
    if save(tick, 0, output, output.current_image()) {
        update(|s| s.images = s.images.wrapping_add(1))
    }
    if maps != 0 || !probe(|p| p.compare).unwrap_or(false) {
        return;
    }
    for mode in 1..TEXTURE_MODES {
        let mut stats = Stats::default();
        // SAFETY: the active context and complete cameras stay live through readback.
        let preview = unsafe {
            output.preview.expect("preview")(output.state, appearance(), mode, &mut stats)
        };
        let saved = save(tick, mode, output, preview);
        crate::log!(
            "texture shot={tick} mode={mode} uploads={} bytes={} draws={} failures={} saved={}",
            stats.art_uploads,
            stats.art_bytes,
            stats.art_draws,
            stats.art_failures,
            saved as i32
        );
    }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_scene_report(visit: u32) {
    let (active, t) = update(|s| {
        let old = s.timeline.finish_visit();
        (old.active(s.output.attached()), old)
    });
    let count = t.counts.since(t.previous);
    let v = t.visit;
    crate::log!(
        "visit-render id={visit} target={}x{} active={} wide={} submitted={} shown={} skipped={} expanded={} fitted={}",
        t.target.w,
        t.target.h,
        active as i32,
        t.expanded as i32,
        count.submitted,
        count.shown,
        count.skipped,
        v.expanded,
        count.submitted.wrapping_sub(v.expanded)
    );
    if t.viewer_tick != 0 {
        crate::log!(
            "viewer pictures submitted={} omitted={}",
            t.counts.submitted,
            t.omitted
        )
    }
    if v.pairs != 0 {
        crate::log!(
            "split-render id={visit} pairs={} left-wide={} right-wide={}",
            v.pairs,
            v.left_wide,
            v.right_wide
        )
    }
    if texture() != 0 || v.draws != 0 || v.failures != 0 {
        crate::log!(
            "texture visit={visit} mode={} uploads={} draws={} failures={}",
            texture(),
            v.uploads,
            v.draws,
            v.failures
        );
    }
    if v.deferred != 0 {
        crate::log!("texture deferred visit={visit} draws={}", v.deferred)
    }
    if v.sources != 0 || v.faces != 0 || v.glows != 0 {
        crate::log!(
            "HD details visit={visit} lights={} faces={} glows={}",
            v.sources,
            v.faces,
            v.glows
        );
    }
}

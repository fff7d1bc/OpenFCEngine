//! Original bitmap slots have a single game-thread owner. Release the
//! descriptors only after installation and copying the optional PC art.
use crate::{
    exclusive::State,
    pool::Route,
    pool_ffi::storage,
    records::Records,
    render::atlas::{self, Atlas, BANK, PALETTE, PIXELS, Page, SHEETS},
};
use core::slice;

static STORE: State<Atlas> = State::new(Atlas::new());
fn with<T>(f: impl FnOnce(&mut Atlas) -> T) -> T {
    STORE.try_with(f).expect("nested texture source access")
}
pub(crate) fn reset() {
    with(Atlas::reset);
}
pub(crate) fn enable(enabled: bool) {
    with(|a| a.enable(enabled));
}
pub(crate) fn pages() -> [Page; SHEETS] {
    with(|a| a.pages())
}

pub(crate) fn register(r: Records<'_>, item: u32) {
    let asset = r.u32(item);
    let size = r.u32(item + 32);
    let slot = r.u32(item + 28).wrapping_sub(1);
    let enabled = with(|a| a.forget(slot));
    let bank = storage::allocate(BANK as u32, Route::Low);
    let candidate = atlas::install(r, slot, bank, asset, size);
    if enabled && let Some(upload) = candidate.filter(|u| u.bounded()) {
        // SAFETY: install validated both complete ranges and finished
        // all relocation and palette writes. No release, host callback
        // or mutation of game records occurs during this capture.
        let (image, data) = unsafe {
            (
                slice::from_raw_parts(r.host_buffer(bank, BANK), BANK),
                slice::from_raw_parts(r.host_buffer(asset, size as usize), size as usize),
            )
        };
        with(|a| a.capture(upload, image, data));
    }
    storage::release(item);
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_texture_enable(enabled: i32) {
    enable(enabled != 0);
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_texture_pages(out: *mut Page) {
    // SAFETY: the renderer lends exactly one output per terrain slot.
    unsafe {
        out.cast::<[Page; SHEETS]>().write(pages());
    }
}
#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_texture_original"))]
pub(crate) unsafe extern "C" fn original(
    slot: u32,
    pixels: u32,
    indices: *const u8,
    palette: *const u8,
    known: u64,
    out: *mut u16,
) -> u64 {
    if slot >= SHEETS as u32 || indices.is_null() || palette.is_null() {
        return 0;
    }
    // SAFETY: the decoder passes a complete page and all 64 palette
    // rows. A null output is a serial query. Otherwise the destination
    // is an independent camera-owned 256 by 256 source buffer.
    unsafe {
        let indices = slice::from_raw_parts(indices, PIXELS);
        let palette = slice::from_raw_parts(palette, PALETTE);
        with(|a| {
            let Some((serial, source)) = a.original(slot, pixels, indices, palette) else {
                return 0;
            };
            if serial != known && !out.is_null() {
                out.copy_from_nonoverlapping(source.as_ptr(), PIXELS);
            }
            serial
        })
    }
}

#[cfg(feature = "module-tests")]
mod fixture {
    use super::*;
    use crate::render::atlas::Upload;
    #[unsafe(no_mangle)]
    extern "C" fn fc_check_register_bitmap(item: u32) {
        // SAFETY: the fixture maps both resources and the synthetic bank.
        unsafe {
            crate::records::enter(|r| register(r, item));
        }
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_texture_reset() {
        reset();
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_texture_forget(slot: u32) {
        with(|a| a.forget(slot));
    }
    type Read = unsafe extern "C" fn(u32, usize) -> *const u8;
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_texture_capture(
        slot: u32,
        bank: u32,
        asset: u32,
        size: u32,
        descriptor: u32,
        read: Option<Read>,
    ) {
        let upload = Upload {
            slot,
            bank,
            asset,
            size,
            descriptor,
        };
        if !with(|a| a.forget(slot)) || !upload.bounded() {
            return;
        }
        let Some(read) = read else { return };
        // SAFETY: the closed fixture owns these independent immutable
        // spans for this entire call. Neither reader holds the store.
        unsafe {
            let image = read(bank, BANK);
            if image.is_null() || !upload.matches(slice::from_raw_parts(image, BANK)) {
                return;
            }
            let data = read(asset, size as usize);
            if !data.is_null() {
                with(|a| {
                    a.capture(
                        upload,
                        slice::from_raw_parts(image, BANK),
                        slice::from_raw_parts(data, size as usize),
                    )
                });
            }
        }
    }
}

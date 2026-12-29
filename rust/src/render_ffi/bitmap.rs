//! Menu image files use the same path resolver as the other PC media.
//! The decoder consumes the host stream before returning any atlas key.
use super::display::Host;
use crate::{
    records::Records,
    render::{
        bitmap::{self, Reader},
        display::{self, ACTIVE},
    },
    stdio::Stream,
};
use core::ffi::CStr;

unsafe extern "C" {
    fn fc_game_exit(code: u32);
}

impl Reader for Stream<'_> {
    fn read(&mut self, out: &mut [u8]) -> bool {
        self.read(out)
    }
    fn remaining(&mut self) -> Option<u64> {
        let offset = u64::try_from(self.tell()).ok()?;
        u64::try_from(self.length()?).ok()?.checked_sub(offset)
    }
}

fn string<'a>(r: Records<'_>, key: u32, buf: &'a mut [u8]) -> Option<&'a CStr> {
    let count = buf.len().min(r.remaining(key) as usize);
    r.read_bytes(key, &mut buf[..count]);
    CStr::from_bytes_until_nul(&buf[..count]).ok()
}

fn read(r: Records<'_>, path: u32, list: bool) -> u32 {
    if r.u8(ACTIVE) == 0 {
        return 0;
    }
    let mut buffer = [0; 1024];
    let Some(name) = string(r, path, &mut buffer) else {
        return 0;
    };
    if !list && !bitmap::bitmap_path(name.to_bytes()) {
        return 0;
    }
    let Some(file) = crate::game_files_ffi::input(name) else {
        return 0;
    };
    // SAFETY: the owner closes the stream after this synchronous decode.
    unsafe {
        Stream::borrow(file.as_ptr(), |file| {
            if list {
                bitmap::load_list(r, file, &Host)
            } else {
                bitmap::load(r, file, &Host)
            }
        })
        .unwrap_or(0)
    }
}

pub(crate) fn load(r: Records<'_>, path: u32) -> u32 {
    read(r, path, false)
}
pub(crate) fn load_list(r: Records<'_>, name: u32) -> u32 {
    // Path resolution precedes the display check, even for an inactive screen.
    let path = crate::config::Directory::Game.data(r, name);
    read(r, path, true)
}
pub(crate) fn release(r: Records<'_>, image: u32) {
    bitmap::release(r, image, &Host);
}
pub(crate) fn free_list(r: Records<'_>, list: u32) {
    bitmap::free_list(r, list, &Host);
}
pub(crate) fn at(r: Records<'_>, list: u32, index: u32) -> u32 {
    const TITLE: u32 = 0x48af4c;
    const TEXT: u32 = 0x48af38;
    if r.u8(ACTIVE) == 0 {
        return 0;
    }
    if let Some(image) = bitmap::at(r, list, index) {
        return image;
    }
    let (mut title, mut text) = ([0; 128], [0; 128]);
    let title = string(r, TITLE, &mut title)
        .and_then(|s| s.to_str().ok())
        .unwrap_or("Menu");
    let text = string(r, TEXT, &mut text)
        .and_then(|s| s.to_str().ok())
        .unwrap_or("Invalid image");
    crate::log!("[MessageBox] {}: {}", title, text);
    if cfg!(feature = "module-tests") {
        // SAFETY: the bitmap fixture observes the failed lookup.
        unsafe { fc_game_exit(u32::MAX) };
        0
    } else {
        crate::startup_ffi::exit(r, u32::MAX)
    }
}

pub(crate) fn draw(r: Records<'_>, image: u32, x: i32, y: i32, columns: i32) -> bool {
    let Some(surface) = bitmap::surface(r, image) else {
        return false;
    };
    let width = if columns == 0 {
        surface.layout.width
    } else {
        columns
    };
    display::blit(r, &Host, surface, x, y, width)
}

#[cfg(feature = "module-tests")]
fn records<T>(f: impl for<'a> FnOnce(Records<'a>) -> T) -> T {
    // SAFETY: menu drawing and image lifetime are confined to the game thread.
    unsafe { crate::records::enter(f) }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_bitmap_load(path: u32) -> u32 {
    records(|r| load(r, path))
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_bitmap_release(image: u32) {
    records(|r| release(r, image))
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_bitmap_at(list: u32, index: u32) -> u32 {
    records(|r| at(r, list, index))
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_bitmap_load_list(name: u32) -> u32 {
    records(|r| load_list(r, name))
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_bitmap_free_list(list: u32) {
    records(|r| free_list(r, list))
}

#[cfg(feature = "module-tests")]
#[repr(C)]
struct View {
    pixels: *mut u8,
    width: i32,
    height: i32,
    pitch: i32,
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_bitmap_surface(image: u32, out: *mut View) -> i32 {
    records(|r| {
        let Some(surface) = bitmap::surface(r, image) else {
            return 0;
        };
        let layout = surface.layout;
        let view = View {
            pixels: r.host_buffer(surface.base, layout.bytes() as usize),
            width: layout.width,
            height: layout.height,
            pitch: layout.pitch as i32,
        };
        // SAFETY: the bitmap test supplies one writable view. It reads
        // these pixels before releasing either member of the atlas.
        unsafe { out.write(view) };
        1
    })
}

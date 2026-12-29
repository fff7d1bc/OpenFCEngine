//! The PC display keeps its own logical size. A window copies a clipped
//! client rectangle, while fullscreen can swap the whole pair. The host
//! controls the final output dimensions separately.
use super::{
    RENDERER, RGB565,
    software::{
        BACK_BITS, BACK_PITCH, REQUEST,
        submit::{MODE_BYTES, MODES},
    },
    surface::{Layout, Rect, Storage, Surface},
};
use crate::{
    input::window::{FOCUS, MENU_ACTIVE},
    records::Records,
};
#[cfg(test)]
mod tests;

pub(crate) const ACTIVE: u32 = 0x4a0038;
const SUSPENDED: u32 = 0x4a0044;
const CLIENT: u32 = 0x49fea0;
const REGION: u32 = 0x49fed0;
const LEFT: u32 = 0x49feb0;
const TOP: u32 = 0x49feb4;
const SOURCE_X: u32 = 0x4a0048;
const SOURCE_Y: u32 = 0x4a004c;
const FRONT_BITS: u32 = 0x511f4c;
const FRONT_PITCH: u32 = 0x511f7c;
pub(crate) const FULL: u32 = 0x4a0060;
const SYSTEM: u32 = 0x49fe98;
pub(crate) const WIDTH: u32 = 0x511d18;
pub(crate) const HEIGHT: u32 = 0x511d1c;
const DEPTH: u32 = 0x49fee4;
pub(crate) const GLIDE: u32 = 0x511fa4;
pub(crate) const THRASH: u32 = 0x511fe4;
const ERROR: u32 = 15;
const WINDOW_MODE: u32 = 4;
const WINDOW_WIDTH: u32 = 640;
const WINDOW_HEIGHT: u32 = 480;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct Pair {
    front: Surface,
    back: Surface,
}

#[derive(Clone, Copy)]
pub(crate) struct Display {
    pair: Option<Pair>,
    screen: (i32, i32),
    has_800: bool,
}
impl Display {
    pub const fn new() -> Self {
        Self {
            pair: None,
            screen: (WINDOW_WIDTH as i32, WINDOW_HEIGHT as i32),
            has_800: false,
        }
    }
}

/// A session notification or input poll can re-enter the display. Copy
/// the small state by value and publish any change before notifying.
pub(crate) trait Host: Storage {
    fn state(&self) -> Display;
    fn store(&self, display: Display);
    fn bind(&self, r: Records<'_>, front: Option<Surface>);
    fn publish(&self, r: Records<'_>, front: Surface, flip: bool);
    fn desktop(&self) -> (i32, i32);
    fn present(&self);
    fn unlock(&self);
    fn invalidate(&self, r: Records<'_>);
}

fn software(r: Records<'_>) {
    // The two old device flags can outlive the renderer setting.
    if r.u32(RENDERER) != 0 {
        r.set_u32(RENDERER, 0);
    }
    for key in [GLIDE, THRASH] {
        if r.u8(key) != 0 {
            r.set_u8(key, 0);
        }
    }
}

fn visible(r: Records<'_>) -> bool {
    r.u8(ACTIVE) != 0 && r.u8(SUSPENDED) == 0
}

fn allocate(r: Records<'_>, host: &impl Host, width: i32, height: i32) -> Option<Surface> {
    let layout = Layout::new(width, height)?;
    // Points can extend into later rows. Opaque nibble spans may touch
    // the first pixel after the visible area. Preserve the trailing page.
    let bytes = layout.bytes() + 65536;
    let base = host.allocate(bytes);
    if base == 0 {
        return None;
    }
    r.clear(base, bytes as usize);
    Some(Surface { base, layout })
}

fn clear_locks(r: Records<'_>) {
    for key in [BACK_BITS, FRONT_BITS, BACK_PITCH, FRONT_PITCH] {
        r.set_u32(key, 0);
    }
}

pub(crate) fn close(r: Records<'_>, host: &impl Host) {
    r.set_u8(ACTIVE, 0);
    let mut display = host.state();
    if let Some(pair) = display.pair.take() {
        host.store(display);
        host.bind(r, None);
        host.release(pair.back.base);
        host.release(pair.front.base);
    }
    clear_locks(r);
}

fn open(r: Records<'_>, host: &impl Host, width: i32, height: i32, full: bool) -> bool {
    let mut display = host.state();
    let (w, h) = if full {
        (width, height)
    } else {
        display.screen
    };
    let Some(front) = allocate(r, host, w, h) else {
        return false;
    };
    let Some(back) = allocate(r, host, width, height) else {
        host.bind(r, None);
        host.release(front.base);
        clear_locks(r);
        return false;
    };
    display.screen = (w, h);
    display.pair = Some(Pair { front, back });
    host.store(display);
    r.set_u8(RGB565, 1);
    r.set_u32(FRONT_PITCH, front.layout.pitch);
    r.set_u32(BACK_PITCH, back.layout.pitch);
    host.bind(r, Some(front));
    true
}

pub(crate) fn lock(r: Records<'_>, host: &impl Host) {
    software(r);
    if visible(r)
        && let Some(pair) = host.state().pair
    {
        r.set_u32(BACK_PITCH, pair.back.layout.pitch);
        r.set_u32(BACK_BITS, pair.back.base);
    }
}

pub(crate) fn unlock(r: Records<'_>, host: &impl Host) {
    host.unlock();
    software(r);
    if visible(r) {
        r.set_u32(BACK_BITS, 0);
        r.set_u32(BACK_PITCH, 0);
    }
}

pub(crate) fn fill(r: Records<'_>, host: &impl Host, colour: u32) {
    if visible(r)
        && let Some(pair) = host.state().pair
    {
        pair.front.fill(r, colour as u16);
        host.publish(r, pair.front, false);
    }
}

pub(crate) fn clear_back(r: Records<'_>, host: &impl Host, colour: u32) {
    software(r);
    if visible(r)
        && r.u32(BACK_BITS) == 0
        && let Some(pair) = host.state().pair
    {
        pair.back.fill(r, colour as u16);
    }
}

pub(crate) fn blit(
    r: Records<'_>,
    host: &impl Host,
    source: Surface,
    x: i32,
    y: i32,
    width: i32,
) -> bool {
    if !visible(r) {
        return false;
    }
    if width > 0
        && let Some(pair) = host.state().pair
    {
        let x = x.wrapping_add(r.u32(CLIENT) as i32);
        let y = y.wrapping_add(r.u32(CLIENT + 4) as i32);
        pair.front.copy(
            r,
            x,
            y,
            source,
            Rect {
                x: 0,
                y: 0,
                width,
                height: source.layout.height,
            },
        );
        host.publish(r, pair.front, false);
    }
    true
}

fn copy_client(r: Records<'_>, host: &impl Host, pair: Pair) {
    lock(r, host);
    r.set_u32(FRONT_PITCH, pair.front.layout.pitch);
    r.set_u32(FRONT_BITS, pair.front.base);
    let x = r.u32(REGION);
    let y = r.u32(REGION + 4);
    let area = Rect {
        x: r.u32(SOURCE_X) as i32,
        y: r.u32(SOURCE_Y) as i32,
        width: r.u32(REGION + 8).wrapping_sub(x) as i32,
        height: r.u32(REGION + 12).wrapping_sub(y) as i32,
    };
    pair.front.copy(r, x as i32, y as i32, pair.back, area);
    host.publish(r, pair.front, false);
    r.set_u32(FRONT_BITS, 0);
    r.set_u32(FRONT_PITCH, 0);
    unlock(r, host);
}

pub(crate) fn present(r: Records<'_>, host: &impl Host, clear: bool, colour: u32) -> u32 {
    software(r);
    if r.u8(ACTIVE) == 0 {
        return ERROR;
    }
    if r.u8(SUSPENDED) != 0 {
        return 0;
    }
    host.present();
    let mut display = host.state();
    if let Some(mut pair) = display.pair {
        if r.u8(FULL) != 0 && r.u8(SYSTEM) == 0 {
            core::mem::swap(&mut pair.front, &mut pair.back);
            display.pair = Some(pair);
            host.store(display);
            host.publish(r, pair.front, true);
        } else if r.u8(FOCUS) != 0 {
            copy_client(r, host, pair);
        }
    }
    if clear {
        clear_back(r, host, colour);
    }
    0
}

fn rectangle(r: Records<'_>, at: u32, values: [u32; 4]) {
    for (i, key) in values.into_iter().enumerate() {
        r.set_u32(at + 4 * i as u32, key);
    }
}

fn dimensions(r: Records<'_>, index: u32) -> (u32, u32) {
    let row = MODES.wrapping_add(MODE_BYTES.wrapping_mul(index));
    (r.u32(row), r.u32(row.wrapping_add(4)))
}

fn last(origin: u32, size: u32) -> u32 {
    origin.wrapping_add(size).wrapping_sub(1)
}

pub(crate) fn update_client(r: Records<'_>) {
    software(r);
    if !visible(r) {
        return;
    }
    let mut width = r.u32(WIDTH);
    let mut height = r.u32(HEIGHT);
    let full = r.u8(FULL) != 0;
    if !full {
        r.set_u32(SOURCE_Y, 0);
        r.set_u32(SOURCE_X, 0);
        width = width.min(WINDOW_WIDTH);
        height = height.min(WINDOW_HEIGHT);
    }
    rectangle(r, CLIENT, [0, 0, width, height]);
    if full && r.u8(MENU_ACTIVE) == 0 {
        // Centred fullscreen coordinates include their last pixel.
        let (w, h) = dimensions(r, r.u32(REQUEST));
        let (x, y) = (r.u32(LEFT), r.u32(TOP));
        rectangle(r, REGION, [x, y, last(x, w), last(y, h)]);
    } else {
        rectangle(r, REGION, [0, 0, width, height]);
    }
}

pub(crate) fn setup(
    r: Records<'_>,
    host: &impl Host,
    width: u32,
    height: u32,
    full: u8,
    system: u8,
) -> bool {
    let (w, h) = if width == 0 {
        (r.u32(WIDTH), r.u32(HEIGHT))
    } else {
        (width, height)
    };
    close(r, host);
    r.set_u8(SYSTEM, system);
    if !open(r, host, w as i32, h as i32, full != 0) {
        return false;
    }
    r.set_u8(FULL, full);
    r.set_u32(WIDTH, w);
    r.set_u32(HEIGHT, h);
    r.set_u32(DEPTH, 16);
    r.set_u8(ACTIVE, 1);
    update_client(r);
    // Keep the complete client after setup even while suspended. The
    // source rectangle used for the next copy stays clipped.
    rectangle(r, CLIENT, [0, 0, w, h]);
    host.invalidate(r);
    true
}

pub(crate) fn select(r: Records<'_>, host: &impl Host, full: u8) -> bool {
    let requested = r.u32(REQUEST);
    let limited = requested as i32 > WINDOW_MODE as i32;
    let index = if full == 0 && limited {
        WINDOW_MODE
    } else {
        requested
    };
    let (w, h) = dimensions(r, index);
    if full != 0 {
        r.set_u32(TOP, 0);
        r.set_u32(LEFT, 0);
    }
    // A windowed request inside the desktop limit ignores setup failure.
    setup(r, host, w, h, full, 1) || (full == 0 && !limited)
}

/// The PC driver kept the first 25 results. A nonstandard desktop inside
/// this range added a mode before 800x600 RGB565, pushing it off the list.
fn has_800((w, h): (i32, i32)) -> bool {
    const STANDARD: [(i32, i32); 23] = [
        (640, 480),
        (800, 600),
        (1024, 768),
        (1152, 864),
        (1280, 720),
        (1280, 768),
        (1280, 800),
        (1280, 960),
        (1280, 1024),
        (1360, 768),
        (1366, 768),
        (1440, 900),
        (1600, 900),
        (1600, 1200),
        (1680, 1050),
        (1920, 1080),
        (1920, 1200),
        (2560, 1080),
        (2560, 1440),
        (2560, 1600),
        (3440, 1440),
        (3840, 1600),
        (3840, 2160),
    ];
    !(640..=3840).contains(&w) || !(480..=2160).contains(&h) || STANDARD.contains(&(w, h))
}

pub(crate) fn pick_resolution(r: Records<'_>, host: &impl Host) {
    let index = if r.u32(REQUEST) > 4 && host.state().has_800 {
        5
    } else {
        4
    };
    r.set_u32(REQUEST, index);
}

pub(crate) fn start(r: Records<'_>, host: &impl Host) -> u32 {
    software(r);
    let mode = has_800(host.desktop());
    host.store(Display {
        has_800: mode,
        ..host.state()
    });
    if r.u8(ACTIVE) != 0 || setup(r, host, WINDOW_WIDTH, WINDOW_HEIGHT, r.u8(FULL), 1) {
        0
    } else {
        ERROR
    }
}

pub(crate) fn status(r: Records<'_>) -> u32 {
    software(r);
    if r.u8(ACTIVE) != 0 { 0 } else { ERROR }
}

pub(crate) fn bars(r: Records<'_>, host: &impl Host) {
    if (r.u32(LEFT) != 0 || r.u32(TOP) != 0) && r.u32(RENDERER) == 0 {
        fill(r, host, 0);
    }
}

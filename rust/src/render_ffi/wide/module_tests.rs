//! Standalone examples select compact or whole-world restoration,
//! inject a fan refusal and observe the active packet budget.
use super::{ACTIVE, Host, Ordering, Records, enter, running, wide, with};
use crate::{contacts::Shape, render::wide::Attributes};
use core::sync::atomic::AtomicBool;

static FAILED: AtomicBool = AtomicBool::new(false);
pub(super) fn failed() -> bool {
    FAILED.load(Ordering::Relaxed)
}
pub(super) fn accepted() -> bool {
    !FAILED.swap(false, Ordering::Relaxed)
}
pub(super) fn decals(_: Records<'_>, z: u32, x: u32, mask: u32, margin: u32) {
    unsafe extern "C" {
        fn fc_draw_margin_decals(z: u32, x: u32, mask: u32, margin: u32);
    }
    // SAFETY: this observer receives only a cell and its visibility.
    unsafe { fc_draw_margin_decals(z, x, mask, margin) }
}
#[unsafe(no_mangle)]
extern "C" fn fc_check_restore(full: i32) {
    with(|camera| camera.audit(full != 0));
}
#[unsafe(no_mangle)]
extern "C" fn real_wide_margin() -> i32 {
    ACTIVE.load(Ordering::Relaxed) as i32
}
#[unsafe(no_mangle)]
extern "C" fn real_wide_packet_room() -> i32 {
    reserve(1, true)
}
#[unsafe(no_mangle)]
extern "C" fn real_wide_fan_room(cap: u32) -> i32 {
    reserve(cap, matches!(cap, 4 | 8 | 12 | 16 | 20))
}
fn reserve(cap: u32, valid: bool) -> i32 {
    if !running() {
        return 1;
    }
    // SAFETY: a synchronous observer reads the currently installed cursor.
    let available = !failed() && valid && unsafe { enter(|r| wide::room(r, cap)) };
    if !available {
        FAILED.store(true, Ordering::Relaxed);
    }
    available.into()
}
#[unsafe(no_mangle)]
unsafe extern "C" fn real_wide_model(instance: u32, attributes: *const u8, groups: u32) -> i32 {
    // SAFETY: the fixture supplies one live flag word. Only matched
    // record keys keep their identity. A stack value is copied now.
    unsafe {
        enter(|r| {
            const WORLD: u32 = 0x480000;
            const BYTES: usize = 0x522000 - WORLD as usize;
            let offset = attributes
                .addr()
                .wrapping_sub(r.host_buffer(WORLD, BYTES).addr());
            let flags = if offset <= BYTES - 4 {
                Attributes::Live(WORLD + offset as u32)
            } else if instance >= 4
                && r.readable(instance - 4, 4)
                && r.host_word(instance - 4) == attributes.cast()
            {
                Attributes::Live(instance - 4)
            } else {
                Attributes::Local(attributes.cast::<u32>().read_unaligned())
            };
            with(|camera| camera.model(r, &Host, Shape::at(instance), flags, groups)).into()
        })
    }
}
#[unsafe(no_mangle)]
unsafe extern "C" fn real_wide_cloud(owner: u32, cell: u32, point: *const [i16; 3], flag: u8) {
    if point.is_null() {
        return;
    }
    // SAFETY: a present fixture point contains three packed halfwords.
    unsafe { enter(|r| with(|camera| camera.cloud(r, owner, cell, point.read_unaligned(), flag))) }
}
#[unsafe(no_mangle)]
unsafe extern "C" fn real_wide_glow(owner: u32, point: *const [i16; 3]) -> u32 {
    if point.is_null() {
        return 0;
    }
    // SAFETY: a present fixture point contains three packed halfwords.
    unsafe { enter(|r| with(|camera| camera.glow(r, &Host, owner, point.read_unaligned()))) }
}
#[unsafe(no_mangle)]
extern "C" fn real_wide_flash_depth(first: u32, end: u32, owner: u32, depth: i32) {
    // SAFETY: the fixture still owns the completed fan.
    unsafe { enter(|r| with(|camera| camera.flash(r, first, end, owner, depth))) }
}
#[unsafe(no_mangle)]
unsafe extern "C" fn real_wide_fragment_depth(
    first: u32,
    link: u32,
    points: *const [i16; 4],
    count: u32,
) {
    if points.is_null() || !matches!(count, 3 | 4) {
        return;
    }
    let mut depths = [0; 4];
    for (i, out) in depths[..count as usize].iter_mut().enumerate() {
        // SAFETY: the fixture lends the stated number of packed points.
        *out = unsafe { points.add(i).read_unaligned()[2] };
    }
    with(|camera| camera.fragment(first, link, &depths[..count as usize]));
}

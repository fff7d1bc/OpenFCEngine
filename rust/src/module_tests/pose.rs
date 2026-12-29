//! During a synchronous call a generator may supply its own live pose,
//! including a destination overlapping the source. Never borrow either.
use crate::effects::pose::Placement;
use crate::{effects::pose, records::enter};
use core::ffi::c_void;

#[unsafe(no_mangle)]
extern "C" fn fc_effect_source_pose(owner: u32) -> u32 {
    // SAFETY: the live effect and attachment belong to the current pass.
    unsafe { enter(|r| pose::source_pose(r, owner)) }
}

#[unsafe(no_mangle)]
extern "C" fn fc_init_effect(owner: u32, definition: u32) {
    // SAFETY: the constructor has allocated every field used here.
    unsafe { enter(|r| pose::initialize(r, owner, definition)) }
}

#[unsafe(no_mangle)]
extern "C" fn fc_effect_anchor(source: u32, policy: u32, rotate: i32, link: u32, key: u32) -> u32 {
    // SAFETY: the current owner lends a complete pose for this call.
    unsafe { enter(|r| pose::anchor(r, source, policy, rotate != 0, link, key)) }
}

#[unsafe(no_mangle)]
unsafe extern "C" fn fc_local_socket(model: u32, selector: u8, alternate: u8, point: *mut i32) {
    // SAFETY: the caller accepts exactly three consecutive outputs.
    unsafe {
        enter(|r| {
            pose::socket(r, model, selector, alternate != 0, |i, value| {
                point.add(i).write_unaligned(value)
            })
        })
    }
}

struct Output {
    context: *const u8,
    words: *mut i32,
    width: *mut u16,
    selector: *mut u8,
}

// SAFETY: only fc_refresh_effect_pose builds this view. The placement
// writer visits twelve words, two scalar outputs and the optional
// override bytes. Raw accesses preserve the order of overlapping stores.
impl Placement for Output {
    fn word(&self, i: usize) -> i32 {
        unsafe { self.words.add(i).read_unaligned() }
    }
    fn put(&mut self, i: usize, word: i32) {
        unsafe { self.words.add(i).write_unaligned(word) }
    }
    fn width(&self) -> u16 {
        unsafe { self.width.read_unaligned() }
    }
    fn set_width(&mut self, value: u16) {
        unsafe { self.width.write_unaligned(value) }
    }
    fn selector(&self) -> u8 {
        unsafe { self.selector.read() }
    }
    fn set_selector(&mut self, value: u8) {
        unsafe { self.selector.write(value) }
    }
    fn option(&self, i: usize) -> Option<u8> {
        (!self.context.is_null()).then(|| unsafe { self.context.add(i).read() })
    }
}

#[unsafe(no_mangle)]
unsafe extern "C" fn fc_refresh_effect_pose(
    def: u32,
    parent: u32,
    link: u32,
    context: *const c_void,
    words: *mut i32,
    width: *mut u16,
    selector: *mut u8,
) {
    let mut out = Output {
        context: context.cast(),
        words,
        width,
        selector,
    };
    // SAFETY: the caller owns these records and outputs through refresh.
    unsafe { enter(|r| pose::refresh(r, def, parent, link, &mut out)) }
}

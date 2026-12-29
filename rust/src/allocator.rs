//! General-purpose containers use the same C runtime as the desktop.
//! Game record keys and deterministic reuse stay in the mission arena.
use core::alloc::{GlobalAlloc, Layout};
use core::ffi::c_void;

struct System;

#[cfg_attr(not(test), global_allocator)]
static HOST: System = System;

unsafe extern "C" {
    fn malloc(bytes: usize) -> *mut c_void;
    fn free(ptr: *mut c_void);
    #[cfg(windows)]
    fn _aligned_malloc(bytes: usize, alignment: usize) -> *mut c_void;
    #[cfg(windows)]
    fn _aligned_free(ptr: *mut c_void);
    #[cfg(not(windows))]
    fn posix_memalign(slot: *mut *mut c_void, alignment: usize, bytes: usize) -> i32;
}

// SAFETY: malloc covers at least pointer alignment. Larger alignments are
// powers of two and multiples of pointer size. The same layout supplied
// on release selects the matching allocator family.
unsafe impl GlobalAlloc for System {
    unsafe fn alloc(&self, layout: Layout) -> *mut u8 {
        if layout.align() <= align_of::<usize>() {
            return unsafe { malloc(layout.size()).cast() };
        }
        #[cfg(windows)]
        unsafe {
            _aligned_malloc(layout.size(), layout.align()).cast()
        }
        #[cfg(not(windows))]
        {
            let mut slot = core::ptr::null_mut();
            if unsafe { posix_memalign(&mut slot, layout.align(), layout.size()) } == 0 {
                slot.cast()
            } else {
                core::ptr::null_mut()
            }
        }
    }

    unsafe fn dealloc(&self, ptr: *mut u8, _layout: Layout) {
        #[cfg(windows)]
        if _layout.align() > align_of::<usize>() {
            return unsafe { _aligned_free(ptr.cast()) };
        }
        unsafe { free(ptr.cast()) };
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn growth_preserves_contents_and_requested_alignment() {
        for align in [1, 2, 4, 8, 16, 128, 4096] {
            let layout = Layout::from_size_align(33, align).unwrap();
            // SAFETY: request two valid, nonempty layouts and release the
            // successful reallocation with its new layout.
            unsafe {
                let p = HOST.alloc(layout);
                assert!(!p.is_null());
                p.write_bytes(123, 33);
                let next = HOST.realloc(p, layout, 193);
                assert!(!next.is_null());
                assert_eq!(next.addr() % align, 0);
                assert!(
                    core::slice::from_raw_parts(next, 33)
                        .iter()
                        .all(|&b| b == 123)
                );
                HOST.dealloc(next, Layout::from_size_align(193, align).unwrap());
            }
        }
    }
}

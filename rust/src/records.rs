//! Access to shared mission records during a simulation call.
//!
//! Keys select a page and a byte within its allocation. A field may be
//! unaligned and may cross pages. Never return a reference into the arena.
//! Nested callbacks can release storage and reuse exactly the same key.
use core::{cell::Cell, mem::size_of};
pub(crate) mod storage;

const PAGES: usize = 32768;
#[repr(C)]
#[derive(Clone, Copy)]
struct Page {
    base: *mut u8,
    available: u32,
}

const _: () = {
    assert!(size_of::<Page>() == 16 && core::mem::align_of::<Page>() == 8);
    assert!(core::mem::offset_of!(Page, available) == 8);
};

/// This view carries no borrow of the data on any page. Re-read the
/// directory on every operation, even within a single turn of an actor.
#[derive(Clone, Copy)]
pub struct Records<'call> {
    pages: &'call Directory,
    // Unit tests can run independent missions on different host threads.
    #[cfg(test)]
    pub(crate) scheduler: &'call crate::actors::Scheduler,
    #[cfg(test)]
    pub(crate) pilots: &'call crate::mission::Store,
}

const EMPTY: Page = Page {
    base: core::ptr::null_mut(),
    available: 0,
};

// A view borrows the directory, never a particular entry. A nested call can
// replace the mapping through Cell while earlier views of the directory exist.
type Directory = [Cell<Page>; PAGES];

/// # Safety
/// Called only on the simulation thread. The page directory must remain
/// live during the call. Each mapped page must describe a writable region
/// of at least available initialized bytes beginning at base. A region
/// may be replaced between accesses, never during an access.
#[cfg(not(test))]
pub unsafe fn enter<R>(f: impl for<'call> FnOnce(Records<'call>) -> R) -> R {
    f(Records {
        // SAFETY: the caller guarantees single-threaded record access.
        pages: unsafe { storage::directory() },
    })
}

impl Records<'_> {
    #[inline]
    fn address(self, key: u32, len: usize) -> Option<*mut u8> {
        let index = (key >> 16) as usize;
        if index >= PAGES || len == 0 {
            return None;
        }
        let page = self.pages[index].get();
        let offset = (key & 0xffff) as usize;
        if page.base.is_null() || len > (page.available as usize).saturating_sub(offset) {
            return None;
        }
        Some(page.base.wrapping_add(offset))
    }

    /// The host renderer distinguishes actor flags by their address. Pass
    /// the pointer directly to a synchronous call and never retain it.
    #[cfg(not(test))]
    pub(crate) fn host_word(self, key: u32) -> *const core::ffi::c_void {
        self.address(key, 4).expect("live record word").cast()
    }

    /// A packet may cross pages of one allocation but cannot continue
    /// into a different record even if the two are adjacent.
    #[cfg(not(any(test, feature = "module-tests")))]
    pub(crate) fn packet(self, key: u32, bytes: usize) -> *const u8 {
        self.address(key, bytes)
            .map_or(core::ptr::null(), |p| p.cast_const())
    }

    /// A synchronous render pass needs the original mask address. Each
    /// directory entry records the contiguous bytes left in the same
    /// allocation, including any subsequent pages it owns. Never keep
    /// this pointer across a storage change.
    pub(crate) fn host_buffer(self, key: u32, bytes: usize) -> *mut u8 {
        self.address(key, bytes).expect("live render buffer")
    }

    /// Hand a live nonempty range to the audio uploader. Its packet
    /// keeps the owner block alive until upload has returned.
    #[cfg(not(test))]
    pub(crate) fn audio_bytes(self, key: u32, length: u32) -> *const u8 {
        self.address(key, length.max(1) as usize)
            .expect("live audio packet")
    }

    /// Copy a complete, live range into caller-owned storage. A camera
    /// never retains references to pages across a second draw.
    pub fn read_bytes(self, key: u32, out: &mut [u8]) {
        if out.is_empty() {
            return;
        }
        let source = self
            .address(key, out.len())
            .expect("read outside live record");
        // SAFETY: the directory covers the complete source. Rust's
        // mutable slice is independent of the simulation arena.
        unsafe { core::ptr::copy_nonoverlapping(source, out.as_mut_ptr(), out.len()) }
    }

    /// The archive worker lends bytes only after transferring its buffer
    /// back to the game thread. A short read leaves the old suffix intact.
    pub fn write_bytes(self, key: u32, bytes: &[u8]) {
        if bytes.is_empty() {
            return;
        }
        let destination = self
            .address(key, bytes.len())
            .expect("write outside live record");
        // SAFETY: the source is independent of the arena. The directory
        // covers the full destination, including across page boundaries.
        unsafe { core::ptr::copy_nonoverlapping(bytes.as_ptr(), destination, bytes.len()) }
    }

    /// Bytes left in the region starting at this key, zero for a hole.
    pub fn remaining(self, key: u32) -> u32 {
        let index = (key >> 16) as usize;
        if index >= PAGES {
            return 0;
        }
        let page = self.pages[index].get();
        if page.base.is_null() {
            0
        } else {
            page.available.saturating_sub(key & 0xffff)
        }
    }

    pub fn readable(self, key: u32, len: usize) -> bool {
        self.address(key, len).is_some()
    }

    /// Clear a live part of the arena without lending it to the caller.
    pub fn clear(self, key: u32, length: usize) {
        if length == 0 {
            return;
        }
        let start = self
            .address(key, length)
            .expect("clear outside live game record");
        // SAFETY: address checked the whole writable range. The simulation
        // thread owns the arena, including when a cell array crosses a page.
        unsafe { start.write_bytes(0, length) }
    }

    /// Both record ranges must be live. Insertion and removal of a
    /// free span can slide an overlapping tail in either direction.
    pub fn copy(self, source: u32, target: u32, length: usize) {
        if length == 0 {
            return;
        }
        let from = self
            .address(source, length)
            .expect("copy from missing record");
        let to = self
            .address(target, length)
            .expect("copy into missing record");
        // SAFETY: both full ranges are mapped on the simulation thread.
        // No Rust reference to a byte in either range can escape the view.
        unsafe { core::ptr::copy(from, to, length) }
    }

    // Only the integer accessors below may choose the sizes. All bit
    // patterns are valid. A bad trusted key is fatal, never a zero value.
    #[inline]
    fn read<const N: usize>(self, key: u32) -> [u8; N] {
        let p = self
            .address(key, N)
            .expect("access outside live game record");
        // SAFETY: the N bytes are in the current allocation, and the
        // array has alignment one. No native pointer leaves this module.
        unsafe { p.cast::<[u8; N]>().read() }
    }

    #[inline]
    fn write<const N: usize>(self, key: u32, value: [u8; N]) {
        let p = self
            .address(key, N)
            .expect("write outside live game record");
        // SAFETY: the full range was checked on this thread. No callback
        // or other world access occurs between lookup and store.
        unsafe { p.cast::<[u8; N]>().write(value) }
    }

    pub fn u8(self, key: u32) -> u8 {
        self.read::<1>(key)[0]
    }
    pub fn u16(self, key: u32) -> u16 {
        u16::from_le_bytes(self.read(key))
    }
    pub fn u32(self, key: u32) -> u32 {
        u32::from_le_bytes(self.read(key))
    }
    pub fn set_u8(self, key: u32, x: u8) {
        self.write(key, [x])
    }
    pub fn set_u16(self, key: u32, x: u16) {
        self.write(key, x.to_le_bytes())
    }
    pub fn set_u32(self, key: u32, x: u32) {
        self.write(key, x.to_le_bytes())
    }
}

#[cfg(test)]
pub fn fixture<R>(base: u32, length: usize, f: impl for<'call> FnOnce(Records<'call>) -> R) -> R {
    fixture_regions([(base, length)], f)
}

/// Disjoint image and runtime addresses do not require a large dummy gap.
#[cfg(test)]
pub fn fixture_regions<R, const N: usize>(
    regions: [(u32, usize); N],
    f: impl for<'call> FnOnce(Records<'call>) -> R,
) -> R {
    let mut storage = regions.map(|(_, length)| vec![0u8; length]);
    let pages = vec![Cell::new(EMPTY); PAGES];
    for ((base, length), bytes) in regions.into_iter().zip(&mut storage) {
        assert_eq!(base & 65535, 0);
        let p = bytes.as_mut_ptr();
        for offset in (0..length).step_by(65536) {
            let page = &pages[(base as usize + offset) >> 16];
            assert!(page.get().base.is_null());
            page.set(Page {
                base: p.wrapping_add(offset),
                available: u32::try_from(length - offset).unwrap(),
            });
        }
    }
    f(Records {
        pages: pages.as_slice().try_into().unwrap(),
        scheduler: &crate::actors::Scheduler::new(),
        pilots: &crate::mission::Store::new(),
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn require_backing_for_every_byte() {
        fixture(0x10000, 65539, |r| {
            assert!(!r.readable(0, 1));
            assert!(!r.readable(0x10000, 0));
            assert!(!r.readable(0x1ffff, usize::MAX));
            assert!(!r.readable(0x20000, 4));
            assert!(!r.readable(0x80000000, 1));
            assert!(!r.readable(u32::MAX, 1));
            assert!(r.readable(0x1ffff, 4));
            r.set_u32(0x1ffff, 0xc0adfedc);
            assert_eq!(r.u8(0x1ffff), 0xdc);
            assert_eq!(r.u16(0x20000), 0xadfe);
            r.set_u8(0x20002, 0xaf);
            r.set_u16(0x20000, 0xfade);
            assert_eq!(r.u32(0x1ffff), 0xaffadedc);
            let mut across = [0; 4];
            r.read_bytes(0x1ffff, &mut across);
            assert_eq!(across, [0xdc, 0xde, 0xfa, 0xaf]);
            r.read_bytes(u32::MAX, &mut []);
        });
    }
}

//! Back the world, mission heap and drawing ranges independently. A page
//! describes the rest of *its allocation*, including any following pages.
//! Never join adjacent allocations, even when both keys are valid.
#[cfg(any(test, not(feature = "module-tests")))]
use super::{Cell, PAGES};
use super::{Directory, EMPTY, Page};
use alloc::alloc::{Layout, alloc_zeroed, dealloc};
use core::ptr;

pub const PAGE: u32 = 1 << 16;
pub const WORLD: u32 = 0x480000;
const WORLD_BYTES: u32 = 0x522000 - WORLD;
pub const FIRST_SLAB: u32 = 0x1040_0000;
pub const DRAWING: u32 = 0x7000_0000;
const FIRST: u32 = FIRST_SLAB / PAGE;
const LAST: u32 = DRAWING / PAGE;

// A table is borrowed only while publishing or withdrawing a region.
// No game code can run inside these operations. The C fixtures may
// supply unrelated entries with their own backing buffers.
struct Table<'a>(&'a Directory);

fn layout(bytes: u32) -> Layout {
    // All supported targets have 64-bit addresses. Keep the alignment
    // of the desktop allocator for buffers passed to a device.
    Layout::from_size_align(bytes as usize, align_of::<usize>()).unwrap()
}

impl Table<'_> {
    fn add(&mut self, first: u32, bytes: u32) -> *mut u8 {
        if bytes == 0 {
            return ptr::null_mut();
        }
        let count = bytes.div_ceil(PAGE) as usize;
        let start = first as usize;
        let Some(pages) = self.0.get(start..start + count) else {
            return ptr::null_mut();
        };
        if pages.iter().any(|page| !page.get().base.is_null()) {
            return ptr::null_mut();
        }
        // SAFETY: this layout is nonempty. On failure nothing is published.
        let base = unsafe { alloc_zeroed(layout(bytes)) };
        if !base.is_null() {
            for (i, page) in pages.iter().enumerate() {
                let skip = i as u32 * PAGE;
                page.set(Page {
                    base: base.wrapping_add(skip as usize),
                    available: bytes - skip,
                });
            }
        }
        base
    }
    fn remove(&mut self, first: u32) -> u32 {
        let start = first as usize;
        let page = self.0[start].get();
        if page.base.is_null() {
            return 0;
        }
        let count = page.available.div_ceil(PAGE);
        for entry in &self.0[start..start + count as usize] {
            entry.set(EMPTY);
        }
        // SAFETY: only the start of an allocation made by add reaches
        // here. Its original byte count determines the identical layout.
        unsafe { dealloc(page.base, layout(page.available)) };
        count
    }
    fn map(&mut self, first: u32, bytes: u32) -> bool {
        (FIRST..LAST).contains(&first)
            && bytes.is_multiple_of(PAGE)
            && bytes / PAGE <= LAST - first
            && !self.add(first, bytes).is_null()
    }
    fn unmap(&mut self, first: u32) {
        // A preceding page with another whole page after its own start
        // identifies an interior address, never an allocation boundary.
        if (FIRST..LAST).contains(&first) && self.0[first as usize - 1].get().available <= PAGE {
            self.remove(first);
        }
    }
    fn clear(&mut self) {
        self.remove(LAST);
        self.remove(WORLD / PAGE);
        let mut page = FIRST;
        while page < LAST {
            page += self.remove(page).max(1);
        }
    }
}

#[cfg(not(test))]
pub(crate) use live::*;
#[cfg(not(test))]
mod live {
    use super::*;
    // Only the simulation thread may read mappings or touch their backing
    // allocations. Cell lets a nested callback change individual entries
    // without borrowing the whole array exclusively underneath its caller.
    #[cfg(not(feature = "module-tests"))]
    pub(in crate::records) unsafe fn directory() -> &'static Directory {
        struct World(Directory);
        // SAFETY: the private static is reachable only through this unsafe
        // access. Never expose a thread-safe reference to World or a page.
        unsafe impl Sync for World {}
        static WORLD: World = World([const { Cell::new(EMPTY) }; PAGES]);
        &WORLD.0
    }

    #[cfg(feature = "module-tests")]
    pub(in crate::records) unsafe fn directory() -> &'static Directory {
        // A C fixture supplies its own array of identically laid out entries.
        unsafe extern "C" {
            #[link_name = "fc_record_pages"]
            static DIRECTORY: Directory;
        }
        // SAFETY: the fixture drives synchronous calls on one thread.
        unsafe { &DIRECTORY }
    }

    fn edit<T>(operation: impl FnOnce(&mut Table<'_>) -> T) -> T {
        // No callback can run while publishing or withdrawing an allocation.
        // Serialize writers here, leaving the hot read path lock-free.
        static WRITER: crate::exclusive::State<()> = crate::exclusive::State::new(());
        WRITER
            .try_with(|_| {
                // SAFETY: the writer owns all edits, and any readers are
                // suspended on this same thread until the operation returns.
                let pages = unsafe { directory() };
                operation(&mut Table(pages))
            })
            .expect("concurrent record mapping")
    }

    #[cfg_attr(
        feature = "module-tests",
        unsafe(export_name = "fc_game_storage_begin")
    )]
    pub(crate) extern "C" fn begin() -> *mut u8 {
        edit(|table| table.add(WORLD / PAGE, WORLD_BYTES))
    }
    pub(crate) fn draw(bytes: u32) -> bool {
        edit(|table| !table.add(LAST, bytes).is_null())
    }
    #[cfg_attr(
        feature = "module-tests",
        unsafe(export_name = "fc_game_clear_scratch")
    )]
    pub(crate) extern "C" fn clear_draw() {
        edit(|table| {
            table.remove(LAST);
        })
    }
    pub(crate) fn map(first: u32, bytes: u32) -> bool {
        edit(|table| table.map(first, bytes))
    }
    #[cfg_attr(
        feature = "module-tests",
        unsafe(export_name = "fc_unmap_record_pages")
    )]
    pub(crate) extern "C" fn unmap(first: u32) {
        edit(|table| table.unmap(first))
    }
    #[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_game_storage_end"))]
    pub(crate) extern "C" fn end() {
        edit(|table| table.clear());
        crate::heap_ffi::reset();
    }
    #[cfg(feature = "module-tests")]
    #[unsafe(no_mangle)]
    extern "C" fn fc_map_record_pages(first: u32, bytes: u32) -> i32 {
        map(first, bytes).into()
    }
    #[cfg(feature = "module-tests")]
    #[unsafe(no_mangle)]
    extern "C" fn fc_game_draw_scratch(bytes: u32) -> i32 {
        draw(bytes).into()
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    fn fixture(run: impl FnOnce(&mut Table<'_>)) {
        let pages = vec![Cell::new(EMPTY); PAGES];
        let mut table = Table(pages.as_slice().try_into().unwrap());
        run(&mut table);
        table.clear();
        assert!(
            table
                .0
                .iter()
                .all(|p| p.get().base.is_null() && p.get().available == 0)
        );
    }
    #[test]
    fn caller_and_nested_view_follow_release_reuse_and_world_reset() {
        fixture(|t| {
            let outer = super::super::Records {
                pages: t.0,
                scheduler: &crate::actors::Scheduler::new(),
                pilots: &crate::mission::Store::new(),
            };
            let edge = FIRST_SLAB + PAGE - 1;
            assert!(t.map(FIRST, 2 * PAGE));
            outer.set_u32(edge, 0x1234_5678);
            let nested = super::super::Records {
                pages: t.0,
                ..outer
            };
            assert_eq!(nested.u32(edge), 0x1234_5678);
            t.unmap(FIRST);
            assert!(!outer.readable(edge, 1));
            assert_eq!(nested.remaining(edge), 0);
            assert!(t.map(FIRST, PAGE));
            assert!(t.map(FIRST + 1, PAGE));
            assert!(!outer.readable(edge, 2));
            assert_eq!(outer.u8(edge), 0);
            nested.set_u8(edge, 93);
            assert_eq!(outer.u8(edge), 93);
            t.clear();
            assert!(!outer.readable(edge, 1));
            assert!(t.map(FIRST, 2 * PAGE));
            assert_eq!(outer.u32(edge), 0);
        })
    }

    #[test]
    fn rejects_partial_regions_and_interior_frees() {
        fixture(|t| {
            for (page, length) in [
                (0, PAGE),
                (u32::MAX, PAGE),
                (FIRST - 1, PAGE),
                (LAST, PAGE),
                (LAST - 1, 2 * PAGE),
                (FIRST, 0),
                (FIRST, 1),
                (FIRST, PAGE + 1),
                (FIRST, u32::MAX),
            ] {
                assert!(!t.map(page, length));
                t.unmap(page);
            }
            assert!(t.map(FIRST, 2 * PAGE));
            assert!(t.map(FIRST + 2, PAGE));
            let original = t.0[FIRST as usize].get().base;
            t.unmap(FIRST + 1);
            assert!(!t.map(FIRST + 1, PAGE));
            assert_eq!(t.0[FIRST as usize].get().base, original);
            assert_eq!(
                t.0[FIRST as usize + 1].get().base,
                original.wrapping_add(PAGE as usize)
            );
            assert_eq!(t.0[FIRST as usize + 1].get().available, PAGE);
            t.unmap(FIRST + 2);
            assert!(t.map(FIRST + 2, PAGE));
            t.unmap(FIRST);
            assert!(!t.map(FIRST, PAGE * 3));
            assert!(t.map(FIRST, 2 * PAGE));
            assert!(t.map(LAST - 1, PAGE));
        })
    }
    #[test]
    fn scratch_and_world_keep_the_exact_tail_and_restart_zeroed() {
        fixture(|t| {
            for _ in 0..2 {
                let storage = t.add(WORLD / PAGE, WORLD_BYTES);
                assert!(!storage.is_null());
                assert!(t.add(WORLD / PAGE, WORLD_BYTES).is_null());
                assert!(t.add(LAST, 0).is_null());
                assert!(t.add(LAST, (PAGES as u32 - LAST) * PAGE + 1).is_null());
                assert!(!t.add(LAST, PAGE + 3).is_null());
                assert_eq!(t.0[LAST as usize + 1].get().available, 3);
                assert_eq!(
                    t.0[((WORLD + WORLD_BYTES - 1) / PAGE) as usize]
                        .get()
                        .available,
                    WORLD_BYTES % PAGE
                );
                // SAFETY: this byte belongs to the allocation just installed.
                unsafe {
                    assert_eq!(storage.read(), 0);
                    storage.write(17)
                }
                assert_eq!(t.remove(LAST), 2);
                assert_eq!(t.remove(LAST), 0);
                assert!(!t.add(LAST, 42).is_null());
                t.clear();
                assert!(t.0.iter().all(|page| page.get().base.is_null()));
            }
        })
    }
}

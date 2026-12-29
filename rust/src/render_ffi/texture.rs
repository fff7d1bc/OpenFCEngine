//! The renderer owns the cache file and optional OS digest service.
//! The platform validates and locks the object before exposing any bytes.
#[cfg(feature = "module-tests")]
use crate::render::atlas::scale::{PIXELS, factor};
use crate::{
    exclusive::State,
    render::atlas::{
        cache::{Cache, Identity, Index, Key, Opened, Store},
        scale::Art,
    },
};
#[cfg(feature = "module-tests")]
use core::ffi::CStr;
use core::ffi::{c_char, c_void};
#[cfg(feature = "module-tests")]
use core::slice;

// Rust stores the native handles in the same exclusive session as the
// index. A failed open can still leave a handle for Cache::disable to free.
#[repr(C)]
struct Disk {
    #[cfg(windows)]
    file: *mut c_void,
    #[cfg(windows)]
    algorithm: *mut c_void,
    #[cfg(not(windows))]
    fd: i32,
}
#[cfg(windows)]
// SAFETY: both opaque Windows handles are transferable. Only CACHE
// accesses them, under the same exclusive borrow as the index.
unsafe impl Send for Disk {}
impl Disk {
    const CLOSED: Self = Self {
        #[cfg(windows)]
        file: core::ptr::null_mut(),
        #[cfg(windows)]
        algorithm: core::ptr::null_mut(),
        #[cfg(not(windows))]
        fd: -1,
    };
}

#[repr(C)]
struct Piece<'a> {
    data: *const c_void,
    size: u32,
    borrow: core::marker::PhantomData<&'a [u8]>,
}
impl<'a> Piece<'a> {
    fn of<T, const N: usize>(values: &'a [T; N]) -> Self {
        Self {
            data: values.as_ptr().cast(),
            size: size_of_val(values) as u32,
            borrow: core::marker::PhantomData,
        }
    }
}
unsafe extern "C" {
    fn fc_texture_store_open(
        disk: *mut Disk,
        size: *mut u64,
        folder: *const c_char,
        name: *const c_char,
    ) -> i32;
    fn fc_texture_store_close(disk: *mut Disk);
    fn fc_texture_store_read(disk: *const Disk, offset: u32, data: *mut c_void, size: u32) -> i32;
    fn fc_texture_store_write(
        disk: *const Disk,
        offset: u32,
        data: *const c_void,
        size: u32,
        truncate: i32,
    ) -> i32;
    fn fc_texture_store_digest(
        disk: *const Disk,
        out: *mut u8,
        pieces: *const Piece<'_>,
        count: u32,
    ) -> i32;
}

impl Store for Disk {
    fn open(&mut self) -> Option<Opened> {
        let mut size = 0;
        // SAFETY: size is writable through the synchronous platform call.
        match unsafe {
            fc_texture_store_open(
                self,
                &mut size,
                c"OpenFCEngine".as_ptr(),
                c"WorldTextures.cache".as_ptr(),
            )
        } {
            1 => Some(Opened::Created),
            2 => Some(Opened::Existing(size)),
            _ => None,
        }
    }
    fn close(&mut self) {
        // SAFETY: the cache owns the only open handle, including on failure.
        unsafe { fc_texture_store_close(self) }
    }
    fn tag(&mut self) -> Option<[u8; 16]> {
        let mut tag = [0; 16];
        // SAFETY: a full tag is writable even if the transfer fails.
        (unsafe { fc_texture_store_read(self, 0, tag.as_mut_ptr().cast(), 16) } != 0).then_some(tag)
    }
    fn load(&mut self, index: &mut Index) -> bool {
        // SAFETY: every bit pattern of the integer-only index is valid.
        unsafe {
            fc_texture_store_read(self, 0, (&raw mut *index).cast(), size_of::<Index>() as u32) != 0
        }
    }
    fn save(&mut self, index: &Index, truncate: bool) -> bool {
        // SAFETY: Index has no padding and the host retains no pointer.
        unsafe {
            fc_texture_store_write(
                self,
                0,
                (&raw const *index).cast(),
                size_of::<Index>() as u32,
                i32::from(truncate),
            ) != 0
        }
    }
    fn read(&mut self, offset: u32, pixels: &mut [u16]) -> bool {
        // SAFETY: the caller lends exactly one output square, at most 2 MiB.
        unsafe {
            fc_texture_store_read(
                self,
                offset,
                pixels.as_mut_ptr().cast(),
                size_of_val(pixels) as u32,
            ) != 0
        }
    }
    fn write(&mut self, offset: u32, pixels: &[u16]) -> bool {
        // SAFETY: one complete square remains borrowed through the write.
        unsafe {
            fc_texture_store_write(
                self,
                offset,
                pixels.as_ptr().cast(),
                size_of_val(pixels) as u32,
                0,
            ) != 0
        }
    }
    fn digest(&mut self, binary: &Identity, mode: i32, art: Art<'_>) -> Option<Key> {
        let mut key = [0; 32];
        // A cache hit depends on the executable, filter and all three
        // art views, including the bytes used only for coverage.
        let filter = mode.to_ne_bytes();
        let pieces = [
            Piece::of(binary),
            Piece::of(&filter),
            Piece::of(art.source),
            Piece::of(art.indices),
            Piece::of(art.neutral),
        ];
        // SAFETY: only complete arrays of u8 or u16 are borrowed. The
        // platform consumes them synchronously and writes one 32-byte key.
        (unsafe {
            fc_texture_store_digest(self, key.as_mut_ptr(), pieces.as_ptr(), pieces.len() as u32)
        } != 0)
            .then_some(key)
    }
}

static CACHE: State<(Cache, Disk)> = State::new((Cache::new(), Disk::CLOSED));
pub(crate) fn begin(binary: Option<&[u8]>) {
    let s = CACHE
        .try_with(|(cache, disk)| cache.begin(disk, binary))
        .expect("nested texture cache reset");
    if s.hits != 0 || s.generated != 0 {
        crate::log!(
            "texture cache hits={} generated={} stored={} rejected={} unavailable={}",
            s.hits,
            s.generated,
            s.stored,
            s.rejected,
            i32::from(s.unavailable)
        );
    }
}

pub(crate) fn enlarge(out: &mut [u16], art: Art<'_>, mode: i32) -> bool {
    CACHE
        .try_with(|(cache, disk)| cache.enlarge(disk, out, art, mode))
        .expect("nested texture cache request")
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_texture_cache_begin(binary: *const c_char) {
    // SAFETY: the renderer lends a terminated executable identity or null.
    begin((!binary.is_null()).then(|| unsafe { CStr::from_ptr(binary) }.to_bytes()));
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_texture_cache_end() {
    begin(None)
}

#[cfg(feature = "module-tests")]
unsafe fn reconstruct(
    dst: *mut u16,
    source: *const u16,
    indices: *const u8,
    neutral: *const u8,
    mode: i32,
    cached: bool,
) -> i32 {
    let scale = factor(mode);
    if scale < 2 {
        return 0;
    }
    let n = PIXELS * scale * scale;
    // SAFETY: the fixtures lend complete nonoverlapping views. The
    // output can be fresh malloc storage, so initialize it before making
    // a Rust slice. No platform call retains any of these addresses.
    let (out, art) = unsafe {
        dst.write_bytes(0, n);
        (
            slice::from_raw_parts_mut(dst, n),
            Art {
                source: &*source.cast(),
                indices: &*indices.cast(),
                neutral: &*neutral.cast(),
            },
        )
    };
    if cached {
        i32::from(enlarge(out, art, mode))
    } else {
        art.enlarge(out, mode);
        0
    }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_art_enlarge(
    dst: *mut u16,
    source: *const u16,
    indices: *const u8,
    neutral: *const u8,
    mode: i32,
) {
    // SAFETY: the uncached fixture supplies one complete independent output.
    unsafe {
        reconstruct(dst, source, indices, neutral, mode, false);
    }
}
// The isolated GPU startup fixture reserves the public name for a trap.
#[cfg(feature = "module-tests")]
#[unsafe(export_name = "fc_check_texture_cache_enlarge")]
unsafe extern "C" fn fc_texture_cache_enlarge(
    dst: *mut u16,
    source: *const u16,
    indices: *const u8,
    neutral: *const u8,
    mode: i32,
) -> i32 {
    // SAFETY: the preparation call supplies the same fixed-size views.
    unsafe { reconstruct(dst, source, indices, neutral, mode, true) }
}

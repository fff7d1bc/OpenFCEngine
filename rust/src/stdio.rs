//! Borrow a seekable binary stream owned by the host. Read sizes
//! and positions use byte offsets. The owner remains responsible for close.
use core::{
    ffi::{c_int, c_void},
    fmt,
    marker::PhantomData,
    ptr::NonNull,
};

unsafe extern "C" {
    fn fgets(buf: *mut u8, size: c_int, file: *mut c_void) -> *mut u8;
    fn fwrite(data: *const u8, size: usize, count: usize, file: *mut c_void) -> usize;
    fn fflush(file: *mut c_void) -> c_int;
    fn fread(out: *mut u8, size: usize, count: usize, file: *mut c_void) -> usize;
    #[cfg_attr(windows, link_name = "_fseeki64")]
    fn fseek(file: *mut c_void, offset: i64, origin: c_int) -> c_int;
    #[cfg_attr(windows, link_name = "_ftelli64")]
    fn ftell(file: *mut c_void) -> i64;
}

/// A fixed host buffer. Keep one byte for the NUL terminator.
pub struct Text<'a>(pub &'a mut [u8]);
impl fmt::Write for Text<'_> {
    fn write_str(&mut self, s: &str) -> fmt::Result {
        if s.len() >= self.0.len() {
            return Err(fmt::Error);
        }
        let (head, rest) = core::mem::take(&mut self.0).split_at_mut(s.len());
        head.copy_from_slice(s.as_bytes());
        self.0 = rest;
        Ok(())
    }
}

pub struct Stream<'a> {
    file: NonNull<c_void>,
    lifetime: PhantomData<&'a mut ()>,
}

impl Stream<'_> {
    /// The host guarantees a valid FILE opened on the same runtime for the
    /// duration of this call. The typed handle cannot escape the closure.
    pub unsafe fn borrow<T>(
        file: *mut c_void,
        use_file: impl for<'a> FnOnce(&mut Stream<'a>) -> T,
    ) -> Option<T> {
        let file = NonNull::new(file)?;
        Some(use_file(&mut Stream {
            file,
            lifetime: PhantomData,
        }))
    }
    pub fn read(&mut self, out: &mut [u8]) -> bool {
        // SAFETY: the slice allows exactly len writable bytes for this call.
        unsafe { fread(out.as_mut_ptr(), 1, out.len(), self.file.as_ptr()) == out.len() }
    }
    /// One physical line, including its newline. The replay parser
    /// rejects partial or NUL-terminated lines before using any field.
    pub fn line(&mut self, buf: &mut [u8]) -> Option<usize> {
        let len = c_int::try_from(buf.len()).ok()?;
        // SAFETY: fgets is bounded by the writable slice, including NUL.
        if len < 2 || unsafe { fgets(buf.as_mut_ptr(), len, self.file.as_ptr()) }.is_null() {
            return None;
        }
        buf.iter().position(|&b| b == 0)
    }
    pub fn write(&mut self, data: &[u8]) -> bool {
        // SAFETY: the source slice is live throughout the synchronous write.
        unsafe { fwrite(data.as_ptr(), 1, data.len(), self.file.as_ptr()) == data.len() }
    }
    pub fn flush(&mut self) -> bool {
        // SAFETY: the call flushes only this borrowed output stream.
        unsafe { fflush(self.file.as_ptr()) == 0 }
    }
    pub fn tell(&self) -> i64 {
        // SAFETY: a live stream with 64-bit file positions on each desktop target.
        unsafe { ftell(self.file.as_ptr()) }
    }
    pub fn seek(&mut self, offset: i64) -> bool {
        // SAFETY: SEEK_SET uses an absolute byte offset on this binary stream.
        unsafe { fseek(self.file.as_ptr(), offset, 0) == 0 }
    }
    pub fn length(&mut self) -> Option<i64> {
        let saved = self.tell();
        // SAFETY: SEEK_END with zero offset measures the regular file.
        if saved < 0 || unsafe { fseek(self.file.as_ptr(), 0, 2) } != 0 {
            return None;
        }
        let end = self.tell();
        self.seek(saved).then_some(end)
    }
}

//! One write per diagnostic, including the newline. A log message should
//! still work if the host is out of memory or its log file is unavailable.
use core::fmt::{self, Write};

struct Line {
    bytes: [u8; 2048],
    used: usize,
}

impl Write for Line {
    fn write_str(&mut self, text: &str) -> fmt::Result {
        let room = self.bytes.len() - self.used - 1;
        let n = text.floor_char_boundary(room.min(text.len()));
        self.bytes[self.used..self.used + n].copy_from_slice(&text.as_bytes()[..n]);
        self.used += n;
        if n == text.len() {
            Ok(())
        } else {
            Err(fmt::Error)
        }
    }
}

fn line(args: fmt::Arguments<'_>, sink: impl FnOnce(&[u8])) {
    let mut buffer = Line {
        bytes: [0; 2048],
        used: 0,
    };
    let _ = buffer.write_fmt(args);
    buffer.bytes[buffer.used] = b'\n';
    sink(&buffer.bytes[..=buffer.used]);
}

#[cfg(not(test))]
pub(crate) fn report(args: fmt::Arguments<'_>) {
    emit(args, true);
}

/// Continue a line the host is assembling in several calls.
#[cfg(not(test))]
pub(crate) fn fragment(args: fmt::Arguments<'_>) {
    emit(args, false);
}

#[cfg(not(test))]
fn emit(args: fmt::Arguments<'_>, newline: bool) {
    #[cfg(not(feature = "module-tests"))]
    unsafe extern "C" {
        fn fc_write_log(line: *const u8, n: usize);
    }
    // A standalone caller links no desktop services. Its parent captures
    // stderr through descriptor 2 on both platforms.
    #[cfg(all(feature = "module-tests", not(windows)))]
    unsafe extern "C" {
        fn write(fd: i32, line: *const u8, n: usize) -> isize;
    }
    #[cfg(all(feature = "module-tests", windows))]
    unsafe extern "C" {
        fn _write(fd: i32, line: *const u8, n: u32) -> i32;
    }
    line(args, |bytes| {
        let bytes = if newline {
            bytes
        } else {
            &bytes[..bytes.len() - 1]
        };
        // SAFETY: the sink consumes the bounded slice synchronously.
        unsafe {
            #[cfg(not(feature = "module-tests"))]
            fc_write_log(bytes.as_ptr(), bytes.len());
            #[cfg(all(feature = "module-tests", not(windows)))]
            let _ = write(2, bytes.as_ptr(), bytes.len());
            #[cfg(all(feature = "module-tests", windows))]
            let _ = _write(2, bytes.as_ptr(), bytes.len() as u32);
        }
    });
}

#[macro_export]
macro_rules! log {
    ($($arg:tt)*) => {{
        #[cfg(not(test))]
        $crate::console::report(format_args!($($arg)*));
        #[cfg(test)]
        std::eprintln!($($arg)*);
    }};
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn one_write_with_a_complete_last_character_and_newline() {
        line(format_args!("custom selection={} count={}", 2, 3), |out| {
            assert_eq!(out, b"custom selection=2 count=3\n")
        });
        let long = "λ".repeat(1500);
        line(format_args!("{long}"), |out| {
            assert_eq!(out.len(), 2047);
            assert!(str::from_utf8(out).unwrap().ends_with("λ\n"));
        });
    }
}

//! Only the menu effects need the installed PC executable. Catalogue
//! shared data and optional maps after those nine ranges pass validation.
use crate::{
    game_files::Path,
    game_files_ffi::paths,
    sound_bank::Status as Audio,
    sound_bank_ffi,
    stock::{self, Kind, Status},
};
use core::ffi::{CStr, c_char, c_void};

unsafe extern "C" {
    fn fc_stream_digest(stream: *mut c_void, actual: *mut u8) -> i32;
    fn fc_open_desktop(probe: i32, identity: *mut u8) -> i32;
    fn fc_startup_notice(probe: i32, detail: *const c_char, advice: *const c_char);

}

#[cfg(windows)]
fn ticks() -> u32 {
    unsafe extern "system" {
        fn GetTickCount() -> u32;
    }
    // SAFETY: this desktop clock is available before SDL initialization.
    unsafe { GetTickCount() }
}
#[cfg(not(windows))]
fn ticks() -> u32 {
    crate::sdl_ffi::ticks() as u32
}

const UNREADABLE: &CStr = c"Check read access to FCopLAPD.exe and try again.";
#[cfg(windows)]
const MISSING: &CStr =
    c"Place the original FCopLAPD.exe from the English PC installation or CD beside the engine.";
#[cfg(not(windows))]
const MISSING:&CStr=c"Place the original FCopLAPD.exe from the English PC installation or CD beside the engine or set FC_GAME_DIR to the game directory.";

fn read_menu() -> Result<(), &'static CStr> {
    let file = Path::new(c"FCopLAPD.exe").unwrap();
    let path = match paths::lookup(&file) {
        Ok(name) => name,
        Err(-1) => {
            return Err(
                c"Several names match FCopLAPD.exe. Keep one original file in this folder.",
            );
        }
        Err(_) => return Err(MISSING),
    };
    // SAFETY: lookup terminated the native spelling. The sound reader has
    // exclusive access until it returns, then the desktop closes this file.
    let stream = unsafe { paths::fopen(path.as_ptr().cast(), c"rb".as_ptr()) };
    if stream.is_null() {
        return Err(UNREADABLE);
    }
    let status = unsafe { sound_bank_ffi::read(stream) };
    // A close error takes precedence over an apparent edition mismatch.
    if unsafe { paths::fclose(stream) } != 0 {
        return Err(UNREADABLE);
    }
    match status{
        Audio::Unreadable=>Err(UNREADABLE),
        Audio::Mismatch=>Err(c"This file does not match the supported English PC or CD version. Restore the unmodified FCopLAPD.exe."),
        Audio::CheckFailed=>Err(c"Could not verify the menu sounds. Restart the engine and try again."),
        Audio::Ready=>{
            let digest=crate::sound_bank::layout::DIGEST.to_str().unwrap();
            crate::log!("installed startup data sha256={digest}");
            Ok(())
        }
    }
}

enum Problem {
    Menu(&'static CStr),
    File(Kind, &'static CStr),
}

impl Problem {
    fn message(self) -> ([u8; 160], &'static CStr) {
        let mut detail = [0; 160];
        let (message, advice) = match self {
            Self::Menu(advice) => (
                [
                    b"Cannot read original FCopLAPD.exe data.".as_slice(),
                    b"",
                    b"",
                ],
                advice,
            ),
            Self::File(kind, path) => {
                let prefix = if kind == Kind::Required {
                    b"Missing, unreadable or mismatched file".as_slice()
                } else {
                    b"Missing, unreadable or ambiguous file"
                };
                (
                    [prefix, b": ", path.to_bytes()],
                    c"Check the PC files and remove duplicate names that differ only in case.",
                )
            }
        };
        // Same bounded, terminated detail field in the native error dialog.
        for (slot, &byte) in detail[..159].iter_mut().zip(message.into_iter().flatten()) {
            *slot = byte;
        }
        (detail, advice)
    }
}

/// Keep duplicate spellings distinct from an absent optional file.
/// This preflight must not consume a custom-map selection or open a visit.
fn digest(name: &CStr, out: &mut [u8; 65]) -> i32 {
    let Some(file) = Path::new(name) else {
        return 0;
    };
    let path = match paths::lookup(&file) {
        Ok(path) => path,
        Err(status) => return status,
    };
    // SAFETY: the resolved native spelling is terminated. The stream
    // remains ours until fclose and the output includes room for NUL.
    unsafe {
        let stream = paths::fopen(path.as_ptr().cast(), c"rb".as_ptr());
        if stream.is_null() {
            return 0;
        }
        let status = fc_stream_digest(stream, out.as_mut_ptr());
        paths::fclose(stream);
        status
    }
}

pub(crate) fn identity(path: &CStr, out: &mut [u8; 65]) -> bool {
    digest(path, out) == 1
}

fn inspect() -> Result<(), Problem> {
    let began = ticks();
    read_menu().map_err(Problem::Menu)?;
    let (mut files, mut missing, mut custom) = (0, 0, 0);
    for entry in stock::FILES {
        let path = entry.path.to_str().unwrap();
        let mut actual = [0; 65];
        actual[..7].copy_from_slice(b"unknown");
        let found = digest(entry.path, &mut actual);
        let actual = CStr::from_bytes_until_nul(&actual)
            .unwrap()
            .to_str()
            .unwrap();
        let status = entry.status(found, actual.as_bytes());
        if status == Status::Unavailable {
            crate::log!("mission file={path} status=unavailable");
            missing += 1;
            continue;
        }
        crate::log!(
            "identity file={path} sha256={actual} ok={}",
            u8::from(status != Status::Invalid)
        );
        match status {
            Status::Invalid => return Err(Problem::File(entry.kind, entry.path)),
            Status::Custom => {
                crate::log!("mission file={path} status=custom");
                custom += 1;
            }
            Status::Original => {}
            Status::Unavailable => unreachable!(),
        }
        files += 1;
    }
    let elapsed = ticks().wrapping_sub(began);
    if custom != 0 || missing != 0 {
        crate::log!(
            "data catalogued files={files} custom={custom} unavailable={missing} elapsed_ms={elapsed}"
        );
    } else {
        crate::log!("data verified files={files} elapsed_ms={elapsed}");
    }
    Ok(())
}

/// Bind the log before any stock data reads. A probe must validate
/// exactly the same files without creating a session log or showing UI.
pub(crate) fn init(probe: bool, out: &mut [u8; 65]) -> bool {
    let notice = |detail: &CStr, advice: Option<&CStr>| {
        // SAFETY: the native alert consumes both strings synchronously.
        // On POSIX a missing hint asks for the last OS error.
        unsafe {
            fc_startup_notice(
                probe.into(),
                detail.as_ptr(),
                advice.map_or(core::ptr::null(), CStr::as_ptr),
            )
        }
        false
    };
    // SAFETY: the platform writes only the engine digest and its NUL.
    match unsafe { fc_open_desktop(probe.into(), out.as_mut_ptr()) } {
        1 => {}
        #[cfg(windows)]
        -1 => {
            return notice(
                c"Cannot open the game folder.",
                Some(c"Move the entire folder to a short writable path such as C:\\Games\\OpenFC."),
            );
        }
        #[cfg(windows)]
        _ => {
            return notice(
                c"Cannot read the running engine executable.",
                Some(c"Check read access to the engine file and try again."),
            );
        }
        #[cfg(not(windows))]
        -1 => return notice(c"Cannot open game directory.", None),
        #[cfg(not(windows))]
        _ => return notice(c"Cannot read engine binary.", None),
    }
    if let Err(problem) = inspect() {
        let (detail, advice) = problem.message();
        return notice(CStr::from_bytes_until_nul(&detail).unwrap(), Some(advice));
    }
    true
}

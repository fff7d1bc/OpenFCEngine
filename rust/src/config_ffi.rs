//! Only the platform file stream and remaining C boot and preference
//! callers cross this boundary. The settings gate never spans a callback.
use crate::{
    audio_ffi as audio,
    config::{
        self, Directory, Settings,
        bindings::{self, File, Source},
    },
    exclusive::State,
    menu::{SAVE_EFFECTS, SAVE_MUSIC},
    records::Records,
};
#[cfg(feature = "module-tests")]
use core::ffi::c_char;
use core::ffi::c_void;

unsafe extern "C" {
    fn fgetc(file: *mut c_void) -> i32;
    fn ungetc(c: i32, file: *mut c_void) -> i32;
    #[cfg_attr(feature = "module-tests", link_name = "fc_check_key_read_error")]
    fn ferror(file: *mut c_void) -> i32;
}

static SETTINGS: State<Settings> = State::new(Settings::new());
static SOURCES: State<[Source; 2]> = State::new([Source::Loaded; 2]);

fn settings<T>(f: impl FnOnce(&mut Settings) -> T) -> T {
    SETTINGS
        .try_with(f)
        .expect("recursive installation settings access")
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_install_reset"))]
pub(crate) extern "C" fn reset() {
    settings(|s| *s = Settings::new())
}

#[cfg_attr(
    feature = "module-tests",
    unsafe(export_name = "fc_install_restore_audio")
)]
pub(crate) extern "C" fn restore_audio(effects: u8, music: u8) {
    settings(|s| s.levels[..2].copy_from_slice(&[effects, music]));
}

pub(crate) fn load(r: Records<'_>) {
    settings(|s| s.load(r));
}
pub(crate) fn save(r: Records<'_>) {
    settings(|s| s.save(r));
}

pub(crate) fn levels(r: Records<'_>) {
    settings(|s| s.levels = [r.u8(SAVE_EFFECTS), r.u8(SAVE_MUSIC), r.u8(SAVE_EFFECTS + 2)]);
}

pub(crate) fn recovery(active: bool) {
    settings(|s| s.recovering = active);
}

pub(crate) fn progress(r: Records<'_>, restore_audio: bool) {
    let levels = restore_audio.then(|| settings(|s| s.levels));
    config::reset_progress(r, levels, |[effects, music, movie]| {
        audio::fc_set_effects_volume(effects.into());
        audio::fc_set_music_volume(music.into());
        audio::set_movie_volume(movie.into());
    });
}

pub(crate) fn mission(r: Records<'_>, name: u32) -> u32 {
    for directory in [Directory::Missions, Directory::MediaMissions] {
        let path = directory.data(r, name);
        if crate::game_files_ffi::exists(r, path) {
            return path;
        }
    }
    crate::frontend_ffi::explain(0);
    0
}

struct Controls(crate::game_files_ffi::Input);

impl File for Controls {
    fn read(&mut self) -> Option<u8> {
        // SAFETY: the game file remains open until both players have read.
        u8::try_from(unsafe { fgetc(self.0.as_ptr()) }).ok()
    }
    fn put_back(&mut self, byte: u8) {
        // SAFETY: only the most recent non-EOF byte is ever pushed back.
        unsafe {
            ungetc(i32::from(byte), self.0.as_ptr());
        }
    }
    fn failed(&self) -> bool {
        // SAFETY: the stream remains open until after the final error check.
        unsafe { ferror(self.0.as_ptr()) != 0 }
    }
}

pub(crate) fn bindings(r: Records<'_>) {
    let file = crate::game_files_ffi::input(c"controls.txt").map(Controls);
    let status = bindings::load(r, file);
    SOURCES
        .try_with(|s| *s = status)
        .expect("recursive controls load");
    if status[0] == Source::Missing {
        crate::log!("keyboard defaults=preview reason=no-controls-file");
    }
    crate::log!(
        "keyboard import p1={} p2={}",
        status[0].name(),
        status[1].name()
    );
}

pub(crate) fn sources() -> [Source; 2] {
    SOURCES.try_with(|s| *s).expect("recursive controls query")
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_key_sources(out: *mut Source) {
    // SAFETY: the keyboard guide supplies a two-element snapshot.
    unsafe {
        out.cast::<[Source; 2]>().write(sources());
    }
}

#[cfg(feature = "module-tests")]
mod fixture {
    use super::*;
    use crate::{config::Preferences, records::enter};
    use core::{ffi::CStr, ptr};

    #[unsafe(no_mangle)]
    extern "C" fn fc_config_load_bindings() {
        // SAFETY: the control fixture installs the launch record directory.
        unsafe { enter(bindings) }
    }

    #[repr(C)]
    struct Snapshot {
        levels: [u8; 3],
        preferences: Preferences,
        recovering: i32,
        saved: i32,
    }

    #[unsafe(no_mangle)]
    extern "C" fn fc_install_settings() -> Snapshot {
        settings(|s| Snapshot {
            levels: s.levels,
            preferences: s.preferences,
            recovering: s.recovering.into(),
            saved: s.saved.into(),
        })
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_install_save_preferences(p: Preferences) {
        settings(|s| {
            s.preferences = p;
            s.saved = true
        });
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_install_set_recovery(active: i32) {
        recovery(active != 0);
    }
    #[repr(C)]
    struct Levels([u8; 3]);
    #[unsafe(no_mangle)]
    extern "C" fn fc_install_save_levels(levels: Levels) {
        settings(|s| s.levels = levels.0);
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_install_path(
        dest: *mut c_char,
        capacity: usize,
        kind: u32,
        name: *const c_char,
    ) -> i32 {
        if dest.is_null() {
            return 0;
        }
        let directory = match kind {
            0 => Directory::Game,
            1 => Directory::Missions,
            2 => Directory::Movies,
            3 => Directory::MediaMissions,
            4 => Directory::MediaVideo,
            _ => return 0,
        };
        // SAFETY: the fixture supplies a terminated name, possibly also dest.
        // Compose in a separate buffer before writing even a single byte.
        let name = if name.is_null() {
            c""
        } else {
            unsafe { CStr::from_ptr(name) }
        };
        let mut bytes = [0; 512];
        let Some(path) = directory.path(name, &mut bytes) else {
            return 0;
        };
        let len = path.to_bytes_with_nul().len();
        if len > capacity {
            return 0;
        }
        unsafe {
            ptr::copy_nonoverlapping(path.as_ptr(), dest, len);
        }
        1
    }
}

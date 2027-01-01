//! A profile pins one executable-relative folder for a whole session.
#[cfg(feature = "module-tests")]
#[path = "module_tests/profile.rs"]
mod probe;
mod publication;
use crate::profile::{
    self, Error, Files, Preferences, Result, WriteError,
    progress::Progress,
    record::Record,
    settings::{Camera, Pad},
};
use core::ffi::{CStr, c_char};

const TAG: u32 = 0x5046_4331;

/// Mirrors fc_profile_store in platform/profile_store.h.
#[repr(C)]
pub(crate) struct Store {
    pub(crate) path: [u8; 4096],
    tag: u32,
    /// One Kind bit per preference whose rollback could not be confirmed.
    pub(crate) unrecovered: u32,
}
#[repr(C)]
struct Saved {
    progress: Progress,
    time: u64,
    slot: u32,
    label: [u8; 96],
}

const _: () = {
    use core::mem::offset_of;
    assert!(size_of::<Store>() == 4104 && align_of::<Store>() == 4);
    assert!(offset_of!(Store, path) == 0 && offset_of!(Store, tag) == 4096);
    assert!(offset_of!(Store, unrecovered) == 4100);
    assert!(size_of::<Saved>() == 184 && offset_of!(Saved, time) == 72);
    assert!(offset_of!(Saved, slot) == 80 && offset_of!(Saved, label) == 84);
    assert!(size_of::<Preferences>() == 132 && offset_of!(Preferences, layout) == 40);
    assert!(offset_of!(Preferences, camera) == 124);
    assert!(size_of::<Pad>() == 15 && size_of::<Camera>() == 4);
};

unsafe extern "C" {
    fn fc_profile_executable(path: *mut u8) -> i32;
    fn fc_probe_profile_folder(store: *const Store) -> i32;
    fn fc_read_profile_file(
        store: *const Store,
        name: *const c_char,
        out: *mut u8,
        count: u32,
    ) -> i32;
    fn fc_remove_profile_file(store: *const Store, name: *const c_char);
    fn fc_profile_time() -> u64;
    fn fc_profile_utc(seconds: u64, out: *mut u8);
}

#[cfg(feature = "module-tests")]
fn status(result: Result) -> i32 {
    result.map_or_else(|e| e as i32, |()| 0)
}
fn result(code: i32) -> Result {
    match code {
        0 => Ok(()),
        1 => Err(Error::Empty),
        2 => Err(Error::Corrupt),
        3 => Err(Error::Unsupported),
        5 => Err(Error::Invalid),
        6 => Err(Error::Exists),
        7 => Err(Error::Partial),
        _ => Err(Error::Io),
    }
}

impl Store {
    pub(crate) fn apply_preferences(&mut self, draft: &Preferences) -> profile::PreferenceResult {
        // A partial save can add retry bits even though apply returns Err.
        let mut unrecovered = self.unrecovered;
        let result = draft.apply(self, &mut unrecovered);
        self.unrecovered = unrecovered;
        result
    }

    fn valid(&self) -> bool {
        self.tag == TAG && self.path[0] != 0 && self.path.contains(&0)
    }
    fn probe(&self) -> Result {
        // SAFETY: a fixed-width, NUL-terminated executable-relative path.
        result(unsafe { fc_probe_profile_folder(self) })
    }
    pub(crate) fn utc(time: u64) -> [u8; 32] {
        let mut utc = [0; 32];
        // SAFETY: the OS formatter writes at most 32 bytes including its NUL.
        unsafe {
            fc_profile_utc(time, utc.as_mut_ptr());
        }
        utc
    }

    pub(crate) fn open(developer: bool) -> Result<Self> {
        let (new, legacy) = if developer {
            (
                c"OpenFCEngine-developer-profile",
                c"OpenFC-developer-profile",
            )
        } else {
            (c"OpenFCEngine-profile", c"OpenFC-preview-profile")
        };
        let mut store = Self {
            path: [0; 4096],
            tag: 0,
            unrecovered: 0,
        };
        // SAFETY: the native helper receives FC_PROFILE_PATH_BYTES bytes
        // and returns a terminated executable path on success.
        result(unsafe { fc_profile_executable(store.path.as_mut_ptr()) })?;
        let end = store.path.iter().position(|&b| b == 0).ok_or(Error::Io)?;
        #[cfg(windows)]
        for byte in &mut store.path[..end] {
            if *byte == b'\\' {
                *byte = b'/';
            }
        }
        let prefix = store.path[..end]
            .iter()
            .rposition(|&b| b == b'/')
            .ok_or(Error::Io)?
            + 1;
        let current = new.to_bytes_with_nul();
        store.path[prefix..]
            .get_mut(..current.len())
            .ok_or(Error::Io)?
            .copy_from_slice(current);
        store.tag = TAG;

        // Adopt one directory for the whole profile. Mixing individual
        // slots from both folders could resurrect deliberately deleted saves.
        match store.probe() {
            Ok(()) => return Ok(store),
            Err(Error::Empty) => {}
            Err(e) => return Err(e),
        }
        let old = legacy.to_bytes_with_nul();
        if let Some(tail) = store.path[prefix..].get_mut(..old.len()) {
            tail.copy_from_slice(old);
            match store.probe() {
                Ok(()) => return Ok(store),
                Err(Error::Empty) => {
                    store.path[prefix..prefix + current.len()].copy_from_slice(current)
                }
                Err(e) => return Err(e),
            }
        }
        Ok(store)
    }
}

#[cfg(not(feature = "module-tests"))]
impl Store {
    pub(crate) fn lan_host(&self) -> Result<crate::lan::address::Saved> {
        let mut bytes = [0; crate::lan::address::LIMIT + 2];
        // SAFETY: the profile reader enforces this exact byte count.
        result(unsafe {
            fc_read_profile_file(
                self,
                c"lan.fcp".as_ptr(),
                bytes.as_mut_ptr(),
                bytes.len() as u32,
            )
        })?;
        Ok(bytes)
    }

    pub(crate) fn remember_host(&self, bytes: &crate::lan::address::Saved) -> Result {
        if self.lan_host().as_ref() == Ok(bytes) {
            return Ok(());
        }
        publication::write(self, c"lan.fcp", bytes, true).map_err(|e| e.reason)
    }
}

impl Files for Store {
    fn now(&self) -> u64 {
        // SAFETY: no borrowed storage.
        unsafe { fc_profile_time() }
    }
    fn read(&self, name: &CStr) -> Result<Record> {
        let mut r = Record([0; 104]);
        // SAFETY: the host reads exactly one record or returns a failure.
        result(unsafe {
            fc_read_profile_file(self, name.as_ptr(), r.0.as_mut_ptr(), r.0.len() as u32)
        })?;
        Ok(r)
    }
    fn write(
        &self,
        name: &CStr,
        r: &Record,
        overwrite: bool,
    ) -> core::result::Result<(), WriteError> {
        publication::write(self, name, &r.0, overwrite)
    }
    fn remove(&self, name: &CStr) {
        // SAFETY: the transaction supplies only fixed record filenames.
        unsafe { fc_remove_profile_file(self, name.as_ptr()) }
    }
}

#[cfg(not(feature = "module-tests"))]
use crate::profile::{
    record::Kind,
    settings::{Value, Window},
};

#[cfg(not(feature = "module-tests"))]
impl Store {
    pub(crate) fn window(&self) -> Option<Window> {
        if self.valid()
            && let Ok(Value::Window(rect)) = profile::read(self, Kind::Window)
        {
            Some(rect)
        } else {
            None
        }
    }

    pub(crate) fn save_window(&self, rect: Window) -> bool {
        self.valid() && profile::write(self, Value::Window(rect)).is_ok()
    }
}

#[cfg(feature = "module-tests")]
mod adapters {
    // SAFETY: C callers supply initialized inputs and disjoint storage.
    // Output buffers can be uninitialized. Write through raw pointers
    // only after the whole record has passed validation.
    use super::*;
    use crate::profile::{
        description,
        progress::{self, Slot},
        record::Kind,
        settings::{Value, Window},
    };
    use core::ptr;
    unsafe fn access(store: *const Store, f: impl FnOnce(&Store) -> Result) -> i32 {
        let Some(s) = (unsafe { store.as_ref() }).filter(|s| s.valid()) else {
            return Error::Invalid as i32;
        };
        status(f(s))
    }
    unsafe fn init(store: *mut Store, developer: bool) -> i32 {
        if store.is_null() {
            return Error::Invalid as i32;
        }
        status(Store::open(developer).map(|s| unsafe { store.write(s) }))
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_profile_init(store: *mut Store) -> i32 {
        unsafe { init(store, false) }
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_profile_init_development(store: *mut Store) -> i32 {
        unsafe { init(store, true) }
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_profile_status_string(code: i32) -> *const c_char {
        description(code).as_ptr()
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_profile_progress_supported(data: *const Progress) -> i32 {
        unsafe { data.as_ref() }
            .is_some_and(progress::supported)
            .into()
    }

    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_profile_load(store: *const Store, slot: u32, out: *mut Saved) -> i32 {
        if out.is_null() {
            return Error::Invalid as i32;
        }
        unsafe {
            access(store, |s| {
                let slot = Slot::new(slot)?;
                let (progress, time) = profile::load(s, slot)?;
                let utc = Store::utc(time);
                let when = CStr::from_bytes_until_nul(&utc)
                    .ok()
                    .and_then(|s| s.to_str().ok())
                    .unwrap_or("UTC time unavailable");
                let mut label = [0; 96];
                slot.caption(&progress, when, &mut crate::stdio::Text(&mut label))
                    .map_err(|_| Error::Io)?;
                // Clear C padding as well as fields for callers that compare slots.
                out.write_bytes(0, 1);
                ptr::addr_of_mut!((*out).progress).write(progress);
                ptr::addr_of_mut!((*out).time).write(time);
                ptr::addr_of_mut!((*out).slot).write(slot.number());
                ptr::addr_of_mut!((*out).label).write(label);
                Ok(())
            })
        }
    }

    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_profile_save(
        store: *const Store,
        slot: u32,
        data: *const Progress,
        overwrite: i32,
    ) -> i32 {
        if !matches!(overwrite, 0 | 1) {
            return Error::Invalid as i32;
        }
        unsafe {
            access(store, |s| {
                profile::save(
                    s,
                    Slot::new(slot)?,
                    data.as_ref().ok_or(Error::Unsupported)?,
                    overwrite != 0,
                )
            })
        }
    }

    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_profile_retry_preferences(
        store: *const Store,
        draft: *mut Preferences,
    ) {
        if let (Some(s), Some(d)) = unsafe { (store.as_ref(), draft.as_mut()) }
            && s.valid()
        {
            d.retry(s.unrecovered)
        }
    }

    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_profile_write_preferences(
        store: *mut Store,
        draft: Preferences,
    ) -> i32 {
        let Some(s) = unsafe { store.as_mut() }.filter(|s| s.valid()) else {
            return Error::Invalid as i32;
        };
        status(s.apply_preferences(&draft).map_err(|e| e.reason))
    }

    // Each adapter moves a complete variant. A load never inspects the output,
    // and a save never writes back into the caller's preference draft.
    macro_rules! setting {
        ($name:ident, $kind:ident, $($field:ident: $ty:ty => $value:ident),+) => {
            #[unsafe(no_mangle)]
            unsafe extern "C" fn $name(
                store: *const Store,
                $($field: *mut $ty,)+
                save: i32,
            ) -> i32 {
                if $($field.is_null())||+ {
                    return Error::Invalid as i32;
                }
                unsafe {
                    access(store, |store| {
                        if save != 0 {
                            return profile::write(store, Value::$kind($($field.read()),+));
                        }
                        let Value::$kind($($value),+) = profile::read(store, Kind::$kind)? else {
                            return Err(Error::Unsupported);
                        };
                        $($field.write($value);)+
                        Ok(())
                    })
                }
            }
        };
    }

    setting!(fc_profile_window, Window, rect: Window => v0);
    setting!(fc_profile_controller, Controller, method: i32 => v0, layout: Pad => v1);
    setting!(fc_profile_camera, Camera, players: [Camera; 2] => v0);
    setting!(fc_profile_scene, Scene, height: i32 => v0, aspect: i32 => v1);
    setting!(fc_profile_recording, Recording, policy: i32 => v0);
    setting!(fc_profile_mix, Mix, speech: i32 => v0, limiter: i32 => v1);
    setting!(fc_profile_presentation, Presentation, look: i32 => v0, pad: i32 => v1);
    setting!(fc_profile_upscaling, Upscaling, texture: i32 => v0);
    setting!(fc_profile_details, Details, details: i32 => v0);
    setting!(fc_profile_visuals, Visuals, visuals: i32 => v0);

    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_profile_read_display(
        store: *const Store,
        mode: *mut i32,
        scale: *mut i32,
        bars: *mut i32,
    ) -> i32 {
        if mode.is_null() || scale.is_null() || bars.is_null() {
            return Error::Invalid as i32;
        }
        unsafe {
            access(store, |s| {
                let Value::Display(a, b, c) = profile::read(s, Kind::Display)? else {
                    return Err(Error::Unsupported);
                };
                mode.write(a);
                scale.write(b);
                bars.write(c);
                Ok(())
            })
        }
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_profile_write_display(
        store: *const Store,
        mode: i32,
        scale: i32,
        bars: i32,
    ) -> i32 {
        unsafe {
            access(store, |s| {
                profile::write(s, Value::Display(mode, scale, bars))
            })
        }
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_profile_read_audio(
        store: *const Store,
        effects: *mut i32,
        music: *mut i32,
    ) -> i32 {
        if effects.is_null() || music.is_null() {
            return Error::Invalid as i32;
        }
        unsafe {
            access(store, |s| {
                let Value::Audio(a, b) = profile::read(s, Kind::Audio)? else {
                    return Err(Error::Unsupported);
                };
                effects.write(a);
                music.write(b);
                Ok(())
            })
        }
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_profile_write_audio(store: *const Store, fx: i32, music: i32) -> i32 {
        unsafe { access(store, |s| profile::write(s, Value::Audio(fx, music))) }
    }
}

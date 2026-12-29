//! The standalone picker fixture owns its own directory handles.
use core::ffi::{CStr, c_char};
pub(crate) fn mission_problem(archive: &CStr) -> Option<&'static CStr> {
    unsafe extern "C" {
        fn fc_mission_problem(name: *const c_char) -> *const c_char;
    }
    // SAFETY: the fixture borrows a terminated archive and returns a static message.
    let problem = unsafe { fc_mission_problem(archive.as_ptr()) };
    (!problem.is_null()).then(|| unsafe { CStr::from_ptr(problem) })
}
unsafe extern "C" {
    #[link_name = "fc_custom_count"]
    fn count() -> i32;
    #[link_name = "fc_custom_active"]
    fn active() -> i32;
    #[link_name = "fc_custom_enter"]
    fn enter();
    #[link_name = "fc_custom_leave"]
    fn leave();
    #[link_name = "fc_custom_prepare"]
    fn prepare() -> *const c_char;
    #[link_name = "fc_custom_release"]
    fn release();
    #[link_name = "fc_custom_index"]
    fn index() -> i32;
    #[link_name = "fc_custom_name"]
    fn name(index: i32) -> *const c_char;
    pub(crate) fn fc_custom_digest(name: *const c_char) -> *const c_char;
}
// SAFETY: each fixture operation acts on the synchronous menu thread.
pub(crate) fn fc_custom_count() -> i32 {
    unsafe { count() }
}
pub(crate) fn fc_custom_active() -> i32 {
    unsafe { active() }
}
pub(crate) fn fc_custom_enter() {
    unsafe { enter() }
}
pub(crate) fn fc_custom_leave() {
    unsafe { leave() }
}
pub(crate) fn fc_custom_release() {
    unsafe { release() }
}
pub(crate) fn fc_custom_prepare() -> *const c_char {
    unsafe { prepare() }
}
pub(crate) fn fc_custom_index() -> i32 {
    unsafe { index() }
}
pub(crate) fn fc_custom_name(row: i32) -> *const c_char {
    unsafe { name(row) }
}

pub(crate) mod recording {
    unsafe extern "C" {
        fn fc_record_policy() -> i32;
        fn fc_record_configure(value: i32);
        fn fc_record_answer(yes: i32);
        #[link_name = "fc_record_status"]
        fn status() -> i32;
    }
    // SAFETY: the fixture supplies synchronous callbacks on the menu thread.
    pub(crate) fn policy() -> i32 {
        unsafe { fc_record_policy() }
    }
    pub(crate) fn configure(value: i32) {
        unsafe { fc_record_configure(value) }
    }
    pub(crate) fn answer(yes: i32) {
        unsafe { fc_record_answer(yes) }
    }
    pub(crate) fn fc_record_status() -> i32 {
        unsafe { status() }
    }
}

/// The real panel loop and SDL controller talk to a synthetic output
/// device in the desktop fixture. No live mixer or window is installed.
pub(crate) mod desktop {
    pub(crate) fn status(_: bool, _: bool) -> &'static core::ffi::CStr {
        c""
    }
    use crate::{frontend_ffi::Sizes, profile::settings::Camera, render::screen::Scale};
    use core::ffi::{CStr, c_char};
    unsafe extern "C" {
        fn fc_screen_settings(bars: *mut i32, fullscreen: *mut i32) -> *const c_char;
        fn fc_check_screen_scale(name: *const c_char) -> i32;
        fn fc_check_screen_bars(bars: i32);
        fn fc_scene_active() -> i32;
        fn fc_scene_can_switch() -> i32;
        fn fc_scene_texture() -> i32;
        fn fc_scene_set_texture(mode: i32);
        fn fc_scene_prepare_textures();
        fn fc_scene_sizes() -> Sizes;
        fn fc_check_window_mode() -> i32;
        fn fc_check_window_set(mode: i32, height: i32, aspect: i32);
        fn fc_check_window_keep_for_original();
        fn fc_camera_get(player: u32) -> Camera;
        fn fc_camera_set(player: u32, camera: Camera);
        fn fc_check_audio_mix_settings(level: i32, limiter: i32);
        fn fc_check_effects_volume() -> i32;
        fn fc_music_volume() -> i32;
        fn fc_check_set_effects_volume(volume: i32);
        fn fc_check_set_music_volume(volume: i32);
        fn fc_scene_change(height: i32, aspect: i32) -> i32;
        #[link_name = "fc_scene_request"]
        pub(crate) fn request(height: i32, aspect: i32, probe: i32, logs: *const c_char);
    }
    // SAFETY: the fixture supplies initialized, synchronous callbacks for
    // these value types, a static driver name, and a terminated filter name.
    pub(crate) fn filter() -> (i32, i32) {
        let mut bars = 0;
        let name = unsafe { CStr::from_ptr(fc_screen_settings(&mut bars, core::ptr::null_mut())) };
        (Scale::named(name).unwrap_or_default() as i32, bars)
    }
    pub(crate) fn set_filter(index: i32, bars: i32) {
        unsafe {
            fc_check_screen_scale(Scale::ALL[index as usize].name().as_ptr());
            fc_check_screen_bars(bars)
        }
    }
    pub(crate) fn active() -> bool {
        unsafe { fc_scene_active() != 0 }
    }
    pub(crate) fn can_switch() -> bool {
        unsafe { fc_scene_can_switch() != 0 }
    }
    pub(crate) fn texture() -> i32 {
        unsafe { fc_scene_texture() }
    }
    pub(crate) fn set_texture(mode: i32) {
        unsafe { fc_scene_set_texture(mode) }
    }
    pub(crate) fn prepare() {
        unsafe { fc_scene_prepare_textures() }
    }
    pub(crate) fn sizes() -> Sizes {
        unsafe { fc_scene_sizes() }
    }
    pub(crate) fn mode() -> i32 {
        unsafe { fc_check_window_mode() }
    }
    pub(crate) fn set_window(mode: i32, h: i32, a: i32) {
        unsafe { fc_check_window_set(mode, h, a) }
    }
    pub(crate) fn keep() {
        unsafe { fc_check_window_keep_for_original() }
    }
    pub(crate) fn change(h: i32, a: i32) -> i32 {
        unsafe { fc_scene_change(h, a) }
    }
    pub(crate) fn camera(player: u32) -> Camera {
        unsafe { fc_camera_get(player) }
    }
    pub(crate) fn set_camera(player: u32, c: Camera) {
        unsafe { fc_camera_set(player, c) }
    }
    pub(crate) fn fc_audio_mix_settings(level: i32, limiter: i32) {
        unsafe { fc_check_audio_mix_settings(level, limiter) }
    }
    pub(crate) fn fc_effects_volume() -> i32 {
        unsafe { fc_check_effects_volume() }
    }
    pub(crate) fn music() -> i32 {
        unsafe { fc_music_volume() }
    }
    pub(crate) fn fc_set_effects_volume(v: i32) {
        unsafe { fc_check_set_effects_volume(v) }
    }
    pub(crate) fn fc_set_music_volume(v: i32) {
        unsafe { fc_check_set_music_volume(v) }
    }
}

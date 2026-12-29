//! Only the embedded shader language depends on the build. Selection,
//! fallback and window notifications stay on the same presentation path.
use super::*;
use crate::{
    render::gpu::{Driver, select},
    render_ffi::gpu::Program,
    sdl_ffi::{callbacks, events::Event, window as game},
};

type Watch = unsafe extern "C" fn(Handle, *mut Event) -> bool;
unsafe extern "C" {
    fn SDL_AddEventWatch(callback: Watch, data: Handle) -> bool;
    fn SDL_RemoveEventWatch(callback: Watch, data: Handle);
}

pub(super) fn request() {
    let built = Program::embedded();
    let driver = built.map(|p| p.profile().driver);
    // SAFETY: SDL copies the selected hints immediately.
    unsafe {
        let automatic = driver.is_some() && SDL_GetHintBoolean(c"FC_SDL_GPU".as_ptr(), true);
        let hint = SDL_GetHint(c"OPENFC_RENDERER".as_ptr());
        let choice = if hint.is_null() {
            c""
        } else {
            CStr::from_ptr(hint)
        };
        let selected = select(driver.map(CStr::to_bytes), choice.to_bytes(), automatic);
        let mut open = None;
        if let Some(program) = built {
            let profile = program.profile();
            let name = profile.driver;
            let language = profile.language.to_string_lossy();
            match selected {
                Driver::Embedded => {
                    open = Some(program);
                    crate::log!(
                        "scene GPU request driver={} format={language}",
                        name.to_string_lossy()
                    );
                    SDL_SetHint(c"SDL_GPU_DRIVER".as_ptr(), name.as_ptr());
                }
                Driver::Unavailable => crate::log!(
                    "scene renderer {} unavailable in {language} build, trying OpenGL",
                    choice.to_string_lossy()
                ),
                Driver::OpenGl => {}
            }
        } else if selected == Driver::Unavailable {
            crate::log!(
                "scene renderer {} unavailable in OpenGL-only build",
                choice.to_string_lossy()
            );
        }
        update(|s| s.gpu_program = open);
        SDL_SetHint(
            c"SDL_RENDER_DRIVER".as_ptr(),
            if open.is_some() { c"gpu" } else { c"opengl" }.as_ptr(),
        );
    }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_scene_accept_renderer(renderer: Handle) -> i32 {
    let Some(program) = state().gpu_program else {
        return 1;
    };
    // SAFETY: the SDL screen tests a live renderer before handing it to
    // the menus. On failure it owns teardown and the next fallback attempt.
    let name = unsafe { CStr::from_ptr(SDL_GetRendererName(renderer)) };
    if name != c"gpu" {
        crate::log!(
            "scene GPU unavailable, SDL renderer={}",
            name.to_string_lossy()
        );
        return 1;
    }
    let scene = unsafe { program.open(renderer) };
    if scene.is_null() {
        return 0;
    }
    let output = unsafe { crate::render_ffi::gpu::backend(scene) };
    update(|s| s.output = output);
    1
}

unsafe extern "C" fn changed(_: Handle, event: *mut Event) -> bool {
    // SAFETY: SDL lends the event while notifying this watch. It may run
    // on a different thread, so only signal a later window measurement.
    let event = unsafe { &*event };
    if (event.is_window() && game::owns(event)) || (0x151..=0x158).contains(&event.kind()) {
        DIRTY.store(true, Ordering::Relaxed);
    }
    true
}

pub(super) fn watch(active: bool, paint: Option<Paint>) -> Option<Paint> {
    // SAFETY: the callback is static. No user pointer or camera storage
    // is lent to SDL. Unregister before restoring the previous painter.
    unsafe {
        if !active {
            SDL_RemoveEventWatch(changed, ptr::null_mut());
        }
        let old = callbacks::replace_paint(paint);
        if active {
            SDL_AddEventWatch(changed, ptr::null_mut());
        }
        old
    }
}

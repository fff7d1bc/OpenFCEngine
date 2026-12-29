//! Live desktop state. Suspend preference notification around a window
//! change so its intermediate fullscreen events cannot write a new draft.
use super::{Kind, Value, automatic, notice, read, text, ui, write};
use crate::{
    mixer_ffi::watching,
    render::screen::Scale,
    sdl_ffi::{
        callbacks,
        placement::{self, Mode},
        screen,
    },
};
use core::ffi::CStr;

pub(super) use crate::{
    audio_ffi::{
        fc_effects_volume, fc_music_volume as music, fc_set_effects_volume, fc_set_music_volume,
    },
    camera_ffi::{fc_camera_get as camera, fc_camera_set as set_camera},
    mixer_ffi::fc_audio_mix_settings,
    render_ffi::presentation::{
        active, can_switch, change, fc_scene_prepare_textures as prepare, request, set_texture,
        texture, window::sizes,
    },
    sdl_ffi::{
        placement::{fc_window_keep_for_original as keep, fc_window_mode as mode},
        screen::{filter, set_filter},
    },
};

pub(super) fn set_window(mode: i32, height: i32, aspect: i32) {
    callbacks::display(false);
    placement::fc_window_set(mode, height, aspect);
    callbacks::display(true);
}

fn save(index: i32, bars: i32) {
    let mode = mode();
    let saved = write(Value::Display(mode, index, bars)).is_ok();
    super::preferences::report(saved, index, bars, mode);
    if !saved && !automatic() {
        notice(c"PREFERENCES", c"COULD NOT SAVE DISPLAY SETTINGS.")
    }
}

pub(crate) fn remember(scale: &CStr, bars: bool) {
    if !watching() {
        let index = Scale::named(scale).unwrap_or_default() as i32;
        save(index, bars.into())
    }
}

pub(crate) fn toggle() {
    if watching() {
        return;
    }
    callbacks::display(false);
    placement::fc_window_shortcut();
    callbacks::display(true);
    let (index, bars) = filter();
    save(index, bars)
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_display_close"))]
pub(crate) extern "C" fn close() {
    crate::panel_ffi::draw::fc_panel_close();
    placement::fc_window_close();
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_display_restore"))]
pub(crate) extern "C" fn restore() {
    super::preferences::restore_mix();
    if let Ok(Value::Audio(fx, music)) = read(Kind::Audio) {
        crate::config_ffi::restore_audio(fx as u8, music as u8);
        crate::log!("audio restored effects={fx} music={music}");
    }
    let mut mode = 0;
    if let Ok(Value::Display(id, scale, bars)) = read(Kind::Display) {
        mode = id;
        screen::set_filter(scale, bars);
        crate::log!(
            "display restored fullscreen={} scaling={} bars={} mode={}",
            (id == Mode::Fullscreen as i32) as i32,
            text(Scale::ALL[scale as usize].name()),
            bars,
            text(Mode::from_id(id).name())
        );
    }
    let (profile, [height, aspect]) = ui(|u| {
        (
            u.ordinary.is_some() && !u.settings.probe,
            u.settings.applied,
        )
    });
    placement::initialize(profile, mode, height, aspect);
    if watching() {
        placement::fc_window_read_only()
    }
    callbacks::display(true);
}
pub(super) use crate::report_ffi::status;

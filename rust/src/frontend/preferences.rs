//! All preference pages edit a single draft. Separate requested changes
//! from files retried on disk so a retry never restarts a live session.
use crate::{
    dialogs::picture::{FOUR_X, Picture},
    panel::Text,
    profile::{
        Error, PreferenceError, Preferences,
        settings::{self as flags, Camera, Pad},
    },
};

pub const BACK_TO_PREFS: &[u8] = b"BACK TO PREFERENCES";
pub const BASIC: i32 = 1 | flags::HUD | flags::SHADOW | flags::SMOOTH | flags::AA;
const EXTRAS: i32 = flags::SURFACES | flags::FLASH | flags::BRIGHTNESS;

pub fn save_notice(error: PreferenceError, pending: u32) -> Text<192> {
    let result = if error.reason == Error::Partial || pending != 0 {
        "SOME FILES MAY HAVE CHANGED. ACTIVE SETTINGS UNCHANGED."
    } else {
        "NO CHANGES APPLIED."
    };
    let file = error.file.map(|kind| kind.path().to_str().unwrap());
    match (error.reason, file) {
        // Preflight reads the exact record size so it can undo a replacement.
        (Error::Corrupt, Some(name)) => Text::new(format_args!(
            "{name} HAS THE WRONG SIZE.\nMOVE IT OUT OF THE PROFILE FOLDER AND RETRY.\n{result}"
        )),
        (Error::Invalid, None) => Text::new(format_args!(
            "INVALID SETTING. CHECK YOUR CHOICES AND RETRY.\n{result}"
        )),
        _ => Text::new(format_args!(
            "COULD NOT SAVE {}.\nCHECK THE PROFILE FOLDER AND RETRY.\n{result}",
            file.unwrap_or("PREFERENCES")
        )),
    }
}

pub fn implicit_texture(look: i32) -> i32 {
    if look & BASIC == 1 | flags::HUD | flags::SHADOW {
        FOUR_X
    } else {
        0
    }
}

pub fn button_preset(layout: Pad) -> usize {
    Pad::PRESETS
        .iter()
        .position(|p| p.binding == layout.binding)
        .unwrap_or(2)
}
pub fn layout_name(layout: Pad) -> &'static str {
    ["DEFAULT", "CLASSIC", "CUSTOM"][button_preset(layout)]
}
pub fn percent(value: i32) -> i32 {
    (value * 100 + 63) / 127
}
pub fn volume(step: i32, original: i32) -> i32 {
    // The same displayed percentage can represent two mixer values.
    if percent(original) == step * 5 {
        original
    } else {
        (step * 127 + 10) / 20
    }
}

pub fn remembered(mut saved: [Camera; 2], live: [Camera; 2]) -> Option<[Camera; 2]> {
    let mut dirty = false;
    for (s, l) in saved.iter_mut().zip(live) {
        if s.start == Camera::REMEMBER && l.start == Camera::REMEMBER && s.last != l.last {
            s.last = l.last;
            dirty = true;
        }
    }
    dirty.then_some(saved)
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[cfg_attr(feature = "module-tests", repr(C))]
pub struct Options {
    pub mode: i32,
    pub scale: i32,
    pub bars: i32,
    pub picture: Picture,
    pub pad: i32,
    pub record: i32,
    pub effects: i32,
    pub music: i32,
    pub direct: i32,
    pub device: u32,
    pub layout: Pad,
    pub speech: i32,
    pub limiter: i32,
    pub camera: [Camera; 2],
}
impl Default for Options {
    fn default() -> Self {
        Self {
            mode: 0,
            scale: 0,
            bars: 1,
            picture: Picture::default(),
            pad: 1,
            record: 0,
            effects: 63,
            music: 63,
            direct: 1,
            device: 0,
            layout: Pad::PRESETS[0],
            speech: 100,
            limiter: 0,
            camera: [Camera::ORIGINAL; 2],
        }
    }
}

impl Options {
    pub fn changed(mut self, initial: Self, forced: bool) -> bool {
        if self.pad == 0 && !forced {
            self.device = initial.device
        }
        self != initial
    }

    /// Compare the draft with the state active when the user clicked Save.
    /// Volume, camera and the paused scaler belong to the initial snapshot.
    pub fn edits(self, initial: Self, live: Self, paused: bool) -> Preferences {
        let p = self.picture;
        let mut edits = Preferences {
            save_scene: (!paused
                && (p.height != live.picture.height || p.aspect != live.picture.aspect))
                .into(),
            height: p.height,
            aspect: p.aspect,
            save_recording: (!paused && self.record != live.record).into(),
            record: self.record,
            save_audio: (self.effects != initial.effects || self.music != initial.music).into(),
            effects: self.effects,
            music: self.music,
            save_mix: (self.speech != live.speech || self.limiter != live.limiter).into(),
            speech: self.speech,
            limiter: self.limiter,
            save_camera: (self.camera != initial.camera).into(),
            camera: self.camera,
            save_controller: (self.direct != live.direct || self.layout != live.layout).into(),
            direct: self.direct,
            layout: self.layout,
            save_display: (!paused || self.scale != initial.scale || self.bars != initial.bars)
                .into(),
            mode: self.mode,
            scale: self.scale,
            bars: self.bars,
            ..Preferences::default()
        };
        edits.picture(p, self.pad, live.picture, live.pad);
        edits
    }
}

impl Preferences {
    pub fn picture(&mut self, p: Picture, pad: i32, live: Picture, active_pad: i32) {
        self.pad = pad;
        self.look = p.look & BASIC;
        self.details = p.look & flags::LIGHTS;
        self.visuals = p.look & EXTRAS;
        let delta = p.look ^ live.look;
        self.save_presentation = (delta & BASIC != 0 || pad != active_pad).into();
        self.save_details = (delta & flags::LIGHTS != 0).into();
        self.save_visuals = (delta & EXTRAS != 0).into();
        self.texture = p.texture;
        self.save_upscaling = (p.texture != live.texture).into();
    }

    pub fn changed_look(&self) -> bool {
        self.save_presentation != 0 || self.save_details != 0 || self.save_visuals != 0
    }

    pub fn writes(mut self, reset: bool, paused: bool, unrecovered: u32) -> Self {
        let display = self.save_display;
        // A reset explicitly replaces all fallback values, even on a clean page.
        self.retry(if reset { u32::MAX } else { unrecovered });
        if paused {
            self.save_scene = 0;
            self.save_recording = 0;
            self.save_display = display;
        }
        self
    }

    /// Writing a basic appearance for the first time must preserve both
    /// the visible legacy texture choice and the current controller mode.
    pub fn preserve(
        &mut self,
        missing_texture: bool,
        missing_pad: bool,
        requested: bool,
        controller: impl FnOnce() -> (i32, Pad),
    ) {
        if self.save_presentation == 0 {
            return;
        }
        if missing_texture && self.texture != implicit_texture(self.look) {
            self.save_upscaling = 1;
        }
        if self.save_controller == 0 && missing_pad && (self.pad != 0 || requested) {
            self.save_controller = 1;
            (self.direct, self.layout) = controller();
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_blocked_retry_still_warns_about_an_earlier_partial_save() {
        use crate::profile::record::Kind;
        for (reason, pending) in [(Error::Partial, 0), (Error::Corrupt, Kind::Audio.bit())] {
            let error = PreferenceError {
                file: Some(Kind::Presentation),
                reason,
            };
            let body = save_notice(error, pending);
            let message = body.as_c_str().to_str().unwrap();
            assert!(message.contains("presentation.fcp"));
            assert!(message.contains("SOME FILES MAY HAVE CHANGED"));
            assert!(message.contains("ACTIVE SETTINGS UNCHANGED"));
            assert!(message.lines().all(|line| line.len() <= 55));
        }
    }

    #[test]
    fn exact_original_volume_and_device_only_when_enabled() {
        assert_eq!((percent(63), percent(64)), (50, 50));
        for original in 0..=127 {
            if percent(original) % 5 == 0 {
                assert_eq!(volume(percent(original) / 5, original), original);
            }
        }
        assert_eq!(volume(20, 0), 127);
        let mut a = Options {
            pad: 0,
            ..Options::default()
        };
        let b = a;
        a.device = 7;
        assert!(!a.changed(b, false));
        assert!(a.changed(b, true));
        a.layout.left = 2;
        assert_eq!(layout_name(a.layout), "DEFAULT");
        assert!(a.changed(b, false));
    }
    #[test]
    fn paused_retry_leaves_the_live_scene_and_recording_alone() {
        let a = Options::default();
        let mut b = a;
        b.picture.height = 1;
        b.picture.look = flags::DYNAMIC;
        b.record = 2;
        let e = b.edits(a, a, true);
        assert!(e.changed_look());
        assert_eq!(
            (e.save_details, e.save_presentation, e.save_visuals),
            (1, 0, 0)
        );
        let w = e.writes(false, true, u32::MAX);
        assert_eq!(
            (w.save_scene, w.save_recording, w.save_display, w.save_mix),
            (0, 0, 0, 1)
        );
        let w = a.edits(a, a, false).writes(true, false, 0);
        assert_eq!(
            (
                w.save_scene,
                w.save_camera,
                w.save_controller,
                w.save_visuals,
                w.save_display
            ),
            (1, 1, 1, 1, 1)
        );
    }
    #[test]
    fn legacy_defaults_survive_a_presentation_edit() {
        let a = Options::default();
        let mut b = a;
        b.picture.look = 7;
        assert_eq!(implicit_texture(7 | flags::GLOW), FOUR_X);
        let mut w = b.edits(a, a, false);
        w.preserve(true, true, false, || (0, Pad::PRESETS[1]));
        assert_eq!(
            (
                w.save_upscaling,
                w.texture,
                w.save_controller,
                w.direct,
                w.layout
            ),
            (1, 0, 1, 0, Pad::PRESETS[1])
        );
        let mut w = a.edits(a, a, false);
        w.preserve(true, true, true, || unreachable!());
        assert_eq!((w.save_upscaling, w.save_controller), (0, 0));
    }
    #[test]
    fn camera_memory_only_updates_matching_remembered_slots() {
        let mut saved = [Camera::ORIGINAL; 2];
        saved[0].start = Camera::REMEMBER;
        let mut live = saved;
        assert!(remembered(saved, live).is_none());
        live[0].cycle = 1;
        live[0].last = 3;
        live[1].last = 2;
        saved[0].last = 3;
        assert_eq!(
            remembered(
                [
                    Camera {
                        last: 0,
                        ..saved[0]
                    },
                    saved[1]
                ],
                live
            ),
            Some(saved)
        );
    }
}

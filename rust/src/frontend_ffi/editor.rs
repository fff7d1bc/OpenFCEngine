//! The page stack owns one draft. Only the home page can publish it.
use super::{preferences as prefs, *};
use crate::{
    dialogs::{self, Dialog, Line, Page},
    frontend::preferences::{Options, layout_name, percent, volume},
    input_ffi::{closing, pad},
    panel::{BACK, MAX_ROWS, REVERSE},
    panel_ffi::{self, modal},
    profile::settings::Camera,
    sdl_ffi::placement::Mode,
};
pub(super) mod controls;
mod display;
#[cfg(feature = "module-tests")]
#[path = "../module_tests/preferences.rs"]
mod fixture;

const BACK_TO_PREFS: &[u8] = b"BACK TO PREFERENCES";

fn dialog<'a>(title: Line<'a>, body: Line<'a>, labels: &[Line<'a>], page: Page<'a>) -> Dialog<'a> {
    let mut d = Dialog {
        title,
        body,
        rows: labels.len() as i32,
        page,
        ..Dialog::default()
    };
    d.labels[..labels.len()].copy_from_slice(labels);
    d
}
fn toggle(on: bool) -> &'static [u8] {
    if on { b"ON" } else { b"OFF" }
}
fn mode(id: i32) -> &'static str {
    text(Mode::from_id(id).name())
}
fn value<const N: usize>(t: &Text<N>) -> Line<'_> {
    t.as_c_str().to_bytes()
}

fn pick(
    title: Line<'_>,
    current: Line<'_>,
    hint: &str,
    names: &[Line<'_>],
    selected: i32,
) -> Option<i32> {
    let info = Text::<144>::new(format_args!("SELECTED   {}\n{hint}", ascii(current)));
    let mut d = dialog(title, value(&info), names, Page::Picker(selected));
    d.labels[d.rows as usize] = b"CANCEL";
    let mut focus = if selected < 0 { d.rows } else { selected };
    d.rows += 1;
    let choice = modal(&d, &mut focus);
    (0..d.rows - 1).contains(&choice).then_some(choice)
}

const CAMERAS: [Line<'static>; 8] = [
    b"STANDARD CAMERA",
    b"CLOSE-UP CAMERA",
    b"STANDARD SIDE CAMERA",
    b"CLOSE-UP SIDE CAMERA",
    b"SKY CAMERA",
    b"CROWD CONTROL CAMERA",
    b"CROWD CONTROL SIDE CAMERA",
    b"REMEMBER LAST",
];
const _: () = assert!(CAMERAS.len() == Camera::REMEMBER as usize + 1);

fn camera_settings(o: &mut Options, player: &mut usize) {
    const CYCLE: usize = dialogs::CAMERA_CYCLE as usize;
    const RESET: usize = dialogs::CAMERA_RESET as usize;
    let mut focus = 0;
    while !closing() {
        let c = &mut o.camera[*player];
        let last = Text::<64>::new(format_args!(
            "REMEMBERED VIEW    {}",
            ascii(CAMERAS[c.last as usize])
        ));
        let mut d = dialog(
            b"CAMERA",
            b"SAVE IN PREFERENCES. THE STARTING CAMERA APPLIES NEXT MISSION.",
            &[b"EDIT PLAYER", b"STARTING CAMERA", b"ALLOW MISSION CHANGES"],
            Page::Camera(c.cycle.into()),
        );
        d.rows = (RESET + 2) as i32;
        d.labels[RESET] = if *player == 0 {
            b"RESET PLAYER 1"
        } else {
            b"RESET PLAYER 2"
        };
        d.labels[RESET + 1] = BACK_TO_PREFS;
        d.values[0] = Some(if *player == 0 {
            b"PLAYER 1"
        } else {
            b"PLAYER 2"
        });
        d.values[1] = Some(CAMERAS[c.start as usize]);
        d.values[2] = Some(toggle(c.mission != 0));
        let mut hints: [Line<'_>; MAX_ROWS] = [b""; MAX_ROWS];
        hints[0] = b"SELECT TO SWITCH BETWEEN PLAYER 1 AND PLAYER 2.";
        hints[1] = if c.start == Camera::REMEMBER {
            value(&last)
        } else {
            b"YOUR STARTING VIEW CAN BE OUTSIDE THE CYCLE."
        };
        hints[2] = if c.mission != 0 {
            b"MISSIONS CAN SWITCH YOUR CAMERA DURING PLAY."
        } else {
            b"IGNORE CAMERA SWITCHES REQUESTED BY MISSIONS."
        };
        hints[RESET] = b"RESTORE CAMERA DEFAULTS FOR THIS PLAYER ONLY.";
        hints[RESET + 1] = b"CHOOSE SAVE CHANGES IN PREFERENCES TO APPLY.";
        for (i, &name) in CAMERAS[..7].iter().enumerate() {
            d.labels[CYCLE + i] = name;
            hints[CYCLE + i] = if c.cycle == 1 << i {
                b"CHECK ANOTHER CAMERA BEFORE REMOVING THIS ONE."
            } else if c.cycle & (1 << i) != 0 {
                b"SELECT TO REMOVE THIS VIEW FROM THE CYCLE."
            } else {
                b"SELECT TO ADD THIS VIEW TO THE CYCLE."
            }
        }
        d.hints = Some(hints);
        let choice = modal(&d, &mut focus);
        if !(0..=dialogs::CAMERA_RESET).contains(&choice) || closing() {
            break;
        }
        focus = choice;
        match choice {
            0 => *player ^= 1,
            1 => {
                if let Some(index) = pick(
                    b"STARTING CAMERA",
                    CAMERAS[c.start as usize],
                    "REMEMBER LAST USES YOUR LAST MANUAL CHOICE.",
                    &CAMERAS,
                    c.start.into(),
                ) {
                    c.start = index as u8;
                }
            }
            2 => c.mission ^= 1,
            dialogs::CAMERA_RESET => {
                if prompt(
                    c"RESET CAMERA?",
                    if *player == 0 {
                        c"RESTORE PLAYER 1 CAMERA DEFAULTS?"
                    } else {
                        c"RESTORE PLAYER 2 CAMERA DEFAULTS?"
                    },
                    c"RESET CAMERA",
                ) {
                    *c = Camera::ORIGINAL;
                }
            }
            _ => {
                let mask = c.cycle ^ (1 << (choice - dialogs::CAMERA_CYCLE));
                if mask != 0 {
                    c.cycle = mask;
                }
            }
        }
    }
}

fn audio(o: &mut Options, base: Options) {
    let mut focus = 0;
    while !closing() {
        let levels = [percent(o.effects), percent(o.music), o.speech]
            .map(|n| Text::<16>::new(format_args!("{n}%")));
        let steps = [
            (o.effects * 20 + 63) / 127,
            (o.music * 20 + 63) / 127,
            o.speech / 10,
        ];
        let mut d = dialog(
            b"AUDIO",
            b"100% SPEECH IS THE ORIGINAL LEVEL.",
            &[
                b"SOUND FX",
                b"MUSIC",
                b"SPEECH",
                b"PEAK LIMITER",
                BACK_TO_PREFS,
            ],
            Page::Audio(steps),
        );
        for (i, v) in levels.iter().enumerate() {
            d.values[i] = Some(value(v))
        }
        d.values[3] = Some(toggle(o.limiter != 0));
        let (choice, drag) = panel_ffi::adjust(&d, &mut focus);
        if choice == BACK || choice == 4 || closing() {
            return;
        }
        let (row, dir) = setting(choice);
        let step = |i: usize| {
            if i as i32 == drag.dragging {
                drag.level
            } else {
                (steps[i] + dir).clamp(0, 20)
            }
        };
        match row {
            0 => o.effects = volume(step(0), base.effects),
            1 => o.music = volume(step(1), base.music),
            2 => {
                o.speech = if drag.dragging == 2 {
                    drag.level * 10
                } else {
                    (o.speech + 10 * dir).clamp(0, 200)
                }
            }
            3 => o.limiter ^= 1,
            _ => {}
        }
    }
}

// Decode the accepted row once. A wheel or key event may have moved
// focus since the initial mouse press.
fn setting(choice: i32) -> (i32, i32) {
    (choice % REVERSE, if choice / REVERSE == 1 { -1 } else { 1 })
}

pub(super) fn record_label(policy: i32) -> &'static str {
    match policy {
        2 => "ASK",
        1 => "ALWAYS",
        _ => "OFF",
    }
}
// Recording started with just Off and Always. Ask was added later.
const RECORD: [i32; 3] = [0, 2, 1];
pub(super) fn record_step(policy: i32, dir: i32) -> i32 {
    RECORD[(RECORD.iter().position(|&n| n == policy).unwrap_or(0) as i32 + dir).rem_euclid(3)
        as usize]
}
fn recording(policy: i32) -> i32 {
    let names = RECORD.map(|n| record_label(n).as_bytes());
    let current = RECORD.iter().position(|&n| n == policy).unwrap_or(0);
    pick(
        b"RECORD MATCHES",
        names[current],
        "ASK PROMPTS BEFORE STARTING EACH MATCH.",
        &names,
        current as i32,
    )
    .map_or(policy, |i| RECORD[i as usize])
}

fn home(o: Options, focus: &mut i32, dirty: bool, paused: bool) -> i32 {
    let p = o.picture;
    let size = display::target(p.height, p.aspect);
    let status: Line<'_> = if prefs::failed() != 0 {
        b"\x01SOME FILES MAY HAVE CHANGED. RETRY SAVE IN MAIN MENU."
    } else if !paused && prefs::settings().restart(p) {
        if dirty {
            b"\x01RESTART REQUIRED AFTER SAVING CHANGES."
        } else {
            b"\x01RESTART REQUIRED. QUIT AND REOPEN THE GAME."
        }
    } else if dirty {
        b"\x01UNSAVED CHANGES"
    } else if paused {
        b"SAVE CHANGES BEFORE YOU RESUME."
    } else {
        b"CHANGES APPLY WHEN YOU SAVE."
    };
    let mut d = dialog(
        b"PREFERENCES",
        b"",
        &[
            b"DISPLAY",
            b"CONTROLS",
            b"AUDIO",
            b"RECORD MATCHES",
            b"CAMERA",
            b"RESTORE DEFAULTS",
            b"SAVE CHANGES",
            if paused { b"BACK TO PAUSE" } else { b"BACK" },
        ],
        Page::Home(status),
    );
    if paused {
        d.inactive = (1 << 3) | (1 << 5);
        #[cfg(not(feature = "module-tests"))]
        if crate::camera_ffi::preferences(|p| p.temporary()) {
            d.inactive |= 1 << 4;
        }
    }
    let lines: [Text<64>; 5] = [
        Text::new(format_args!(
            "{}    {}X{}    {}    {}",
            mode(o.mode),
            size.w,
            size.h,
            prefs::aspect(p.height, p.aspect),
            if p.height != 0 {
                ascii(p.label())
            } else {
                "ORIGINAL"
            }
        )),
        Text::new(format_args!(
            "KEYBOARD    GAMEPAD {}",
            if o.pad == 0 {
                "OFF"
            } else if o.direct != 0 {
                layout_name(o.layout)
            } else {
                "LEGACY KEYS"
            }
        )),
        Text::new(format_args!(
            "EFFECTS {}%    MUSIC {}%    SPEECH {}%",
            percent(o.effects),
            percent(o.music),
            o.speech
        )),
        Text::new(format_args!(
            "{}    {}",
            record_label(o.record),
            if paused {
                "CHANGE IN THE MAIN MENU"
            } else {
                match o.record {
                    2 => "ASK BEFORE EACH MATCH",
                    1 => "SAVE EACH MATCH SEPARATELY",
                    _ => "NO AUTOMATIC REPLAYS",
                }
            }
        )),
        Text::new(format_args!(
            "P1  {}    P2  {}",
            ascii(CAMERAS[o.camera[0].start as usize]),
            ascii(CAMERAS[o.camera[1].start as usize])
        )),
    ];
    for (i, line) in lines.iter().enumerate() {
        d.values[i] = Some(value(line))
    }
    display::sized(d, focus)
}

fn edit(paused: bool) {
    let initial = prefs::initial(paused);
    let mut o = initial;
    crate::log!("audio current effects={} music={}", o.effects, o.music);
    let (mut focus, mut player, mut reset) = (0, 0, false);
    while !closing() {
        let retry = prefs::failed() != 0 && !paused;
        let dirty = reset || retry || o.changed(initial, prefs::forced());
        let mut choice = home(o, &mut focus, dirty, paused);
        if closing() {
            return;
        }
        if choice == BACK || choice == 7 {
            if !dirty {
                return;
            }
            let body = if retry {
                c"DISCARD WILL LEAVE FILES AS THEY ARE. RETRY SAVE?"
            } else if !paused && prefs::settings().restart(o.picture) {
                c"RESTART REQUIRED AFTER SAVING CHANGES."
            } else {
                c"SAVE YOUR CHANGES BEFORE LEAVING?"
            };
            match choose(Panel::new(
                c"UNSAVED CHANGES",
                body,
                &[c"SAVE CHANGES", c"DISCARD CHANGES", c"KEEP EDITING"],
            )) {
                0 => choice = 6,
                1 => return,
                _ => continue,
            }
        }
        let (row, dir) = setting(choice);
        if choice == 6 {
            if prefs::commit(o, initial, reset, paused) {
                return;
            }
        } else if row == 3 {
            o.record = if choice < REVERSE {
                recording(o.record)
            } else {
                record_step(o.record, dir)
            };
        } else if choice == 5 {
            if prompt(c"RESTORE DEFAULTS?",c"RESET DISPLAY, APPEARANCE, CONTROLS, AUDIO,\nCAMERA AND RECORDING? SAVES AND REPLAYS STAY.\nCHOOSE SAVE CHANGES TO APPLY.",c"RESTORE DEFAULTS"){
                o=Options::default();
                reset=true;
            }
        } else if choice < REVERSE {
            match row {
                0 => display::edit(&mut o, paused),
                1 => controls::edit(&mut o),
                2 => audio(&mut o, if reset { Options::default() } else { initial }),
                4 => camera_settings(&mut o, &mut player),
                _ => continue,
            }
            focus = row;
        }
    }
}

pub(super) fn preferences(paused: bool) {
    edit(paused);
    let requested = prefs::settings().pad != 0;
    pad::request(requested);
    if !requested && !prefs::forced() {
        pad::shutdown()
    }
    pad::scan_end();
}

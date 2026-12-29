//! Requested display settings stay fixed while the window resizes.
//! Only the current desktop size is measured again on a resize event.
use super::*;
use crate::{
    dialogs::{
        Display,
        picture::{self, Edit, Picture, RATIOS, RESOLUTION, TEXTURES},
    },
    frontend::display::{Control, MENU},
    profile::settings::FLASH,
    render::{classic::brightness, output, screen::Scale},
};

pub(super) fn target(height: i32, aspect: i32) -> Pixels {
    if height == 0 {
        output::ORIGINAL
    } else {
        output::target(height, aspect)
    }
}

struct Measured<'a> {
    caption: Text<128>,
    page: Dialog<'a>,
}
pub(super) fn measure() -> Text<128> {
    let s = desktop::sizes();
    let mode = mode(desktop::mode());
    let driver = if s.driver.is_null() {
        ""
    } else {
        // SAFETY: the installed device retains the driver name until a
        // change of renderer. Copy it before the next event dispatch.
        text(unsafe { CStr::from_ptr(s.driver) })
    };
    let driver = driver.to_ascii_uppercase();
    let Pixels { w, h } = s.game;
    let Pixels { w: x, h: y } = s.view;
    if s.hd != 0 {
        Text::new(format_args!(
            "NOW   {mode}    HD {driver}  {w}X{h}    VIEW  {x}X{y}"
        ))
    } else {
        let gap = if s.driver.is_null() { "" } else { " " };
        Text::new(format_args!(
            "NOW   {mode}    SOFTWARE  {w}X{h}    {driver}{gap}OUTPUT  {x}X{y}"
        ))
    }
}
impl panel_ffi::Updating for Measured<'_> {
    fn resize(&mut self) {
        self.caption = measure()
    }
    fn view(&self) -> Dialog<'_> {
        Dialog {
            body: value(&self.caption),
            ..self.page
        }
    }
}
pub(super) fn sized(page: Dialog<'_>, focus: &mut i32) -> i32 {
    panel_ffi::modal_live(
        &mut Measured {
            caption: measure(),
            page,
        },
        focus,
    )
}

fn status(o: Options, paused: bool) -> Line<'static> {
    let p = o.picture;
    if paused {
        b"CHANGE WINDOW MODE, RESOLUTION AND ASPECT RATIO IN THE MAIN MENU."
    } else if prefs::settings().restart(p) {
        b"RESTART REQUIRED AFTER SAVING IN PREFERENCES."
    } else if p.height != 0 && !desktop::active() && !desktop::can_switch() {
        b"HD UNAVAILABLE. RUNNING AT 480P."
    } else if p.height == 0 && o.scale == Scale::Integer as i32 {
        b"INTEGER USES WHOLE 640X480 STEPS. BORDERS MAY APPEAR."
    } else if p.height == 0 {
        b"480P IS 4:3. CHOOSE 720P OR HIGHER FOR WIDESCREEN AND HD EFFECTS."
    } else if p.aspect == 0 {
        b"4:3 KEEPS THE HUD CENTERED. CHOOSE 16:9 OR 16:10 FOR WIDESCREEN."
    } else {
        b"SAVE CHANGES IN PREFERENCES TO APPLY."
    }
}

pub(super) fn page(o: Options, paused: bool) -> Dialog<'static> {
    let p = o.picture;
    let size = target(p.height, p.aspect);
    let aspect = prefs::aspect(p.height, p.aspect).as_bytes();
    let view = Display {
        width: size.w,
        height: size.h,
        locked: paused,
        aspect,
        status: status(o, paused),
        ..Display::default()
    };
    MENU.page(o, mode(o.mode).as_bytes(), view)
}

fn size(p: &mut Picture, resolution: bool, title: Line<'_>, current: Line<'_>) {
    let labels = if resolution {
        RESOLUTION.as_slice()
    } else {
        RATIOS.as_slice()
    };
    let lines: [Text<36>; 4] = core::array::from_fn(|i| {
        if i >= labels.len() {
            return Text::EMPTY;
        }
        let size = if resolution {
            target(i as i32, p.aspect)
        } else {
            target(p.height, i as i32)
        };
        Text::new(format_args!(
            "{:<13} {:>4}X{:<4}",
            ascii(labels[i]),
            size.w,
            size.h
        ))
    });
    let names = lines.each_ref().map(value);
    let (selected, hint) = if resolution {
        (
            &mut p.height,
            "480P ORIGINAL USES SOFTWARE. HD USES THE GPU.",
        )
    } else {
        (&mut p.aspect, "THE GAME FITS THIS VIEW INSIDE YOUR WINDOW.")
    };
    if let Some(next) = pick(title, current, hint, &names[..labels.len()], *selected) {
        *selected = next;
    }
}

pub(super) fn edit(o: &mut Options, paused: bool) {
    let mut focus = 0;
    while !closing() {
        let d = page(*o, paused);
        let choice = sized(d, &mut focus);
        let (row, _) = setting(choice);
        if closing() {
            return;
        }
        let Some(control) = MENU.control(row) else {
            return;
        };
        let (title, current) = (d.label(row), d.value(row).unwrap_or_default());
        let p = &mut o.picture;
        match control {
            Control::Window => {
                if let Some(mode) = pick(
                    title,
                    current,
                    "BORDERLESS FILLS THE MONITOR WITHOUT A FRAME.",
                    &[mode(0).as_bytes(), mode(1).as_bytes(), mode(2).as_bytes()],
                    o.mode,
                ) {
                    o.mode = mode;
                }
            }
            Control::Resolution | Control::Aspect => {
                size(p, control == Control::Resolution, title, current)
            }
            Control::Scaling => {
                if let Some(scale) = pick(
                    title,
                    current,
                    "HOW THE ORIGINAL 640X480 IMAGE FILLS THE VIEW.",
                    &Scale::ALL.map(|s| s.name().to_bytes()),
                    o.scale,
                ) {
                    o.scale = scale;
                }
            }
            Control::Bars => o.bars ^= 1,
            Control::Adjust(Edit::Preset) => {
                if let Some(next) = pick(
                    title,
                    current,
                    "BOTH USE THE HD RENDERER. CHOOSE 480P FOR ORIGINAL.",
                    &[b"CLASSIC", b"ENHANCED"],
                    p.preset(),
                ) && next != p.preset()
                {
                    p.apply(next)
                }
            }
            Control::Adjust(Edit::Upscaling) => {
                let selected = TEXTURES
                    .iter()
                    .position(|&t| t == p.texture)
                    .map_or(-1, |i| i as i32);
                if let Some(next) = pick(
                    title,
                    current,
                    "LARGER TEXTURES USE MORE VIDEO MEMORY.",
                    &TEXTURES.map(picture::texture_name),
                    selected,
                ) {
                    p.texture = TEXTURES[next as usize]
                }
            }
            Control::Effects => effects(p),
            Control::Adjust(edit) => p.adjust(edit, false, 0),
            Control::Back => return,
        }
    }
}

fn effects(p: &mut Picture) {
    const LEVELS: [Line<'static>; 9] = [
        b"-4", b"-3", b"-2", b"-1", b"DEFAULT", b"+1", b"+2", b"+3", b"+4",
    ];
    const EDITS: [Edit; 5] = [
        Edit::Glows,
        Edit::Lights,
        Edit::Actors,
        Edit::Barriers,
        Edit::Fire,
    ];
    let mut descriptions: [Line<'_>; MAX_ROWS] = [b""; MAX_ROWS];
    descriptions[..7].copy_from_slice(&[
        b"ADJUST LIGHT AND DARK TONES",
        b"DIM FULL-SCREEN FLASHES",
        b"BLEND GLOWS INTO UNEVEN GROUND",
        b"LIGHT THE GROUND AND WALLS",
        b"LET WEAPONS LIGHT NEARBY UNITS",
        b"NEEDS DYNAMIC LIGHTS OR UNIT LIGHTING",
        b"SOFTEN FLAMES AT THE GROUND",
    ]);
    let mut hints: [Line<'_>; MAX_ROWS] = [b""; MAX_ROWS];
    hints[..8].copy_from_slice(&[
        if p.height != 0 {
            b"ADJUST WORLD TEXTURES. THE HUD STAYS THE SAME."
        } else {
            b"AT 480P THIS CHANGES THE WHOLE GAME PICTURE."
        },
        b"DIMS FLASHES FROM NEARBY BLASTS AND TELEPORTS.",
        b"FADE SHARP EDGES WHERE GLOWS MEET UNEVEN GROUND.",
        b"FLASHES AND FIRE LIGHT NEARBY SURFACES.",
        b"WORKS WITH OR WITHOUT DYNAMIC LIGHTS ON THE GROUND.",
        b"REDUCES LIGHT SPILL THROUGH VISIBLE SOLID WALLS.",
        b"FADE THE EDGE WHERE A FLAME MEETS THE TERRAIN.",
        b"SAVE CHANGES IN PREFERENCES TO APPLY.",
    ]);
    let size = target(p.height, p.aspect);
    let subtitle = Text::<80>::new(format_args!(
        "GAME VIEW    {}X{}    {}",
        size.w,
        size.h,
        prefs::aspect(p.height, p.aspect)
    ));
    let mut focus = 0;
    while !closing() {
        let level = brightness(p.look);
        let view = Display {
            first_hd: 2,
            descriptions: Some(descriptions),
            brightness: level,
            pickers: 1,
            status: if p.height != 0 {
                b"ENHANCED TURNS ON ALL FIVE HD EFFECTS. VISIBILITY STAYS AS SET."
            } else {
                b"CHOOSE 720P OR HIGHER IN DISPLAY TO USE THE HD EFFECTS."
            },
            ..Display::default()
        };
        let mut d = dialog(
            b"PICTURE OPTIONS",
            value(&subtitle),
            &[
                b"BRIGHTNESS",
                b"SCREEN FLASH",
                b"SOFT GLOWS",
                b"DYNAMIC LIGHTS",
                b"UNIT LIGHTING",
                b"WALLS BLOCK LIGHT",
                b"SOFT FIRE EDGES",
                b"BACK TO DISPLAY",
            ],
            Page::Display(view),
        );
        d.hints = Some(hints);
        d.values[0] = Some(LEVELS[(level + 4) as usize]);
        d.values[1] = Some(if p.look & FLASH != 0 {
            b"REDUCED"
        } else {
            b"NORMAL"
        });
        for (i, edit) in EDITS.into_iter().enumerate() {
            d.values[i + 2] = Some(p.value(edit));
            if p.height == 0 || (edit == Edit::Barriers && !p.receivers()) {
                d.inactive |= 1 << (i + 2)
            }
        }
        let choice = modal(&d, &mut focus);
        if closing() || choice < 0 {
            return;
        }
        let (row, dir) = setting(choice);
        focus = row;
        match row {
            0 => {
                if let Some(index) = pick(
                    d.labels[0],
                    d.values[0].unwrap(),
                    "DARKER     -4      DEFAULT      +4     BRIGHTER",
                    &LEVELS,
                    level + 4,
                ) {
                    p.set_brightness(index - 4)
                }
            }
            1 => p.look ^= FLASH,
            2..=6 => p.adjust(EDITS[row as usize - 2], dir < 0, 0),
            _ => return,
        }
    }
}

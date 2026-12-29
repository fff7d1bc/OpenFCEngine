//! The Display page draws and selects the same rows. Only the layout
//! cares where the two columns and the footer start.
use super::preferences::{BACK_TO_PREFS, Options};
use crate::{
    dialogs::{
        Dialog, Display, Line, Page,
        picture::{Edit, RESOLUTION},
    },
    panel::MAX_ROWS,
    render::screen::Scale,
};

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Control {
    Window,
    Resolution,
    Aspect,
    Scaling,
    Bars,
    Adjust(Edit),
    Effects,
    Back,
}
use Control::*;

type Row = (Control, Line<'static>, Line<'static>);
pub struct Menu {
    screen: [Row; 5],
    hd: [Row; 6],
    footer: [Row; 2],
}

#[rustfmt::skip]
pub const MENU: Menu = Menu {
    screen: [
        (Window,                  b"WINDOW MODE",         b"BORDERLESS FILLS THE MONITOR. F11 SWITCHES IN PLAY."),
        (Resolution,              b"RESOLUTION",          b"480P ORIGINAL USES THE CPU. HD USES THE GPU."),
        (Aspect,                  b"ASPECT RATIO",        b"CHOOSE THE SHAPE OF THE GAME VIEW."),
        (Scaling,                 b"480P SCALING",        b"F12 CYCLES THE FIVE FILTERS DURING 480P PLAY."),
        (Bars,                    b"SIDE BARS",           b"BLACK OR BLURRED BORDERS AROUND MENUS AND 480P PLAY."),
    ],
    hd: [
        (Adjust(Edit::Preset),    b"HD PRESET",           b"CLASSIC AND ENHANCED BOTH USE HD GPU RENDERING."),
        (Adjust(Edit::Hud),       b"HUD",                 b"MOVE THE HUD TO THE SIDES OF THE WIDESCREEN VIEW."),
        (Adjust(Edit::Shadows),   b"SHADOWS",             b"SURFACE SHADOWS FOLLOW THE GROUND BELOW EACH UNIT."),
        (Adjust(Edit::Filter),    b"TEXTURE FILTERING",   b"SOFT FILTERING BLENDS NEARBY PIXELS DURING PLAY."),
        (Adjust(Edit::Upscaling), b"TEXTURE UPSCALING",   b"ENLARGE WORLD TEXTURES WHEN THE MISSION LOADS."),
        (Adjust(Edit::Msaa),      b"EDGES",               b"4X MSAA SMOOTHS EDGES AND USES MORE VIDEO MEMORY."),
    ],
    footer: [
        (Effects,                 b"PICTURE OPTIONS",     b"BRIGHTNESS, SCREEN FLASH, LIGHTING AND HD EFFECTS."),
        (Back,                    BACK_TO_PREFS,          b"CHOOSE SAVE CHANGES IN PREFERENCES TO APPLY."),
    ],
};

impl Menu {
    fn rows(&self) -> impl Iterator<Item = Row> {
        self.screen
            .iter()
            .chain(&self.hd)
            .chain(&self.footer)
            .copied()
    }

    pub fn control(&self, row: i32) -> Option<Control> {
        self.rows()
            .nth(usize::try_from(row).ok()?)
            .map(|item| item.0)
    }

    pub fn page(
        &self,
        o: Options,
        mode: Line<'static>,
        mut view: Display<'static>,
    ) -> Dialog<'static> {
        let p = o.picture;
        let mut d = Dialog {
            title: b"DISPLAY",
            ..Dialog::default()
        };
        let mut hints: [Line<'_>; MAX_ROWS] = [b""; MAX_ROWS];
        view.first_hd = self.screen.len() as i32;
        for (i, (control, label, hint)) in self.rows().enumerate() {
            d.rows += 1;
            d.labels[i] = label;
            hints[i] = hint;
            d.values[i] = match control {
                Window => Some(mode),
                Resolution => Some(RESOLUTION[p.height as usize]),
                Aspect => Some(view.aspect),
                Scaling => Some(Scale::ALL[o.scale as usize].name().to_bytes()),
                Bars => Some(if o.bars != 0 { b"BLUR" } else { b"BLACK" }),
                Adjust(edit) => Some(p.value(edit)),
                Effects | Back => None,
            };
            let disabled = match control {
                Window | Resolution => view.locked,
                Aspect => view.locked || p.height == 0,
                Scaling => p.height != 0,
                Adjust(edit) => p.height == 0 || (edit == Edit::Hud && p.aspect == 0),
                Bars | Effects | Back => false,
            };
            if disabled {
                d.inactive |= 1 << i;
            }
            if matches!(
                control,
                Window | Resolution | Aspect | Scaling | Adjust(Edit::Preset | Edit::Upscaling)
            ) {
                view.pickers |= 1 << i;
            }
        }
        d.hints = Some(hints);
        d.page = Page::Display(view);
        d
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::dialogs::navigation::{Action, Adjustment, Cursor};

    #[test]
    fn reordering_the_columns_moves_actions_hints_and_disabled_targets_together() {
        let mut menu = MENU;
        menu.screen.swap(2, 3); // Scaling before Aspect Ratio.
        menu.hd.swap(1, 4); // Upscaling before HUD.
        let mut o = Options::default();
        o.picture.texture = 3;
        for (height, locked) in [(0, false), (1, false), (1, true)] {
            o.picture.height = height;
            let view = Display {
                aspect: b"4:3",
                locked,
                ..Display::default()
            };
            let d = menu.page(o, b"WINDOWED", view);
            let Page::Display(v) = d.page else {
                unreachable!()
            };
            assert_eq!(v.first_hd, 5);
            assert_eq!(d.label(2), b"480P SCALING");
            assert!(d.hint(2).starts_with(b"F12"));
            assert_eq!(d.value(2).unwrap(), b"sharp");
            assert_eq!(d.label(6), b"TEXTURE UPSCALING");
            assert!(d.hint(6).starts_with(b"ENLARGE"));
            assert_eq!(d.value(6).unwrap(), b"4X");
            assert_eq!(v.pickers, 0b1111 | 1 << 5 | 1 << 6);
            assert_eq!(d.enabled(3), height != 0 && !locked);
            assert!(!d.enabled(9)); // HUD stays centered in 4:3.
            let (enabled, disabled, expected) = if height == 0 {
                (2, 6, Control::Scaling)
            } else {
                (6, 2, Control::Adjust(Edit::Upscaling))
            };
            let mut cursor = Cursor::begin(&d, 4, Adjustment::IDLE).unwrap();
            for row in [disabled, enabled] {
                let b = d.rect(row);
                let (x, y) = (f64::from(b.x + 12), f64::from(b.y + 12));
                cursor.press(&d, x, y);
                let action = cursor.release(&d, x, y);
                if row == disabled {
                    assert_eq!((action, cursor.focus), (Action::Stay, 4));
                } else {
                    assert_eq!((action, cursor.focus), (Action::Leave(row), row));
                    assert_eq!(menu.control(row), Some(expected));
                }
            }
        }
        assert_eq!(menu.control(-1), None);
        assert_eq!(menu.control(13), None);
    }
}

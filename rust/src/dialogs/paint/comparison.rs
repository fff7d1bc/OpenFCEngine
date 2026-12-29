use super::*;
use crate::{
    dialogs::{
        compare::{Command::*, Comparison, Page as Drawer},
        picture::{Picture, RATIOS},
    },
    profile::settings::AA,
    render::output::{Pixels, target},
};

#[derive(Clone, Copy)]
pub struct Image {
    pub picture: Picture,
    pub size: Pixels,
    pub unavailable: i32,
    pub coverage: i32,
}
fn ascii(bytes: &[u8]) -> &str {
    core::str::from_utf8(bytes).unwrap_or_default()
}
fn hint<'a>(c: &Comparison, view: Image, pad: bool, pair: &'a mut Text<68>) -> &'a [u8] {
    if let Some(message) = c.message {
        return message;
    }
    match c.current() {
        Some(Pair) => {
            let size = target(c.hd.height, c.hd.aspect);
            *pair = Text::new(format_args!(
                "{}ORIGINAL + {} {}X{}",
                if pad { "" } else { "SHIFT+P   " },
                ascii(c.hd.label()),
                size.w,
                size.h
            ));
            pair.as_c_str().to_bytes()
        }
        Some(Save) if pad => b"SAVE THIS VIEW WITHOUT CONTROLS OR ZOOM",
        Some(Save) => b"P   SAVE THIS VIEW WITHOUT CONTROLS OR ZOOM",
        Some(Settings) => b"CHANGE HD SIZE, ASPECT AND EFFECTS",
        Some(Done) if c.preview_only => b"RETURN WITHOUT CHANGING THE GAME",
        Some(Done) => b"KEEP EFFECTS. YOUR DISPLAY SIZE STAYS THE SAME.",
        _ if view.unavailable & AA != 0 => b"4X MSAA UNAVAILABLE",
        _ if view.unavailable != 0 => b"SOME EFFECTS UNAVAILABLE HERE",
        _ if view.coverage == 2 => b"NO MATCHING TEXTURES IN THIS VIEW",
        _ if view.coverage == 1 => b"SOME TEXTURES USE ORIGINAL ART",
        _ if c.zoom => b"3X ZOOM    PHOTOS KEEP THE FULL VIEW",
        _ if pad => b"D-PAD   MOVE      A   SELECT      B   DONE",
        _ => b"TAB   SWITCH     SPACE   HIDE     Z   ZOOM",
    }
}
impl<C: Canvas> Paint<'_, C> {
    pub fn comparison(&mut self, c: &Comparison, view: Image, pad: bool) {
        let pic = view.picture;
        let (name, aspect) = if pic.height == 0 {
            ("ORIGINAL", 0)
        } else {
            (ascii(pic.label()), pic.aspect as usize)
        };
        let title = Text::<68>::new(format_args!(
            "{name}   {}X{}   {}",
            view.size.w,
            view.size.h,
            ascii(RATIOS[aspect])
        ));
        let title = title.as_c_str().to_bytes();
        let items = c.items();
        if c.page == Drawer::Bar {
            self.rect(10, 808, 1260, 126, INK);
            self.rect(10, 808, 1260, 2, LINE);
            self.caption(285, 836, 520, title, 3, WATER);
            let mut pair = Text::<68>::EMPTY;
            self.caption(
                900,
                836,
                698,
                hint(c, view, pad, &mut pair),
                2,
                if c.message.is_some() { GOLD } else { ICE },
            );
            for (i, &(command, name)) in items.iter().enumerate() {
                let b = c.rect(i as i32);
                self.button(b, name, i as i32 == c.focus, false);
                if command == if c.original { Original } else { Hd } {
                    self.rect(2 * b.x + 14, 2 * (b.y + b.h) - 6, 2 * b.w - 28, 5, GOLD)
                }
            }
            return;
        }
        let rows = c.count();
        let last = c.rect(rows - 1);
        let y = 2 * c.rect(0).y - 68;
        let bottom = 2 * (last.y + last.h);
        self.rect(11, y, 562, bottom - y + 80, INK);
        self.rect(11, y, 562, 2, LINE);
        self.rect(11, bottom + 78, 562, 2, LINE);
        let (action, label) = items[c.focus as usize];
        self.caption(
            292,
            y + 34,
            532,
            if c.picker >= 0 {
                label
            } else if c.page == Drawer::Settings {
                b"HD VIEW"
            } else {
                b"PICTURE OPTIONS"
            },
            3,
            WATER,
        );
        for i in 0..rows {
            let b = c.rect(i);
            if c.picker >= 0 {
                let name = if i == rows - 1 {
                    b"BACK"
                } else {
                    action.label(i)
                };
                self.button(b, name, i == c.picker, false);
                if i == action.selected(c.hd) {
                    self.check(2 * b.x + 25, 2 * b.y + b.h)
                }
            } else {
                let (command, name) = items[i as usize];
                self.picture(
                    b,
                    name,
                    c.value(command),
                    i == c.focus,
                    c.disabled(command),
                    command.choices() != 0,
                )
            }
        }
        let hint = c.message.unwrap_or(match action {
            Flash => b"SCREEN FLASH CHANGES ON RESUME",
            Size | Aspect => b"PHOTO SIZE ONLY. WINDOW STAYS THE SAME.",
            Hide => b"CLICK OR PRESS A KEY TO SHOW CONTROLS",
            Zoom => b"PHOTOS KEEP THE FULL VIEW",
            _ if c.preview_only => b"PREVIEW ONLY. YOUR SETTINGS STAY THE SAME.",
            _ => b"DONE KEEPS YOUR HD EFFECTS",
        });
        self.caption(292, bottom + 23, 542, title, 2, WATER);
        self.caption(292, bottom + 54, 542, hint, 2, GOLD);
    }
}

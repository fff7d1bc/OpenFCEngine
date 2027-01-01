use super::{
    compare::{Command, Comparison},
    navigation::{Action, Adjustment, Cursor},
    paint::{Canvas, Frame, Paint},
    picture::{Edit, Picture},
    *,
};
use crate::{
    input::scan::{Modifiers, Scan},
    panel,
    render::output::Pixels,
};

fn begin(d: &Dialog<'_>, focus: i32) -> Cursor {
    Cursor::begin(d, focus, Adjustment::IDLE).unwrap()
}

#[test]
fn panel_hits_follow_pixels_at_one_and_a_half_times_window_density() {
    let window = Pixels { w: 1280, h: 720 };
    let output = Pixels { w: 1920, h: 1080 };
    let hit = |x| layout::pointer(window, output, x, 360.);
    // The panel spans output pixels 240 through 1679. Moving less than
    // one window unit can already reach the next half-unit on the panel.
    assert_eq!(hit(159.75), (-0.5, 240.));
    assert_eq!(hit(160.), (0., 240.));
    assert_eq!(hit(160.75), (0.5, 240.));
    assert_eq!(hit(1120.), (640., 240.));
}

#[test]
fn buttons_use_the_displayed_pixel_after_fractional_letterboxing() {
    for width in [319, 640, 853, 1024, 1201, 1919, 2560] {
        let output = Pixels { w: width, h: 903 };
        let b = layout::fit(output);
        for x in 0..width {
            let (cx, _) = layout::pointer(output, output, x as f32, 10.);
            let index = (cx * 2.) as i32;
            if x < b.x {
                assert_eq!(index, -1)
            } else if x >= b.x + b.w {
                assert_eq!(index, 1280)
            } else {
                let edge = |i| b.x + (i * b.w + 640) / 1280;
                assert!(x >= edge(index) && x < edge(index + 1));
            }
        }
    }
}

#[test]
fn live_settings_keep_arrow_locations_independent_of_label_width() {
    let mut d = Dialog {
        rows: 3,
        cells: 12,
        page: Page::Rows,
        ..Dialog::default()
    };
    d.labels[0] = b"TEXTURE UPSCALING";
    d.labels[1] = b"HUD";
    d.values[0] = Some(b"OFF");
    d.values[1] = Some(b"CENTER");
    let l = layout::Layout::new(&d).unwrap();
    let x = f64::from(l.columns.left) / 2.;
    assert_eq!(l.direction(&d, 0, x), -1);
    assert_eq!(l.direction(&d, 0, x + 12.), 1);
    d.values[0] = Some(b"4X SHARPENED");
    let next = layout::Layout::new(&d).unwrap();
    assert_eq!(l.columns.left, next.columns.left);
    assert_eq!(l.columns.right, next.columns.right);
    let mut cursor = begin(&d, 0);
    cursor.press(&d, x, l.row_y as f64);
    assert_eq!(cursor.release(&d, x + 14., l.row_y as f64), Action::Stay);
    cursor.press(&d, x, l.row_y as f64);
    let exit = cursor.release(&d, x, l.row_y as f64);
    assert_eq!(exit.exit(), Some(panel::REVERSE));
    assert!(exit.audible(&d));
    assert!(!Action::Leave(panel::REVERSE + 2).audible(&d));
}

#[test]
fn remapping_uses_an_action_and_an_optional_unmap_button() {
    let mut d = Dialog {
        page: Page::Control(Controls {
            page: Control::Remap,
            ..Controls::default()
        }),
        rows: 21,
        ..Dialog::default()
    };
    for row in 0..10 {
        let mut c = begin(&d, row);
        for (k, expected) in [
            (Scan::RIGHT, row + UNMAP),
            (Scan::DOWN, if row == 9 { 10 } else { row + UNMAP + 1 }),
            (Scan::LEFT, row + 1),
            (Scan::UP, row),
        ] {
            assert_eq!(c.key(&d, k, Modifiers(0), false), Action::Stay);
            assert_eq!(c.focus, expected);
        }
        assert_eq!(
            c.key(&d, Scan::DELETE, Modifiers(0), false),
            Action::Leave(row + UNMAP)
        );
        d.inactive = 1 << (row + UNMAP);
        c.key(&d, Scan::RIGHT, Modifiers(0), false);
        assert_eq!(c.focus, row);
        d.inactive = 0;
    }
    let mut c = begin(&d, 2 + UNMAP);
    d.inactive = 1 << (3 + UNMAP);
    assert_eq!(c.key(&d, Scan::DOWN, Modifiers(0), false), Action::Stay);
    assert_eq!(c.focus, 3);
}

#[test]
fn a_cancelled_drag_never_commits_a_new_level() {
    let d = Dialog {
        page: Page::Audio([11, 20, 10]),
        rows: 5,
        ..Dialog::default()
    };
    let mut c = begin(&d, 0);
    c.press(&d, 192., 101.);
    c.motion(&d, 457., 101.);
    assert_eq!(c.changes.level, 20);
    assert_eq!(c.release(&d, 295., 159.), Action::Stay);
    assert_eq!(c.changes.dragging, -1);
    c.press(&d, 199., 101.);
    c.blur(&d);
    assert_eq!(c.release(&d, 200., 101.), Action::Stay);
    c.press(&d, 206., 101.);
    assert_eq!(c.release(&d, 303., 101.), Action::Leave(0));
    assert_eq!(c.changes.level, 9);
}

#[test]
fn draft_preserves_whitespace_skips_unrepresentable_bytes_and_holds_focus() {
    let mut draft = note::Draft::new(7);
    let mut focus = 0;
    draft.insert(&mut focus, b"  ");
    assert_eq!(focus, 1);
    draft.insert(&mut focus, b"xy");
    assert_eq!(focus, 0);
    focus = 1;
    draft.key(&mut focus, Scan::HOME);
    draft.insert(&mut focus, b"#");
    assert_eq!(focus, 1);
    draft.visit(|d| {
        assert_eq!(
            d.replay().unwrap().warning.unwrap(),
            b"UNSUPPORTED CHARACTER SKIPPED."
        )
    });
    draft.insert(&mut focus, b"abc");
    assert_eq!(draft.text(), b"AB  XY");
    draft.key(&mut focus, Scan::BACKSPACE);
    draft.key(&mut focus, Scan::DELETE);
    assert_eq!(draft.text(), b"A XY");
    for width in 1..=64 {
        let mut text = [b'X'; crate::replay::NOTE];
        for byte in text.iter_mut().step_by(width) {
            *byte = b' '
        }
        let (lines, count) = note::wrap(&text);
        assert_eq!(lines[..count].concat(), text);
        assert!(lines[..count].iter().all(|l| l.len() <= note::CELLS));
    }
}

extern "C" fn time_at(pos: u32) -> u64 {
    u64::from(pos) * 300
}
#[test]
fn preview_moves_by_one_or_fifty_then_cancels_without_escaping_review() {
    let menu = panel::Panel::new(c"REVIEW", c"", &[c"RESUME"; 9]);
    let mut track = panel::Track::new(time_at);
    let values = panel::Values::replay(panel::Replay::Review {
        note: None,
        warning: None,
        clock: c"03:20",
        progress: 940,
        marks: &[],
        track: &mut track,
    });
    let mut d = Dialog::from_panel(&menu);
    let changes = d.with_values(&values);
    let mut c = Cursor::begin(&d, menu.focus, changes).unwrap();
    assert_eq!(c.key(&d, Scan::RIGHT, Modifiers(0), false), Action::Stay);
    assert_eq!(c.changes.preview, 990);
    c.key(&d, Scan::RIGHT, Modifiers(1), false);
    assert_eq!(c.changes.preview, 991);
    assert_eq!(c.key(&d, Scan::ESCAPE, Modifiers(0), false), Action::Stay);
    assert_eq!(c.changes.preview, -1);
    c.press(&d, 330., 127.);
    assert_eq!(c.right_click(&d), Action::Stay);
    assert_eq!(c.release(&d, 340., 127.), Action::Stay);
    c.press(&d, 330., 127.);
    assert_eq!(c.release(&d, 340., 127.), Action::Leave(SEEK));
    assert_eq!(c.changes.preview, 540);
    c.wheel(&d, -1, true);
    assert_eq!(c.focus, 8);
}

#[test]
fn comfort_survives_presets_and_classic_is_preview_only() {
    let original = Picture {
        look: picture::COMFORT & 0x240000,
        ..Picture::default()
    };
    let mut c = Comparison::new(original, false);
    assert!(c.original && c.preview_only && c.disabled(Command::Flash));
    assert_eq!(c.picture(), original);
    assert_eq!(c.hd.preset(), picture::ENHANCED);
    c.change(Command::Settings, false, 0);
    assert_eq!(c.current(), Some(Command::Size));
    assert_eq!(c.key(Scan::RETURN, Modifiers(0)), None);
    assert_eq!(c.picker, 1);
    c.wheel(-1, false);
    let key = Scan::RETURN;
    let cmd = c.key(key, Modifiers(0)).unwrap();
    c.change(cmd, false, 0);
    assert_eq!(c.hd.height, 3);
    c.change(Command::Undo, false, 0);
    assert_eq!(c.hd.height, 2);
    assert_eq!(c.hd.look & picture::COMFORT, original.look);
    let mut pic = c.hd;
    pic.adjust(Edit::Preset, false, 0);
    assert_eq!(
        pic,
        Picture {
            height: 2,
            aspect: 1,
            ..original
        }
    );
    for level in -4..=4 {
        pic.set_brightness(level);
        assert_eq!(crate::render::classic::brightness(pic.look), level);
        assert_eq!(
            pic.look & crate::profile::settings::FLASH,
            original.look & crate::profile::settings::FLASH
        );
    }
}

#[test]
fn hover_cannot_execute_an_action_or_change_a_disabled_setting() {
    let output = Pixels { w: 1280, h: 960 };
    let mut c = Comparison::new(
        Picture {
            height: 2,
            ..Picture::default()
        },
        true,
    );
    for row in 0..c.count() {
        let b = c.rect(row);
        let hit = c.hit(
            output,
            output,
            (b.x * 2 + b.w) as f32,
            (b.y * 2 + b.h) as f32,
        );
        assert_eq!(hit, row);
        assert_eq!(c.mouse(None, hit), None);
        assert_eq!(c.focus, row)
    }
    c.change(Command::Settings, false, 0);
    assert_eq!(c.mouse(Some(1), 3), None);
    assert_eq!(c.focus, 0);
    assert_eq!(c.key(Scan(11), Modifiers(0)), None);
    assert_eq!(c.mouse(Some(3), -1), Some(Command::Back));
}

#[derive(Default)]
struct Counter {
    pixels: i64,
    glyphs: usize,
}
impl Canvas for Counter {
    fn fill(&mut self, b: Rect, _: u32) {
        self.pixels += i64::from(b.w) * i64::from(b.h)
    }
    fn letters(&mut self, _: (i32, i32), bytes: &[u8], _: i32, _: i32, _: u32) {
        self.glyphs += bytes.iter().filter(|&&b| font::glyph(b).is_some()).count()
    }
    fn border(&mut self, design: paint::Border) {
        Paint(self).decorate(design)
    }
}

#[test]
fn all_guide_pages_fit_the_font_and_remain_visible_on_back() {
    let d = guide::dialog();
    assert_eq!(font::GLYPHS.len(), font::ALPHABET.len());
    fn caption(text: &[u8], limit: usize) {
        assert!(!text.is_empty() && text.len() <= limit);
        assert!(text.iter().all(|&b| font::glyph(b).is_some()));
    }
    assert_eq!(d.rows as usize, guide::TOPICS.len() + 1);
    let initial = begin(&d, 0);
    assert_eq!((initial.focus, initial.topic), (0, 0));
    caption(d.title, 22);
    caption(d.body, 56);
    let mut bottom = 73;
    for row in 0..d.rows {
        let b = d.rect(row);
        assert!(b.x > 30 && b.x + b.w < 215 && b.y > bottom && b.y + b.h < 429);
        bottom = b.y + b.h;
        caption(d.label(row), ((b.w * 2 - 36) / 18) as usize);
    }
    for (i, t) in guide::TOPICS.iter().enumerate() {
        assert_eq!(t.name, d.label(i as i32));
        for section in &t.notes {
            caption(section.title, 37);
            assert!((1..=4).contains(&section.lines.len()));
            for line in section.lines {
                caption(line, 48);
            }
        }
        let mut c = begin(&d, i as i32);
        c.topic = c.focus;
        c.focus = d.rows - 1;
        let mut counter = Counter::default();
        Paint(&mut counter).draw(&Frame {
            dialog: &d,
            cursor: &c,
            connected: false,
            build: b"OpenFCEngine",
        });
        assert!(counter.pixels > 900_000 && counter.glyphs > 200)
    }
}

#[test]
fn both_comparison_drawers_have_a_complete_edit_route() {
    let mut c = Comparison::new(
        Picture {
            height: 2,
            aspect: 1,
            ..Picture::default()
        },
        false,
    );
    let mut counter = Counter::default();
    for cmd in [Command::Hd, Command::Settings, Command::Effects] {
        c.change(cmd, false, 0);
        let image = paint::Image {
            picture: c.hd,
            size: Pixels { w: 1920, h: 1080 },
            unavailable: 0,
            coverage: 0,
        };
        Paint(&mut counter).comparison(&c, image, false);
        for i in 0..c.count() {
            let b = c.rect(i);
            assert!(b.x >= 0 && b.y >= 0 && b.x + b.w <= 640 && b.y + b.h <= 480);
            assert!(c.items()[i as usize].1.len() < 24)
        }
    }
    assert!(counter.pixels > 0 && counter.glyphs > 80)
}
#[test]
fn native_replay_rows_are_bounded_and_each_detail_selects_the_right_page() {
    let items = [panel::Caption {
        description: c"VENICE",
        date: c"TODAY",
        tag: c"TEST",
        saved: true,
        unavailable: false,
    }; 10];
    let detail = |kind| panel::Replay::Info {
        kind,
        name: c"ONE",
        description: c"VENICE",
        file: c"one.fcr",
        folder: c"HERE",
    };
    for (view, expected) in [
        (panel::Replay::Library(&items), Screen::Library),
        (panel::Replay::Empty, Screen::Empty),
        (detail(panel::Detail::Recording), Screen::Recording),
        (detail(panel::Detail::Damaged), Screen::Damaged),
        (detail(panel::Detail::Delete), Screen::Delete),
        (
            panel::Replay::Bookmarks {
                items: &items,
                previous: true,
            },
            Screen::Bookmarks,
        ),
        (
            panel::Replay::Bookmark {
                note: c"TEST",
                warning: None,
            },
            Screen::Bookmark,
        ),
    ] {
        let values = panel::Values::replay(view);
        let mut d = Dialog::default();
        d.with_values(&values);
        let v = d.replay().unwrap();
        assert_eq!(v.screen, expected);
        if matches!(expected, Screen::Library | Screen::Bookmarks) {
            assert_eq!(v.count, 6);
            assert!(v.cards.iter().all(|c| c.saved && c.tag == b"TEST"));
        }
    }
    let picker = panel::Values::picker(3);
    let mut d = Dialog::default();
    d.with_values(&picker);
    assert!(matches!(d.page, Page::Picker(3)))
}

#[test]
fn disabled_hd_options_have_no_pointer_or_keyboard_target() {
    let mut d = Dialog {
        page: Page::Display(Display {
            first_hd: 5,
            ..Display::default()
        }),
        rows: 13,
        inactive: 0x7e0,
        ..Dialog::default()
    };
    let mut c = begin(&d, 2);
    c.key(&d, Scan::RIGHT, Modifiers(0), false);
    assert_eq!(c.focus, 2);
    for row in 5..=10 {
        let b = d.rect(row);
        assert_eq!(c.layout.hit(&d, (b.x + 10) as f64, (b.y + 10) as f64), -1)
    }
    d.page = Page::Camera(1);
    d.inactive = 0;
    c.key(&d, Scan::RIGHT, Modifiers(0), false);
    assert_eq!(c.focus, 6);
    d.page = Page::Home(b"");
    c.focus = 11;
    c.key(&d, Scan::RIGHT, Modifiers(0), false);
    assert_eq!(c.focus, 12);
    assert!(!Action::Stop.audible(&d))
}

#[test]
fn network_entry_and_address_use_the_visible_button_bounds() {
    for (page, centers) in [
        (Page::Network, [162., 239., 381.]),
        (Page::Join(b"192.168.10.44"), [251., 301., 351.]),
    ] {
        let d = Dialog {
            page,
            rows: 3,
            ..Dialog::default()
        };
        let mut cursor = begin(&d, 0);
        for (row, y) in centers.into_iter().enumerate() {
            cursor.press(&d, 320., y);
            assert_eq!(cursor.release(&d, 320., y), Action::Leave(row as i32));
        }
        cursor.press(&d, 320., centers[0]);
        assert_eq!(cursor.release(&d, 320., centers[1]), Action::Stay);
    }
}

#[test]
fn lan_result_buttons_fit_below_the_scoreboard() {
    let d = Dialog {
        page: Page::Results,
        rows: 3,
        ..Default::default()
    };
    let mut cursor = begin(&d, 0);
    for row in 0..3 {
        let b = d.rect(row);
        assert!(b.y >= 414 && b.y + b.h < 455 && b.x + b.w < 640);
        assert_eq!(cursor.focus, row);
        assert_eq!(cursor.layout.hit(&d, (b.x + 10) as f64, 430.), row);
        assert_eq!(
            cursor.key(&d, Scan::RIGHT, Modifiers(0), false),
            Action::Stay
        );
    }
    assert_eq!(cursor.focus, 0);
}

#[test]
fn address_pad_uses_a_four_column_grid_in_both_input_modes() {
    let d = Dialog {
        page: Page::Keypad(b"10.0.0.1"),
        rows: 16,
        ..Default::default()
    };
    let mut cursor = begin(&d, 0);
    for (key, row) in [
        (Scan::UP, 12),
        (Scan::RIGHT, 13),
        (Scan::DOWN, 1),
        (Scan::LEFT, 0),
    ] {
        assert_eq!(cursor.key(&d, key, Modifiers(0), false), Action::Stay);
        assert_eq!(cursor.focus, row);
    }
    for row in 0..16 {
        let b = d.rect(row);
        assert!(b.y >= 206 && b.y + b.h < 418);
        assert_eq!(
            cursor.layout.hit(&d, (b.x + 10) as f64, (b.y + 10) as f64),
            row
        );
    }
}

#[test]
fn lobby_controls_follow_the_pilot_across_a_team_swap() {
    for (host, multiple_ips) in [(true, false), (true, true), (false, false)] {
        for pilot in [0, 1] {
            let room = Lobby {
                pilot,
                host,
                multiple_ips,
                joined: true,
                compatible: true,
                ..Lobby::default()
            };
            let d = room.dialog();
            let mut cursor = begin(&d, 0);
            assert_eq!(cursor.focus, if host { 0 } else { 2 });
            let ready = d.rows - 2;
            assert_eq!(ready, if multiple_ips { 6 } else { 5 });
            assert_eq!(cursor.layout.hit(&d, 320., 395.), ready);
            for row in 0..d.rows {
                let b = d.rect(row);
                assert!(b.x >= 0 && b.y >= 0 && b.x + b.w <= 640 && b.y + b.h <= 480);
                let x = f64::from(b.x + b.w / 2);
                let y = f64::from(b.y + b.h / 2);
                cursor.press(&d, x, y);
                let action = cursor.release(&d, x, y);
                if row < 2 && !host {
                    assert_eq!(action, Action::Stay);
                } else {
                    assert_eq!(action, Action::Leave(row));
                }
                if (2..=4).contains(&row) {
                    assert_eq!(cursor.layout.hit(&d, 640. - x, y), -1);
                    let cycle = cursor.key(&d, Scan::RIGHT, Modifiers(0), false);
                    assert_eq!(cycle, Action::Leave(2 * panel::REVERSE + row));
                }
            }
            cursor.key(&d, Scan::LEFT, Modifiers(0), false);
            assert_eq!(cursor.focus, ready);
            cursor.key(&d, Scan::RIGHT, Modifiers(0), false);
            assert_eq!(cursor.focus, ready + 1);
        }
    }
}

#[test]
fn reviewing_a_different_lan_build_requires_an_explicit_choice() {
    let d = Lobby::build_review();
    let mut cursor = begin(&d, 1);
    assert_eq!(d.label(cursor.focus), b"BACK");
    assert_eq!(
        cursor.key(&d, Scan::RETURN, Modifiers(0), false),
        Action::Leave(1)
    );
    assert_eq!(
        cursor.key(&d, Scan::ESCAPE, Modifiers(0), false),
        Action::Back
    );
    cursor.key(&d, Scan::UP, Modifiers(0), false);
    assert_eq!(d.label(cursor.focus), b"PLAY ANYWAY");
    assert_eq!(
        cursor.key(&d, Scan::RETURN, Modifiers(0), false),
        Action::Leave(0)
    );
    // The standard dialog has fixed character budgets even on a large display.
    assert!(d.title.len() <= 21);
    assert!(d.body.split(|&b| b == b'\n').all(|line| line.len() <= 55));
    for row in 0..d.rows {
        let y = f64::from(cursor.layout.row_y + row * cursor.layout.step);
        assert!((0.0..480.0).contains(&y));
        cursor.press(&d, 320.0, y);
        assert_eq!(cursor.release(&d, 320.0, y), Action::Leave(row));
    }
}

#[test]
fn a_ping_update_does_not_move_or_cancel_a_ready_click() {
    let room = Lobby {
        joined: true,
        compatible: true,
        multiple_ips: true,
        ..Lobby::default()
    };
    let before = room.dialog();
    let ready = before.rows - 2;
    for grade in [b"UNSTABLE".as_slice(), b"HIGH LATENCY"] {
        let mut c = begin(&before, ready);
        c.press(&before, 320., 395.);
        let mut updated = room;
        updated.ping = Some(LobbyPing {
            time: b"PING  128 MS",
            grade,
            warning: true,
        });
        let after = updated.dialog();
        assert_eq!(after.body, b"PING  128 MS");
        assert_eq!(c.release(&after, 320., 395.), Action::Leave(ready));
    }
}

#[test]
fn ready_requires_two_matching_maps_and_repeat_cannot_leave() {
    let mut room = Lobby::default();
    assert!(!room.dialog().enabled(5));
    room.joined = true;
    assert!(!room.dialog().enabled(5));
    room.compatible = true;
    assert!(room.dialog().enabled(5));
    room.ready[0] = true;
    let d = room.dialog();
    assert_eq!(d.label(5), b"UNREADY");
    let mut cursor = begin(&d, 0);
    assert_eq!(cursor.focus, 5);
    assert_eq!(
        cursor.key(&d, Scan::RETURN, Modifiers(0), false),
        Action::Leave(5)
    );
    assert_eq!(cursor.layout.hit(&d, 162., 212.), -1);
}

#[test]
fn control_pages_follow_their_own_direction_rules() {
    let mut v = Controls {
        page: Control::Home,
        ..Controls::default()
    };
    v.info.instance = 9;
    let mut d = Dialog {
        page: Page::Control(v),
        rows: 8,
        ..Dialog::default()
    };
    for (key, order) in [
        (Scan::UP, [7, 6, 0, 1, 2, 3, 4, 5]),
        (Scan::DOWN, [2, 3, 4, 5, 6, 7, 1, 0]),
        (Scan::LEFT, [0, 0, 2, 2, 4, 4, 6, 6]),
        (Scan::RIGHT, [1, 1, 3, 3, 5, 5, 7, 7]),
    ] {
        for (i, dest) in order.iter().enumerate() {
            let mut c = begin(&d, i as i32);
            assert_eq!(c.key(&d, key, Modifiers(0), false), Action::Stay);
            assert_eq!(c.focus, *dest)
        }
    }
    v.page = Control::Preset;
    d.page = Page::Control(v);
    d.rows = 3;
    let mut c = begin(&d, 0);
    c.key(&d, Scan::LEFT, Modifiers(0), false);
    assert_eq!(c.focus, 2);
    c.key(&d, Scan::RIGHT, Modifiers(0), false);
    assert_eq!(c.focus, 0);
    v.page = Control::Sticks;
    d.page = Page::Control(v);
    for i in 0..3 {
        for key in [Scan::LEFT, Scan::RIGHT] {
            let mut cursor = begin(&d, i);
            let result = cursor.key(&d, key, Modifiers(0), false);
            assert_eq!(result == Action::Stay, i == 2);
            assert_eq!(cursor.focus, i);
        }
    }
    v.page = Control::Pause;
    d.page = Page::Control(v);
    assert_eq!(d.controls().unwrap().info.instance, 9);
    for role in 0..5 {
        v.left = role;
        v.right = role;
        v.bindings[9] = 255;
        assert_eq!(controls::in_use(role, 2), role < 2);
        assert_eq!(controls::in_use(role, 1), role != 4);
        assert!(!controls::in_use(role, 0));
        for focus in 0..=1 {
            let s = controls::stick_help(&v, focus);
            assert!(!s.is_empty() && s.len() <= 60 && s.iter().all(|&b| font::glyph(b).is_some()))
        }
    }
}

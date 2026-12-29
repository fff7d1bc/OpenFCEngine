use super::{district::Hit, layout::*, motion::Display, navigation::*, *};
use crate::{
    input::scan::Modifiers, observation::start::PROGRESS, profile::progress, records::fixture,
};

const SOLO: u32 = 0x4888f8;
const STORY: u32 = 0x4888c8;
const CURRENT: u32 = PROGRESS + progress::BYTES as u32;

fn setup(page: u32, visit: impl FnOnce(Records<'_>, &mut Menu)) {
    fixture(0x480000, 0xa0000, |r| {
        r.set_u8(MENU_ACTIVE, 1);
        r.set_u32(CURRENT, page);
        visit(r, &mut Menu::new())
    })
}

#[test]
fn abandoning_a_launch_detaches_any_loading_picture_once_and_restores_input() {
    setup(STORY, |r, menu| {
        let scene = Scene::default();
        for picture in [None, Some(0x500000)] {
            r.set_u32(CARD, picture.unwrap_or(0));
            assert_eq!(active(r), picture.is_none());
            assert_eq!(crate::menu::take_loading_card(r), picture);
            assert_eq!(crate::menu::take_loading_card(r), None);
            assert!(active(r));
            assert!(menu.read(r, scene, layout::Use::Input).is_some());
        }
    });
}

#[test]
fn replay_opens_once_on_release_and_rechecks_the_current_page() {
    setup(SOLO, |r, menu| {
        let scene = Scene::default();
        let press = |m: &mut Menu, down| m.key(r, scene, Scan::RETURN, down, Modifiers(0), false);
        menu.focus = Some(REPLAYS);
        assert!(press(menu, true).handled);
        assert!(!menu.take_replays(r, scene));
        assert_eq!(press(menu, false).sound, Some(Chime::Click));
        assert!(menu.take_replays(r, scene));
        assert!(!menu.take_replays(r, scene));
        press(menu, true);
        press(menu, false);
        r.set_u32(CARD, 1);
        assert!(!menu.take_replays(r, scene));
        assert!(menu.replay_target(r, scene, true, false).is_none());
        assert_eq!(
            menu.replay_target(r, scene, true, true),
            Some(Point { x: 157, y: 304 })
        );
        r.set_u32(CURRENT, STORY);
        assert!(menu.replay_target(r, scene, true, true).is_none());
    });
}

#[test]
fn network_uses_the_pc_button_and_its_release_sound_on_all_four_pages() {
    setup(STORY, |r, menu| {
        let scene = Scene::default();
        let point = Point { x: 157, y: 192 };
        for page in [CW_SOLO, CW_TWO, PA_SOLO, PA_TWO] {
            r.set_u32(CURRENT, page);
            menu.focus = Some(REPLAYS);
            let next = menu.key(r, scene, Scan::DOWN, true, Modifiers(0), false);
            assert_eq!(next.highlight, Some((NETWORK, point)));
            // Pad A sends Return. The PC scan owns the sound, so neither
            // edge can request an additional chime from the overlay.
            let press = menu.key(r, scene, Scan::RETURN, true, Modifiers(0), false);
            assert_eq!(press.pointer, Some(Pointer::Press(point)));
            let release = menu.key(r, scene, Scan::RETURN, false, Modifiers(0), true);
            assert_eq!(release.pointer, Some(Pointer::Release(point)));
            assert_eq!((press.sound, release.sound), (None, None));
            assert!(!menu.take_replays(r, scene));
        }
    });
}

#[test]
fn choosing_a_map_cannot_auto_repeat_into_start() {
    setup(SOLO, |r, menu| {
        let maps = Catalogue {
            active: true,
            count: 9,
            selected: Some(6),
        };
        let scene = Scene { maps, modal: false };
        menu.custom_focus(maps);
        assert_eq!(menu.wheel(r, scene, -1).maps, Some(Maps::Select(7)));
        assert_eq!((menu.first, menu.focus), (7, Some(ROW)));
        let press = |m: &mut Menu, down| m.key(r, scene, Scan::RETURN, down, Modifiers(0), false);
        assert_eq!(press(menu, true).maps, Some(Maps::Select(7)));
        assert_eq!(menu.focus, Some(START));
        assert_eq!(press(menu, true).pointer, None);
        assert_eq!(press(menu, false).pointer, None);
        let point = Point { x: 484, y: 304 };
        assert_eq!(press(menu, true).pointer, Some(Pointer::Press(point)));
        let released = menu.key(r, scene, Scan::RETURN, false, Modifiers(0x100), true);
        assert_eq!(released.pointer, Some(Pointer::Release(point)));
        menu.refreshed(maps);
        assert_eq!((menu.first, menu.focus), (0, Some(REFRESH)));
    })
}

#[test]
fn stationary_pointer_does_not_replace_keyboard_focus() {
    setup(STORY, |r, menu| {
        let scene = Scene::default();
        let at = Point { x: 158, y: 78 };
        let mut mouse = at;
        menu.pointer(r, scene, &mut mouse, 0, false, || 1);
        assert_eq!(menu.focus, Some(LOAD));
        let next = menu.key(r, scene, Scan::UP, true, Modifiers(0), false);
        assert_eq!(next.highlight, Some((NEW, Point { x: 157, y: 47 })));
        mouse = at;
        menu.pointer(r, scene, &mut mouse, 0, false, || 2);
        assert_eq!(menu.focus, Some(NEW));
        assert_eq!(mouse, Point { x: 157, y: 47 });
        menu.blur();
        mouse = at;
        menu.pointer(r, scene, &mut mouse, 0, false, || 3);
        assert_eq!(menu.focus, Some(LOAD));
    });
}

struct Window(u64, f32, bool);
impl Display for Window {
    fn visible(&self) -> bool {
        self.2
    }
    fn now(&self) -> u64 {
        self.0
    }
    fn refresh(&self) -> f32 {
        self.1
    }
}

#[test]
fn presentation_consumes_a_deadline_but_polling_does_not() {
    setup(SOLO, |r, menu| {
        const MS: u64 = 1_000_000;
        menu.motion.moved(MS);
        assert!(!menu.refresh_due(r, false, 1, &Window(MS, 100., true)));
        let now = Window(10 * MS, 100., true);
        assert!(menu.refresh_due(r, false, 10, &now));
        assert!(menu.refresh_due(r, false, 10, &now));
        let mut sample = None;
        for i in 1..=76 {
            let time = i * 10 * MS;
            menu.motion.moved(time);
            sample = menu.motion.started(time, false);
            assert!(!menu.refresh_due(r, false, 0, &Window(time, 100., true)));
        }
        let sample = sample.unwrap();
        assert_eq!(
            (sample.target, sample.rate, sample.longest),
            (100., 100., 10.)
        );
        assert!(!menu.refresh_due(r, false, 0, &Window(770 * MS, 100., false)));
        assert_eq!(menu.motion.until, 0);
        menu.motion.moved(780 * MS);
        assert!(!menu.refresh_due(r, false, 0, &Window(780 * MS, f32::NAN, true)));
        assert_eq!(menu.motion.interval, 1_000_000_000 / 60);
    });
}
#[test]
fn missing_coast_sample_bridges_only_between_coloured_neighbours() {
    setup(STORY, |r, menu| {
        let (panel, atlas, table, faces) = (0x4b0100, 0x4b0200, 0x4b0300, 0x4b0400);
        r.set_u32(STORY + 12, panel);
        r.set_u32(panel + 8, 1);
        r.set_u32(0x499aa4, atlas);
        r.set_u32(atlas, 2);
        r.set_u32(atlas + 4, table);
        r.set_u32(0x4884a0 + 16, faces);
        r.set_u32(faces + 4, 2);
        for (index, image, pixels) in [(0, 0x4b1000, 0x4b2000), (1, 0x4b3000, 0x4b4000)] {
            r.set_u32(table + index * 4, image);
            r.set_u32(image + 12, pixels);
            r.set_u32(image + 24, 3);
            r.set_u32(image + 28, 3);
            r.set_u32(image + 32, 6);
            r.set_u32(image + 36, 16);
        }
        let page = menu.read(r, Scene::default(), Use::Input).unwrap();
        let marker = page.district(r, MAP_FIRST).unwrap();
        let center = Point { x: 1, y: 1 };
        r.set_u16(0x4b4006, 13 << 5);
        assert_eq!(page.district_at(r, center), Hit::Blank);
        r.set_u16(0x4b400a, 12 << 5);
        assert_eq!(page.district_at(r, center), Hit::Marker(MAP_FIRST));
        assert_eq!(marker.ink(r, 1, 1), 13);
        assert_eq!(marker.color(r, 1, 1, true), 0xff00_0000 | GOLD);
        r.set_u16(0x4b200a, 10 << 5);
        assert_eq!(page.district_at(r, center), Hit::Blank);
    });
}

#[test]
fn labels_validate_slot_and_keep_both_ends_of_long_filenames() {
    setup(STORY, |r, _| {
        assert_eq!(caption(r, 0, 0), Some(c"POWERED MINI-GUN"));
        assert_eq!(caption(r, 1, 6), Some(c"HARD"));
        r.set_u16(0x487c48 + 14, 5);
        assert_eq!(caption(r, 0, 0), None);
    });
    assert_eq!(district::label(true, 8), c"CRIME WAR");
    let mut buffer = [0; 28];
    let (a, b) = letters::wrap(b"NORTH HILLS", &mut buffer);
    assert_eq!((a, b), (&b"NORTH"[..], &b"HILLS"[..]));
    let name = b"abcdefghijklmnopqrstuvwxyz0123456789-abcdefghijklmno-version_8.map";
    let (a, b) = letters::wrap(name, &mut buffer);
    assert_eq!(a, &name[..28]);
    assert_eq!(&b[..12], &name[28..40]);
    assert_eq!(&b[12..15], b"...");
    assert_eq!(&b[15..], &name[name.len() - 13..]);
}

#[test]
fn letter_cells_keep_the_unused_tail_clear_and_buttons_have_a_rim() {
    let mut pixels = [0; 110 * 77];
    letters::rasterize(&mut pixels, 110, 11);
    assert_eq!(letters::ALPHABET.len(), 63);
    assert!(pixels[..11 * 110].iter().any(|&p| p >> 24 > 0));
    assert_eq!(pixels[76 * 110 + 33], 0);
    let rim = letters::band(25., 0, true, false);
    assert!(rim.edge > 0);
    assert_eq!(rim.rim, 0xffbe1e);
    assert_eq!(rim.center, None);
    assert!(letters::band(25., 12, true, false).center.is_some());
}
#[test]
fn adjacent_controls_share_a_rounded_boundary() {
    // At 125% zoom, two strips 2 pixels wide cover 5 pixels together.
    assert_eq!(menu_edge(2, 640, 800), 3);
    assert_eq!(menu_edge(4, 640, 800) - menu_edge(2, 640, 800), 2);
    assert_eq!(menu_edge(640, 640, 1919), 1919);
}

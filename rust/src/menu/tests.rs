use super::*;
use crate::{mainmenu::CARD, records::fixture, render::bitmap};
use core::cell::{Cell, RefCell};

const SESSION_ONE: u32 = 0x500000;
const SECOND: u32 = SESSION_ONE + 0x100;
const PAGE: u32 = 0x500200;
const PANEL: u32 = 0x500300;
const TABLE: u32 = 0x500400;
const IMAGE: u32 = 0x500500;
const BUTTON: u32 = 0x500600;
const NAME: u32 = 0x500800;

#[derive(Debug, PartialEq, Eq)]
enum Event {
    Sound(u32),
    Prompt(Request),
    Redraw,
    Blit(u32, [i32; 2]),
    Check(bool),
    Path(u32),
    Setup([u32; 2]),
    Load(u32),
    Show,
    Status,
    Exit,
}

#[derive(Default)]
struct Host {
    events: RefCell<Vec<Event>>,
    lookups: Cell<u32>,
    switch_session: Cell<bool>,
    switch_page: Cell<bool>,
    refuse: Cell<bool>,
    fail: Cell<bool>,
}
impl Host {
    fn note(&self, e: Event) {
        self.events.borrow_mut().push(e);
    }
    fn take(&self) -> Vec<Event> {
        self.events.take()
    }
}
impl Front for Host {
    fn image(&self, r: Records<'_>, index: u32) -> u32 {
        self.lookups.set(self.lookups.get() + 1);
        if self.switch_session.replace(false) {
            r.set_u32(SESSION, SECOND);
        }
        match index {
            0 => 0,
            1 => IMAGE,
            n => n,
        }
    }
    fn draw(&self, r: Records<'_>, image: u32, xy: [i32; 2]) {
        self.note(Event::Blit(image, xy));
        if self.switch_page.replace(false) {
            r.set_u32(layout::PAGE_LAYOUT, PAGE + 32);
        }
    }
    fn return_to_menu(&self) {
        self.note(Event::Redraw);
    }
    fn sound(&self, sample: u32) {
        self.note(Event::Sound(sample));
    }
    fn blocked(&self, _: u32) -> bool {
        false
    }
    fn confirm(&self, _: Records<'_>, _: bool) -> bool {
        true
    }
    fn slots(&self, _: Records<'_>, load: bool) -> bool {
        load
    }
    fn custom_cycle(&self, _: Records<'_>) -> bool {
        false
    }
    fn open(&self, _: Records<'_>, request: Request) {
        self.note(Event::Prompt(request));
    }
}
impl Briefing for Host {
    fn start_ok(&self, _: Records<'_>, continuation: bool) -> bool {
        self.note(Event::Check(continuation));
        !self.refuse.get()
    }
    fn path(&self, _: Records<'_>, name: u32) -> u32 {
        self.note(Event::Path(name));
        NAME
    }
    fn load_card(&self, _: Records<'_>, name: u32) -> u32 {
        self.note(Event::Load(name));
        IMAGE
    }
    fn show_card(&self, r: Records<'_>) {
        assert_eq!(r.u32(CARD), IMAGE);
        self.note(Event::Show);
    }
    fn setup(&self, r: Records<'_>, [w, h]: [u32; 2]) {
        self.note(Event::Setup([w, h]));
        r.set_u32(display::WIDTH, w);
        r.set_u32(display::HEIGHT, h);
    }
    fn status(&self, _: Records<'_>) -> bool {
        self.note(Event::Status);
        self.fail.get()
    }
    fn exit(&self, _: Records<'_>) {
        self.note(Event::Exit);
    }
}

fn visit(check: impl FnOnce(Menu<'_, Host>)) {
    fixture(0x480000, 0xb0000, |r| {
        r.set_u32(SESSION, SESSION_ONE);
        r.set_u32(layout::PAGE_LAYOUT, PAGE);
        r.set_u32(PLAYER_COUNT, 2);
        r.set_u32(ROLE, u32::MAX);
        r.write_bytes(NAME, b"mission.arc\0");
        check(Menu::new(r, &Host::default()));
    });
}

#[test]
fn difficulty_reads_the_live_session_after_each_lookup() {
    visit(|menu| {
        let r = menu.r;
        for player in 0..2 {
            let row = icon(player, 6);
            assert_eq!(row + CHOICE, 0x487cce + 224 * player);
            r.set_u16(row + COUNT, 3);
            r.set_u32(row + 8, TABLE);
        }
        r.set_u32(TABLE + 4, 71);
        r.set_u32(TABLE + 8, 72);
        r.set_u32(SECOND + 8, 0x81);
        r.set_u32(SECOND + 152, 2);
        menu.host.switch_session.set(true);
        menu.defaults();
        assert_eq!(menu.host.lookups.get(), 2);
        assert_eq!([menu.choice(icon(0, 6)), menu.choice(icon(1, 6))], [1, 2]);
        for player in 0..2 {
            let option = VISIT_OPTIONS[player as usize];
            assert_eq!(r.u8(OPTIONS + player), 0x81);
            r.set_u16(icon(player, 6) + CHOICE, 0x1283 + player as u16);
            menu.read_difficulty(player);
            assert_eq!(r.u8(OPTIONS + player), 0x83 + player as u8);
            assert_eq!(r.u32(SECOND + option), 0xffffff83 + player);
            assert_eq!(r.u32(SESSION_ONE + option), 1);
        }
    });
    visit(|menu| {
        let r = menu.r;
        r.set_u8(PLAYERS, 2);
        r.write_bytes(OPTIONS, &[1, 2]);
        r.set_u32(SESSION_ONE + 152, 0x1234);
        menu.restore();
        assert_eq!([menu.choice(icon(0, 6)), menu.choice(icon(1, 6))], [1, 2]);
        assert_eq!(menu.host.take(), [Event::Redraw, Event::Redraw]);
        assert_eq!(
            [r.u32(SESSION_ONE + 8), r.u32(SESSION_ONE + 152)],
            [1, 0x1234]
        );
        r.set_u32(SESSION_ONE + 140, 0xfe);
        menu.restore_progress();
        assert_eq!(r.u8(REWARDS), 0xfe);
        assert_eq!(
            menu.host.take(),
            [Event::Redraw, Event::Redraw, Event::Redraw]
        );
    });
}

#[test]
fn both_difficulty_arrows_retain_hidden_rows() {
    visit(|menu| {
        let r = menu.r;
        for player in 0..2 {
            for start in 0..3 {
                for forward in [false, true] {
                    for hidden in [false, true] {
                        for i in 0..2 {
                            let value = if player == i { start } else { 1 };
                            r.set_u16(icon(i, 6) + COUNT, 3);
                            r.set_u16(icon(i, 6) + CHOICE, value as u16);
                            r.set_u8(OPTIONS + i, value as u8);
                            r.set_u32(SESSION_ONE + VISIT_OPTIONS[i as usize], value);
                        }
                        let row = icon(player, 6);
                        r.set_u32(row + FLAGS, if hidden { HIDDEN } else { 0 });
                        r.set_u32(PAGE + 16, 0);
                        menu.activate(16 + player, 6 + u32::from(forward));
                        for i in 0..2 {
                            let value = if player == i {
                                (start + if forward { 1 } else { 2 }) % 3
                            } else {
                                1
                            };
                            assert_eq!(menu.choice(icon(i, 6)), value as i16);
                            assert_eq!(r.u8(OPTIONS + i), value as u8);
                            assert_eq!(r.u32(SESSION_ONE + VISIT_OPTIONS[i as usize]), value);
                        }
                        assert_eq!(r.u32(row + FLAGS), if hidden { HIDDEN } else { DIRTY });
                        assert_eq!(r.u32(PAGE + 16), u32::from(!hidden));
                        assert_eq!(menu.host.take(), [Event::Sound(156)]);
                    }
                }
            }
        }
    });
}

#[test]
fn all_loadout_masks_and_visible_panels() {
    visit(|menu| {
        let r = menu.r;
        r.set_u8(MENU_ACTIVE, 1);
        for mask in 0..64 {
            for panels in 0..4 {
                for i in 0..6 {
                    r.set_u8(PENDING + i, if mask & (1 << i) != 0 { 0x80 } else { 0 });
                }
                r.set_u8(CHANGED, 73);
                for i in 0..2 {
                    r.set_u32(
                        PAGE + 4 + 4 * i,
                        if panels & (1 << i) != 0 { PANEL } else { 0 },
                    );
                }
                if panels == 0 {
                    menu.tick(0);
                } else {
                    menu.redraw();
                }
                assert_eq!(r.u8(CHANGED), 73);
                for i in 0..6 {
                    let untouched = panels != 0 && panels & (1 << (i / 3)) == 0;
                    assert_eq!(
                        r.u8(PENDING + i),
                        if untouched && mask & (1 << i) != 0 {
                            0x80
                        } else {
                            0
                        }
                    );
                }
            }
        }
    });
}

#[test]
fn reward_and_shelf_gates_for_all_twelve_arrows() {
    let ids = [[0, 2, 1, 3, 5], [16, 18, 19, 20, 21], [32, 34, 33, 35, 36]];
    for player in 0..2 {
        for button in 0..6 {
            for (single, reward) in [(false, true), (false, false), (true, true)] {
                visit(|menu| {
                    let r = menu.r;
                    let group = button % 3;
                    let index = 3 * player + group;
                    let choice = match (single, button < 3, reward) {
                        (true, _, _) => 0,
                        (_, true, _) => 1,
                        (_, _, true) => 4,
                        _ => 3,
                    };
                    for i in 0..6 {
                        let row = icon(i / 3, i % 3);
                        r.set_u16(row + COUNT, 5);
                        r.set_u16(row + 60 + CHOICE, 99);
                        r.set_u8(PROGRESS + 22 + i, 0xfe);
                        r.set_u32(SESSION_ONE + 40 + 4 * i, 0xdead);
                    }
                    r.set_u8(CHANGED, single.into());
                    r.set_u8(REWARDS + group, reward.into());
                    for i in 0..5 {
                        r.set_u8(0x487610 + 5 * group + i, (!single || i == 0).into());
                    }
                    menu.activate(14 + player, button);
                    assert_eq!(menu.choice(icon(player, group)), choice);
                    assert_eq!(menu.choice(icon(player, group) + 60), choice);
                    assert_eq!(r.u8(CHANGED), u8::from(!single));
                    assert_eq!(r.u8(PENDING + index), 1);
                    assert_eq!(
                        menu.host.take(),
                        [Event::Sound(if single { 160 } else { 162 })]
                    );
                    for i in 0..6 {
                        let saved = !single && i / 3 == player;
                        let id =
                            ids[(i % 3) as usize][if i == index { choice as usize } else { 0 }];
                        assert_eq!(
                            r.u8(PROGRESS + 22 + i / 3 + 2 * (i % 3)),
                            if saved { id as u8 } else { 0xfe }
                        );
                        assert_eq!(
                            r.u32(SESSION_ONE + 40 + 4 * i),
                            if saved { id } else { 0xdead }
                        );
                    }
                    menu.tick(0);
                    for i in 0..6 {
                        assert_eq!(r.u8(PENDING + i), u8::from(single && i == index));
                    }
                });
            }
        }
    }
}

#[test]
fn held_click_spans_the_old_panel_then_the_new_page() {
    visit(|menu| {
        let r = menu.r;
        r.set_u32(PAGE, PANEL);
        r.set_u32(PAGE + 32 + 4, PANEL + 64);
        for (panel, button) in [(PANEL, BUTTON), (PANEL + 64, BUTTON + 88)] {
            r.set_u32(panel + 12, button);
            r.set_u32(panel + 16, 1);
            r.set_u32(button + 16, TABLE);
            r.set_u32(button + 4, 1);
        }
        r.set_u32(TABLE, 1);
        r.set_u32(IMAGE + bitmap::WIDTH, 40);
        r.set_u32(IMAGE + bitmap::HEIGHT, 30);
        r.set_u32(BUTTON + COMMAND, 12);
        r.set_u32(BUTTON + 88 + COMMAND, 7);
        menu.host.switch_page.set(true);
        menu.button(1, true);
        assert_eq!(r.u32(ACTION), phase::PLAY);
        assert_eq!(
            menu.host.take(),
            [
                Event::Blit(IMAGE, [0, 0]),
                Event::Sound(154),
                Event::Sound(157),
                Event::Blit(IMAGE, [0, 0]),
                Event::Sound(154),
                Event::Prompt(Request::Help)
            ]
        );
        menu.button(1, true);
        assert!(menu.host.take().is_empty());
        menu.motion(-1, 0);
        assert_eq!(r.u32(BUTTON + STATE), DOWN | HOVER);
        assert_eq!(r.u32(BUTTON + 88 + STATE), 0);
    });
}

#[test]
fn campaign_rejection_also_reaches_the_enclosing_page() {
    visit(|menu| {
        let r = menu.r;
        r.set_u32(PAGE, PANEL);
        r.set_u32(PANEL + 12, BUTTON);
        r.set_u32(PANEL + 16, 1);
        r.set_u32(BUTTON + 16, TABLE);
        r.set_u32(BUTTON, 7);
        r.set_u32(BUTTON + COMMAND, 18);
        r.set_u8(BUTTON + BACKING, 1);
        r.set_u32(TABLE, 1);
        r.set_u32(IMAGE + bitmap::WIDTH, 40);
        r.set_u32(IMAGE + bitmap::HEIGHT, 30);
        r.set_u8(MODE, 1);
        r.set_u32(map_row(true, 1), 7);
        menu.button(1, true);
        assert_eq!(r.u32(BUTTON + STATE), 0);
        assert_eq!(menu.host.take(), [Event::Sound(155), Event::Sound(155)]);
    });
}

#[test]
fn launch_and_lax_load_their_cards_on_opposite_sides_of_resize() {
    use Event::*;
    visit(|menu| {
        let r = menu.r;
        r.set_u8(MENU_ACTIVE, 1);
        r.set_u8(MODE, 1);
        r.set_u8(slot(true), 6);
        r.set_u8(UNLOCKED, 6);
        r.set_u16(icon(0, 6) + CHOICE, 0x1283);
        r.set_u16(icon(1, 6) + CHOICE, 2);
        let row = menu.map(true);
        r.set_u32(row + 4, 0x1234);
        r.set_u32(row + 16, 0x5678);
        r.set_u32(ACTION, phase::PLAY);
        menu.host.refuse.set(true);
        assert_eq!(menu.action(3), 0);
        assert_eq!(r.u32(ACTION), 0);
        assert_eq!(menu.host.take(), [Check(false)]);
        menu.host.refuse.set(false);
        r.set_u32(ACTION, phase::PLAY);
        assert_eq!(menu.action(1), phase::PLAY);
        assert_eq!(
            menu.host.take(),
            [
                Check(false),
                Path(0x1234),
                Setup([640, 480]),
                Load(0x5678),
                Show
            ]
        );
        assert_eq!([r.u8(OPTIONS), r.u8(OPTIONS + 1)], [2; 2]);
        assert_eq!([r.u32(SESSION_ONE + 8), r.u32(SESSION_ONE + 152)], [2; 2]);
        let mut path = [0; 12];
        r.read_bytes(layout::PATH, &mut path);
        assert_eq!(&path, b"mission.arc\0");
        r.set_u32(display::WIDTH, 1280);
        menu.host.fail.set(true);
        assert!(!menu.result());
        assert_eq!(
            menu.host.take(),
            [
                Check(true),
                Path(0x488c5c),
                Load(0x488c50),
                Setup([640, 480]),
                Show,
                Status,
                Exit
            ]
        );
        assert_eq!(r.u8(UNLOCKED), 6);
        assert!(menu.result());
        assert_eq!(menu.host.take(), [Prompt(Request::Outro(row))]);
        assert_eq!([r.u8(slot(true)), r.u8(UNLOCKED)], [7, 7]);
        assert!(menu.result());
        assert_eq!([r.u8(slot(true)), r.u8(UNLOCKED)], [7, 8]);
    });
}

#[test]
fn lax_refusal_clears_the_path_without_loading_or_advancing() {
    visit(|menu| {
        let r = menu.r;
        r.set_u8(MODE, 1);
        r.set_u8(slot(true), 6);
        r.set_u8(layout::PATH, b'x');
        menu.host.refuse.set(true);
        assert!(menu.result());
        assert_eq!(menu.host.take(), [Event::Check(true)]);
        assert_eq!(r.u8(layout::PATH), 0);
        assert_eq!(r.u8(slot(true)), 6);
        r.set_u32(SESSION_ONE + 16, 2);
        assert!(!menu.result());
        assert!(menu.host.take().is_empty());
    });
}

#[test]
fn assault_reload_restores_the_original_display_except_on_the_bonus_map() {
    use Event::*;
    for index in [4, 5] {
        visit(|menu| {
            let r = menu.r;
            r.set_u32(PLAYER_COUNT, 1);
            r.set_u32(PHASE, phase::RELOAD);
            r.set_u8(slot(false), index);
            let row = menu.map(false);
            r.set_u32(row + 16, 0x321);
            r.write_bytes(RANK, &[10, 10, 10, 10, 10, 0]);
            r.set_u8(RANK + u32::from(index), 9);
            r.set_u8(SELECTED + u32::from(index), 9);
            r.set_u32(SESSION_ONE + 76, 10);
            r.set_u32(display::WIDTH, 1280);
            r.set_u32(display::HEIGHT, 720);
            r.set_u32(render::RENDERER, 1);
            assert_eq!(menu.result(), index == 5);
            assert_eq!(r.u8(COMPLETE), 1);
            assert_eq!(r.u8(RANK + u32::from(index)), 10);
            let mut expected = vec![Status, Setup([640, 480]), Prompt(Request::Outro(row))];
            if index == 4 {
                expected.extend([
                    Setup([1280, 720]),
                    Status,
                    Setup([640, 480]),
                    Load(0x321),
                    Show,
                ]);
            } else {
                assert_eq!(r.u32(PHASE), phase::RESULT);
            }
            assert_eq!(menu.host.take(), expected);
        });
    }
}

#[test]
fn signed_map_ordinals_and_all_held_button_masks() {
    visit(|menu| {
        let r = menu.r;
        for ordinal in 0..=u8::MAX {
            let displacement = 24 * i32::from(ordinal as i8);
            for (campaign, base) in [(false, 0x488250), (true, 0x4882e0)] {
                r.set_u8(slot(campaign), ordinal);
                assert_eq!(menu.map(campaign), (base + displacement) as u32);
            }
            for mask in 0..=255 {
                let held = 0x80000000 | u32::from(ordinal);
                r.set_u32(0x499a98, held);
                menu.button(mask, false);
                assert_eq!(r.u32(0x499a98), held - (held & mask));
                menu.button(mask, true);
                assert_eq!(r.u32(0x499a98), held | (mask & !held));
            }
        }
    });
}

#[test]
fn signed_row_wrap_tests_only_the_requested_direction() {
    visit(|menu| {
        let row = icon(0, 0);
        menu.r.set_u32(row + FLAGS, HIDDEN);
        for count in [0, 1, 2, 3, 5, 10, 0x7fff, 0x8000, 0xffff] {
            menu.r.set_u16(row + COUNT, count);
            for v in 0..=u16::MAX {
                let next = v.wrapping_add(1);
                let prev = v.wrapping_sub(1);
                menu.r.set_u16(row + CHOICE, v);
                menu.step(row, true);
                let wrapped = (next ^ 0x8000) >= (count ^ 0x8000);
                assert_eq!(menu.r.u16(row + CHOICE), if wrapped { 0 } else { next });
                menu.r.set_u16(row + CHOICE, v);
                menu.step(row, false);
                assert_eq!(
                    menu.r.u16(row + CHOICE),
                    if prev > 0x7fff {
                        count.wrapping_sub(1)
                    } else {
                        prev
                    }
                );
            }
        }
    });
}

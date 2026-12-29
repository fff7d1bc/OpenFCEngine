//! Prepare both cameras before collecting contacts. A held pair reuses
//! the last draw lists, while UI clocks still advance on each submission.
#![forbid(unsafe_code)]
use super::{
    ACTIONS, FLAGS, LOCAL_ROLE, MAP_CENTER, POSITION, SPEED_X, SPEED_Z, Views, body, pilot,
};
use crate::actors::pilots::{CAMERA_ID, PROXY};
use crate::mission::level::NOTICE;
use crate::{
    actors::{DELTA, pilots::BLINK},
    camera::GUIDE,
    geometry::Basis,
    hud,
    input::Actions,
    records::Records,
};
#[cfg(not(feature = "module-tests"))]
pub mod camera;
const MASK: u32 = 32;

pub trait Scene {
    fn select(&self, r: Records<'_>, camera: u32);
    fn lamp(&self, r: Records<'_>);
    fn prepare(&self, r: Records<'_>, slot: u32, actor: u32) -> Basis;
    fn contacts(&self, r: Records<'_>);
    fn draw(&self, r: Records<'_>, slot: u32, actor: u32, basis: &Basis);
    fn map(&self);
    fn radar(&self, r: Records<'_>, actor: u32, position: u32, direction: u32);
    fn tactical(&self, r: Records<'_>, actor: u32, center: u32);
    fn divider(&self, r: Records<'_>);
    fn hud(&self, r: Records<'_>, actor: u32);
    fn fade(&self, r: Records<'_>, slot: u32, full: bool);
    fn milliseconds(&self) -> u32;
    fn notice(&self, r: Records<'_>, key: u32, x: i32, ink: u16);
    fn radio(&self, r: Records<'_>, slot: u32);
    fn update_radio(&self, r: Records<'_>);
    fn submit(&self, r: Records<'_>, slot: u32);
}

pub fn camera_id(r: Records<'_>, actor: u32) -> u32 {
    r.u8(pilot(r, actor) + CAMERA_ID) as i8 as u32
}
// A reversal discards the old speed. Narrow to a signed halfword
// before applying the one-sided limit, even on an oversized step.
fn speed(old: i16, step: i16, positive: bool, negative: bool) -> i16 {
    if positive {
        old.max(0).wrapping_add(step).min(512)
    } else if negative {
        old.min(0).wrapping_sub(step).max(-512)
    } else {
        0
    }
}

fn pan(r: Records<'_>, screen: &impl Scene, slot: u32) {
    let actor = body(r, slot);
    screen.map();
    let player = pilot(r, actor);
    let center = player + MAP_CENTER;
    if r.u32(player + ACTIONS) & Actions::USE != 0 {
        for offset in [0, 4, 8] {
            r.set_u32(center + offset, r.u32(actor + POSITION + offset));
        }
    }
    let held = hud::actions(r, player, slot);
    for (field, positive, negative) in [
        (SPEED_Z, Actions::TURN_RIGHT, Actions::TURN_LEFT),
        (SPEED_X, Actions::BACKWARD, Actions::FORWARD),
    ] {
        let v = speed(
            r.u16(player + field) as i16,
            r.u16(DELTA) as i16,
            held & positive != 0,
            held & negative != 0,
        );
        r.set_u16(player + field, v as u16);
    }
    let delta = r.u32(DELTA).wrapping_mul(4);
    for (field, at) in [(SPEED_Z, center + 8), (SPEED_X, center)] {
        let amount = (r.u16(player + field) as i16 as u32).wrapping_mul(delta);
        r.set_u32(at, r.u32(at).wrapping_add(amount));
    }
    screen.radar(r, actor, actor + POSITION, actor + 160);
    screen.tactical(r, actor, center);
}

fn mask_peer(r: Records<'_>, slot: u32) -> bool {
    let actor = body(r, slot);
    if actor == 0 || (r.u16(pilot(r, actor) + BLINK) as i16) <= 0 {
        return false;
    }
    let original = r.u32(actor + FLAGS);
    r.set_u32(actor + FLAGS, original | MASK);
    let child = r.u32(actor + PROXY);
    r.set_u32(child + FLAGS, r.u32(child + FLAGS) | MASK);
    // Only the parent's original bit controls restoration of both.
    original & MASK == 0
}
fn restore(r: Records<'_>, slot: u32) {
    let actor = body(r, slot);
    for key in [actor, r.u32(actor + PROXY)] {
        r.set_u32(key + FLAGS, r.u32(key + FLAGS) & !MASK);
    }
}
fn notice(r: Records<'_>, screen: &impl Scene) {
    let before = r.u32(NOTICE) as i32;
    if before <= 0 {
        return;
    }
    let next = before.wrapping_sub(r.u32(DELTA) as i32 / 2);
    r.set_u32(NOTICE, next.max(0) as u32);
    let urgent = r.u8(LOCAL_ROLE) & 64 != 0;
    let ticks = 60u32.wrapping_mul(screen.milliseconds()) / 1000;
    let compact = hud::half_screen(r);
    let (key, x) = if urgent {
        (0x487404, if compact { 12 } else { 114 })
    } else {
        (0x4873f0, if compact { 38 } else { 120 })
    };
    screen.notice(r, key, x, if ticks & 63 < 31 { 1 } else { 12 });
}

fn submit_pair(r: Records<'_>, screen: &impl Scene, slot: u32, map: bool, basis: &Basis) {
    let mut unmask = false;
    if body(r, slot) != 0 {
        unmask = mask_peer(r, 1 - slot);
        screen.select(r, camera_id(r, body(r, slot)));
        screen.lamp(r);
        if map {
            pan(r, screen, slot);
            if slot == 0 && hud::half_screen(r) {
                screen.divider(r);
            }
        } else {
            screen.draw(r, slot, body(r, slot), basis);
            screen.hud(r, body(r, slot));
        }
    }
    screen.fade(r, slot, !hud::half_screen(r));
    notice(r, screen);
    if slot == 0 && unmask {
        restore(r, 1);
    }
    screen.radio(r, slot);
    if slot != 0 {
        screen.update_radio(r);
        if unmask {
            restore(r, 0);
        }
    }
    screen.submit(r, slot);
}

pub fn present(r: Records<'_>, screen: &impl Scene, views: Views) {
    if !views.split {
        if views.maps != 0 {
            pan(r, screen, 0);
        } else {
            screen.lamp(r);
            let scaled = screen.prepare(r, 0, body(r, 0));
            screen.contacts(r);
            screen.draw(r, 0, body(r, 0), &scaled);
            screen.fade(r, 0, true);
            let guide = r.u32(GUIDE);
            if guide == 0 || r.u8(guide + 287) == 0 {
                screen.hud(r, body(r, 0));
            }
        }
        screen.submit(r, 0);
        return;
    }
    let prepared = [0, 1].map(|slot| {
        let actor = body(r, slot);
        if actor != 0 && views.maps & (1 << slot) == 0 {
            screen.prepare(r, slot, actor)
        } else {
            [[0; 3]; 3]
        }
    });
    if !views.hold {
        screen.contacts(r);
    }
    if body(r, 0) != 0 {
        for (slot, scaled) in prepared.iter().enumerate() {
            submit_pair(
                r,
                screen,
                slot as u32,
                views.maps & (1 << slot) != 0,
                scaled,
            );
        }
    }
    screen.select(r, camera_id(r, body(r, 0)));
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::render::projection::SPLIT;
    use crate::{actors::pilots::BLOCK, records::fixture};
    use core::cell::RefCell;

    struct Trace(RefCell<Vec<&'static str>>);
    impl Trace {
        fn note(&self, name: &'static str) {
            self.0.borrow_mut().push(name);
        }
    }
    impl Scene for Trace {
        fn select(&self, _: Records<'_>, camera: u32) {
            self.note(if camera == 0 { "left" } else { "right" });
        }
        fn lamp(&self, _: Records<'_>) {
            self.note("lamp");
        }
        fn prepare(&self, _: Records<'_>, slot: u32, _: u32) -> Basis {
            self.note("prepare");
            [[slot as i32 + 1; 3]; 3]
        }
        fn contacts(&self, _: Records<'_>) {
            self.note("contacts");
        }
        fn draw(&self, r: Records<'_>, slot: u32, _: u32, basis: &Basis) {
            assert_eq!(basis[0][0], slot as i32 + 1);
            let peer = body(r, 1 - slot);
            assert_ne!(r.u32(peer + FLAGS) & MASK, 0);
            assert_ne!(r.u32(r.u32(peer + PROXY) + FLAGS) & MASK, 0);
            self.note("view");
        }
        fn map(&self) {
            self.note("map");
        }
        fn radar(&self, _: Records<'_>, actor: u32, at: u32, direction: u32) {
            assert_eq!((at, direction), (actor + 80, actor + 160));
            self.note("radar");
        }
        fn tactical(&self, r: Records<'_>, actor: u32, center: u32) {
            assert_eq!(r.u32(center), r.u32(actor + POSITION));
            self.note("grid");
        }
        fn divider(&self, _: Records<'_>) {
            self.note("divider");
        }
        fn hud(&self, _: Records<'_>, _: u32) {
            self.note("hud");
        }
        fn fade(&self, _: Records<'_>, _: u32, full: bool) {
            assert!(!full);
            self.note("fade");
        }
        fn milliseconds(&self) -> u32 {
            517
        }
        fn notice(&self, r: Records<'_>, key: u32, x: i32, ink: u16) {
            assert_eq!((key, x, ink), (0x487404, 12, 12));
            assert_eq!(r.u32(NOTICE), 0);
            self.note("notice");
        }
        fn radio(&self, r: Records<'_>, slot: u32) {
            let peer = body(r, 1 - slot);
            assert_eq!(r.u32(peer + FLAGS) & MASK != 0, slot == 1);
            self.note("radio");
        }
        fn update_radio(&self, _: Records<'_>) {
            self.note("update");
        }
        fn submit(&self, _: Records<'_>, _: u32) {
            self.note("submit");
        }
    }
    #[test]
    fn held_map_reuses_contacts_and_only_the_left_camera_draws_the_expiring_notice() {
        fixture(0x480000, 0xa0000, |r| {
            for slot in [0, 1] {
                let actor = 0x500000 + slot * 0x1000;
                let pilot = actor + 0x200;
                r.set_player(slot, actor);
                r.set_u32(actor + BLOCK, pilot);
                r.set_u32(actor + PROXY, actor + 0x800);
                r.set_u32(actor + POSITION, 132);
                r.set_u16(pilot + BLINK, 1);
                r.set_u8(pilot + CAMERA_ID, slot as u8);
                r.set_u32(pilot + ACTIONS, Actions::USE);
            }
            r.set_u32(NOTICE, 3);
            r.set_u32(DELTA, 7);
            r.set_u8(LOCAL_ROLE, 64);
            r.set_u8(SPLIT, 1);
            let screen = Trace(RefCell::default());
            present(
                r,
                &screen,
                Views {
                    split: true,
                    maps: 1,
                    hold: true,
                },
            );
            assert_eq!(
                screen.0.take(),
                [
                    "prepare", "left", "lamp", "map", "radar", "grid", "divider", "fade", "notice",
                    "radio", "submit", "right", "lamp", "view", "hud", "fade", "radio", "update",
                    "submit", "left"
                ]
            );
            assert_eq!(r.u32(body(r, 0) + FLAGS), 0);
            present(
                r,
                &screen,
                Views {
                    split: true,
                    maps: 0,
                    hold: false,
                },
            );
            let events = screen.0.take();
            assert_eq!(events[..3], ["prepare", "prepare", "contacts"]);
            assert!(!events.contains(&"notice"));
            let actor = body(r, 1);
            r.set_u32(actor + FLAGS, MASK);
            assert!(!mask_peer(r, 1));
            assert_eq!(r.u32(r.u32(actor + PROXY) + FLAGS), MASK);
        });
    }
    #[test]
    fn reversal_zeroes_speed_before_the_signed_halfword_wrap() {
        assert_eq!(speed(-200, 21, true, true), 21);
        assert_eq!(speed(300, 22, false, true), -22);
        assert_eq!(speed(511, 3, true, false), 512);
        assert_eq!(speed(-511, 3, false, true), -512);
        assert_eq!(speed(1, 32767, true, false), -32768);
        assert_eq!(speed(-2, 32767, false, true), 32767);
        assert_eq!(speed(512, 1, false, false), 0);
    }
}

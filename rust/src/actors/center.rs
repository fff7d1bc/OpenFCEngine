//! A moving mission guide can replace the active camera center. Losing
//! ownership leaves another guide's publication intact.
use super::{Actor, Records, messages};

pub(crate) use crate::camera::GUIDE as CURRENT;
const ROUTE: u32 = 160;
const SETTINGS: u32 = 284;
const PRESET: u32 = SETTINGS + 2;
const DORMANT: u8 = 64;

pub fn release(r: Records<'_>, actor: Actor) {
    if r.u32(CURRENT) == actor.key() {
        r.set_u32(CURRENT, 0);
    }
}

fn dormant(r: Records<'_>, actor: Actor) -> bool {
    r.u8(actor.key() + ROUTE + 60) & DORMANT != 0
}

pub fn initialize(
    r: Records<'_>,
    actor: Actor,
    definition: u32,
    start_route: impl FnOnce(u32, u32),
) {
    for i in 0..4 {
        r.set_u8(actor.key() + SETTINGS + i, r.u8(definition + 56 + i));
    }
    start_route(definition + 36, actor.key() + ROUTE);
    actor.set_flags(r, actor.flags(r) & 0x7fff_ffff);
    actor.refresh_center(r);
    if !dormant(r, actor) {
        r.set_u32(CURRENT, actor.key());
    }
}

pub fn tick(r: Records<'_>, actor: Actor, advance: impl FnOnce(u32) -> bool) {
    messages::consume(r, actor, |message| {
        if message.command != 115 {
            return false;
        }
        r.set_u8(actor.key() + PRESET, message.value(r));
        true
    });
    if advance(actor.key() + ROUTE) {
        actor.refresh_center(r);
    }
    if dormant(r, actor) {
        release(r, actor);
    } else if r.u32(CURRENT) != actor.key() {
        r.set_u32(CURRENT, actor.key());
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn only_a_current_guide_can_clear_the_camera() {
        fixture(0x510000, 8192, |r| {
            let a = Actor::at(0x510000).unwrap();
            let b = Actor::at(0x510200).unwrap();
            let def = 0x510400;
            r.set_u32(def + 56, 0x1234_5678);
            initialize(r, a, def, |_, _| {});
            assert_eq!(r.u32(CURRENT), a.key());
            release(r, b);
            assert_eq!(r.u32(CURRENT), a.key());
            tick(r, b, |_| false);
            assert_eq!(r.u32(CURRENT), b.key());
            r.set_u16(messages::slot(a, 0), 0xab73);
            tick(r, a, |route| {
                assert_eq!(r.u32(a.key() + SETTINGS), 0x12ab_5678);
                r.set_u8(route + 60, DORMANT);
                true
            });
            assert_eq!(r.u32(CURRENT), b.key());
            release(r, b);
            assert_eq!(r.u32(CURRENT), 0);
        });
    }
}

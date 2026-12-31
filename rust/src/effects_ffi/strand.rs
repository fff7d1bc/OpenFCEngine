//! A beam can deliver a hit and query terrain during construction.
use super::Host;
#[cfg(feature = "module-tests")]
use super::{enter, world};
#[cfg(feature = "module-tests")]
use crate::effects::bolt;
use crate::{
    actors::Actor, actors_ffi::send_impact, effects::strand, geometry::Vec3, terrain_ffi,
    weapons::area::Impact,
};

impl strand::Events for Host<'_> {
    fn contact(&self, actor: Actor, amount: u16) {
        let hit = Impact {
            id: 0,
            source: 0,
            amount,
            kind: 8,
        };
        send_impact(self.0, actor.handler(self.0), actor, hit);
    }
    fn ranked(&self, point: Vec3, rank: i32) -> i32 {
        terrain_ffi::ranked(self.0, point, rank)
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_reset_strands() {
    // SAFETY: mission setup owns the empty list.
    unsafe { enter(strand::reset) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_drain_strands() {
    // SAFETY: the mission arena is still mapped during teardown.
    unsafe { enter(strand::drain) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_update_strands(elapsed: u32) {
    // SAFETY: the effect phase owns the active list.
    unsafe { enter(|r| world(r).update_strands(elapsed)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_update_bolts(elapsed: u32) {
    // SAFETY: the effect phase owns the bolt pool.
    unsafe { enter(|r| bolt::update(r, elapsed)) }
}

#[cfg(feature = "module-tests")]
mod probes {
    use super::*;
    use crate::weapons::beam::Style;

    #[unsafe(no_mangle)]
    extern "C" fn fc_strand_style(definition: u32) -> Style {
        // SAFETY: the fixture supplies the complete definition record.
        unsafe { enter(|r| Style::custom(r, definition)) }
    }

    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_check_fixed_endpoint(
        point: *const i32,
        width: u16,
        radius: u16,
        flags: u16,
    ) -> u32 {
        // SAFETY: the fixture lends three coordinates until return.
        unsafe {
            enter(|r| {
                world(r).fixed_endpoint(|i| point.add(i).read_unaligned(), width, radius, flags)
            })
        }
    }

    #[unsafe(no_mangle)]
    extern "C" fn fc_check_actor_endpoint(
        actor: u32,
        model: u32,
        selector: u8,
        width: u16,
        radius: u16,
        flags: u16,
    ) -> u32 {
        // SAFETY: the fixture supplies live actor or model keys.
        unsafe { enter(|r| world(r).actor_endpoint(actor, model, selector, width, radius, flags)) }
    }

    #[unsafe(no_mangle)]
    extern "C" fn fc_check_build_strand(head: u32, tail: u32, style: Style) -> u32 {
        // SAFETY: the fixture transfers both endpoints to the strand.
        unsafe { enter(|r| world(r).build_strand(head, tail, style)) }
    }

    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_check_emit_bolt(
        span: u32,
        width: i16,
        speed: u32,
        color: u32,
        start: *const Vec3,
        end: *const Vec3,
    ) {
        // SAFETY: both points are readable for this synchronous fixture.
        unsafe {
            enter(|r| {
                bolt::emit(
                    r,
                    span,
                    width,
                    speed,
                    color,
                    start.read_unaligned(),
                    end.read_unaligned(),
                )
            })
        }
    }
}

//! Keep session observations in the same order as the mission actions.
//! The renderer reads a completed video grid only on a visible draw.
use super::{Actor, Call, Records, retire};
use crate::{
    actors::{
        interactions::{screen, teleport, trigger},
        messages::Method,
    },
    contacts::vector,
    geometry::world_axes,
    playback::{self, Playback, Start},
    terrain, terrain_ffi,
};

impl Call<'_> {
    fn body(self) -> Actor {
        Actor::at(self.actor).expect("interaction actor")
    }
    fn entrant(self) -> Actor {
        Actor::at(self.argument).expect("interaction entrant")
    }
    fn run(self, r: Records<'_>, program: u32, initial: u32) {
        crate::scripts_ffi::run(r, program, 0, initial, self.actor);
    }
    fn fallback(self, r: Records<'_>) -> u32 {
        if (1..=13).contains(&self.selector()) {
            0
        } else {
            self.common(r)
        }
    }
    fn screen_default(self, r: Records<'_>) -> u32 {
        if self.selector() == 12 || !(1..=14).contains(&self.selector()) {
            self.common(r)
        } else {
            0
        }
    }
}

pub(super) fn teleport(r: Records<'_>, call: Call) -> u32 {
    match call.kind() {
        Method::Size => return teleport::BYTES,
        Method::Init => {
            call.common(r);
            teleport::initialize(r, call.body(), call.definition(r), |point, rank| {
                terrain_ffi::ranked(r, point, rank)
            });
        }
        Method::Query => return teleport::accepts(r, call.body(), call.entrant()).into(),
        Method::Contact => teleport::enter(r, call.body(), call.entrant(), |program, value| {
            call.run(r, program, value)
        }),
        _ => return call.fallback(r),
    }
    0
}

pub(super) fn trigger(r: Records<'_>, call: Call) -> u32 {
    let run = |program, value| call.run(r, program, value);
    match call.kind() {
        Method::Size => return trigger::BYTES,
        Method::Init => {
            call.common(r);
            trigger::initialize(r, call.body(), call.definition(r), |point, rank| {
                terrain_ffi::ranked(r, point, rank)
            });
        }
        Method::Query => return trigger::accepts(r, call.body(), call.entrant()).into(),
        Method::Contact => {
            #[cfg(not(feature = "module-tests"))]
            crate::observation_ffi::events::pad(r, call.actor, call.argument);
            trigger::contact(
                r,
                call.body(),
                call.entrant(),
                |actor| retire(r, actor),
                run,
            );
        }
        Method::Tick => trigger::tick(
            r,
            call.body(),
            || {
                #[cfg(not(feature = "module-tests"))]
                crate::observation_ffi::events::queued(r, call.actor);
            },
            run,
        ),
        _ => return call.fallback(r),
    }
    0
}

pub(super) fn class_13(r: Records<'_>, call: Call) -> u32 {
    let a = call.actor;
    let clock = Playback(a + 160);
    match call.kind() {
        Method::Size => return 180,
        Method::Init => {
            call.common(r);
            let body = call.body();
            let clip = r.u32(r.u32(a + 40) + 16);
            if clip != 0 {
                clock.initialize(r, clip, Start::Forward, 0);
            }
            let def = call.definition(r);
            let yaw = i32::from(r.u16(def + 40) as i16);
            body.shape().set_basis(r, world_axes(r, yaw, 0, 0));
            let rank = terrain::layer_rank(r.u16(def + 42) as i16);
            let floor = terrain_ffi::ranked(r, vector(r, a + 80), rank);
            r.set_u32(a + 84, (floor as u32).wrapping_add(r.u32(def + 36)));
            body.set_flags(r, body.flags(r) | 0x00a0_0000);
            body.shape().refresh_center(r);
            return 0;
        }
        Method::Packet | Method::Impact => return 0,
        Method::Query => return u32::from(call.entrant().class(r) == 1),
        Method::Tick if r.u32(r.u32(a + 40) + 16) != 0 => {
            clock.step(r, Some(call.body()), call.argument, 0);
            playback::bounds(r, a + 40, r.u16(a + 172) as i16 as u32);
        }
        _ => {}
    }
    call.common(r)
}

pub(super) fn marker(r: Records<'_>, call: Call) -> u32 {
    match call.kind() {
        Method::Size => return screen::MARKER_BYTES,
        Method::Init => {
            call.common(r);
            screen::marker(r, call.body(), call.definition(r));
        }
        Method::Tick => {
            #[cfg(not(feature = "module-tests"))]
            crate::observation_ffi::events::marker(r, call.actor);
            screen::tick_marker(r, call.body());
        }
        Method::Release => screen::attach(r, call.body(), true),
        _ => return call.screen_default(r),
    }
    0
}

pub(super) fn video(r: Records<'_>, call: Call) -> u32 {
    match call.kind() {
        Method::Size => return screen::VIDEO_BYTES,
        Method::Init => {
            call.common(r);
            screen::video(r, call.body(), call.definition(r), |position| {
                terrain_ffi::query(r, position, false, false, false)
                    .map_or(0, |sample| sample.height)
            });
        }
        Method::Draw => {
            if !screen::visible(r, call.body()) {
                return 0;
            }
            crate::render_ffi::video(r, call.body());
            return 1;
        }
        Method::Tick => screen::tick_video(r, call.body()),
        _ => return call.screen_default(r),
    }
    0
}

//! Simulation-thread calls for movement. A single terrain request keeps
//! all eight rays on the same mutable wall-selection threshold.
use crate::actors::Actor;
use crate::movement::{Footprint, WallHit, World};
use crate::playback::{self, Playback, Start};
use crate::records::Records;
use crate::terrain_ffi;
#[cfg(feature = "module-tests")]
use crate::{movement, records::enter};

// Standalone motion fixtures do not link the script or camera services.
// The paired actor fixture installs the actual player damage function.
#[cfg(feature = "module-tests")]
mod probe {
    use crate::mission::State;
    type Hit = extern "C" fn(u32, u32, u32);
    static HIT: State<Option<Hit>> = State::new(None);

    #[unsafe(no_mangle)]
    extern "C" fn fc_test_motion_hit(callback: Option<Hit>) {
        HIT.try_with(|hit| *hit = callback).unwrap();
    }

    pub fn hit(player: u32, amount: u32, source: u32) {
        let callback = HIT
            .try_with(|hit| *hit)
            .unwrap()
            .expect("motion hit fixture");
        callback(player, amount, source);
    }
}

struct Host<'a>(Records<'a>);

impl World for Host<'_> {
    fn hit(&mut self, player: Actor, amount: i32, source: u32) {
        #[cfg(not(feature = "module-tests"))]
        crate::actors_ffi::damage::hit(self.0, player, amount, source);
        #[cfg(feature = "module-tests")]
        probe::hit(player.key(), amount as u32, source);
    }

    fn edges(&mut self, r: Records<'_>, previous: &Footprint, current: &Footprint) -> [WallHit; 8] {
        let mut walls = crate::terrain::Footprint::default();
        core::array::from_fn(|i| {
            let (start, end) = if i < 4 {
                (previous[i], current[i])
            } else {
                (current[i - 4], current[(i + 1) & 3])
            };
            terrain_ffi::edge(r, &mut walls, start, end).map_or_else(WallHit::default, |h| {
                WallHit {
                    point: h.point,
                    surface: h.surface,
                }
            })
        })
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_refresh_player_shape(actor: u32, blend: u32) {
    let player = Actor::at(actor).expect("player shape");
    // SAFETY: the player and model are live on the simulation thread.
    unsafe { enter(|r| movement::refresh_shape(r, player, blend as i32)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_resolve_player_contacts(actor: u32) -> u32 {
    let player = Actor::at(actor).expect("player contact");
    // SAFETY: the current mission owns the directory throughout this step.
    unsafe { enter(|r| movement::resolve(r, &mut Host(r), player)) }
}

use crate::geometry::Vec3;
use crate::movement::drive::{
    Driver, FormServices, Ground, Motion, Selection, Services, Track, Transition,
};

impl Services for Host<'_> {
    fn floor(&mut self, point: Vec3, normal: Option<&mut Vec3>, material: bool) -> Ground {
        let Some(sample) = terrain_ffi::query(self.0, point, normal.is_some(), material, true)
        else {
            return Ground {
                height: 0,
                material: 0,
                support: None,
            };
        };
        if let Some(target) = normal {
            *target = sample.normal;
        }
        Ground {
            height: sample.height,
            material: sample.material,
            support: sample.support,
        }
    }
    fn ceiling(&mut self, start: Vec3, end: Vec3) -> bool {
        terrain_ffi::surface(self.0, start, end, true) & 7 != 0
    }
    fn yaw(&mut self, platform: Actor, handler: u32) -> u32 {
        crate::actors_ffi::platform_yaw(self.0, platform, handler)
    }
    fn impact(&mut self, player: Actor, id: u32, amount: u16) {
        crate::actors_ffi::surface_impact(self.0, player, id, amount);
    }
    fn select(&mut self, track: Track, clip: u8, selection: Selection) {
        let (direction, flags) = match selection {
            Selection::Movement => (Start::Forward, 1),
            Selection::Forward => (Start::Forward, 0),
            Selection::Reverse => (Start::Reverse, 0),
        };
        Playback(track.key()).start(self.0, clip.into(), direction, flags);
    }
    fn advance(&mut self, actor: Actor, track: Track, rate: u32, transition: Transition) -> u32 {
        Playback(track.key()).step(self.0, Some(actor), rate, transition as u32)
    }
    fn bounds(&mut self, actor: Actor, frame: i16) {
        playback::bounds(self.0, actor.shape().key(), frame as u32)
    }
    fn sound(&mut self, actor: Actor, event: u32) {
        crate::sound::sound_loop(event, actor.key())
    }
    fn follow(&mut self, actor: Actor, event: u32) {
        crate::sound::follow(event, actor.key())
    }
}

impl FormServices for Host<'_> {
    fn denied(&mut self, body: Actor) {
        crate::sound::event(42, body.key())
    }
    fn dismiss(&mut self, guide: Actor) {
        crate::actors_ffi::retire(self.0, guide);
    }
}

pub fn reset(r: Records<'_>, body: Actor) {
    Driver::new(r, body).reset(&mut Host(r), |instance, model| {
        crate::contacts::Shape::at(instance).initialize(r, model, 0)
    });
}

pub fn drive(r: Records<'_>, actor: Actor, elapsed: u32, steps: u32) -> Motion {
    Driver::new(r, actor).drive(&mut Host(r), elapsed, steps)
}

const _: () = {
    use core::mem::{align_of, offset_of, size_of};
    assert!(size_of::<Motion>() == 8 && align_of::<Motion>() == 4);
    assert!(offset_of!(Motion, landing_damage) == 0 && offset_of!(Motion, started_change) == 4);
};

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_move_player(actor: u32, elapsed: u32, steps: u32) -> Motion {
    let player = Actor::at(actor).expect("moving player");
    // SAFETY: the player update owns the page directory throughout.
    unsafe { enter(|r| drive(r, player, elapsed, steps)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_walk_player(actor: u32, steps: u32, actions: u32) -> u32 {
    let player = Actor::at(actor).expect("walking player");
    // SAFETY: a simulation update owns the page directory throughout.
    unsafe { enter(|r| Driver::new(r, player).walk(&mut Host(r), steps as i32, actions)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_hover_player(actor: u32, elapsed: u32, steps: u32, actions: u32) -> u32 {
    let player = Actor::at(actor).expect("hovering player");
    // SAFETY: a simulation update owns the page directory throughout.
    unsafe { enter(|r| Driver::new(r, player).hover(&mut Host(r), elapsed, steps as i32, actions)) }
}

// The C checks can inject a surface after a real step without advancing
// the actor clock. Shipping callers reach this code through movement.
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_step_on_surface(actor: u32, material: u32) {
    let player = Actor::at(actor).expect("player on surface");
    // SAFETY: tests provide synchronous mission records.
    unsafe { enter(|r| Driver::new(r, player).surface(&mut Host(r), material)) }
}

#[cfg(feature = "module-tests")]
mod trace {
    use super::Actor;
    use crate::mission::State;

    type Move = extern "C" fn(u32, u32, u32, u32, bool);
    type Shape = extern "C" fn(u32, u32);
    static HOOKS: State<(Option<Move>, Option<Shape>)> = State::new((None, None));

    #[unsafe(no_mangle)]
    extern "C" fn fc_trace_motion(movement: Option<Move>, shape: Option<Shape>) {
        HOOKS.try_with(|hooks| *hooks = (movement, shape)).unwrap();
    }
    pub fn observe_move(actor: Actor, elapsed: u32, steps: u32, actions: u32, hover: bool) {
        if let Some(callback) = HOOKS.try_with(|hooks| hooks.0).unwrap() {
            callback(actor.key(), elapsed, steps, actions, hover);
        }
    }
    pub fn observe_shape(actor: Actor, blend: u32) {
        if let Some(callback) = HOOKS.try_with(|hooks| hooks.1).unwrap() {
            callback(actor.key(), blend);
        }
    }
}
#[cfg(feature = "module-tests")]
pub use trace::{observe_move, observe_shape};

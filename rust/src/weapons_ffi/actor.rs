//! Actor firing and cadence share one host. Mounted and airborne callers
//! enter here. The cadence itself delivers a shot directly.
use super::{Actor, Records, Services, Vec3};
#[cfg(feature = "module-tests")]
use super::{enter, owner};
use crate::{
    random,
    targeting::{Cone, search},
    terrain, terrain_ffi,
    weapons::{actor, area::Impact, beam, cadence},
};

unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn fc_fixed_endpoint(point: *const Vec3, width: u16, radius: u16, flags: u16) -> u32;
    #[cfg(feature = "module-tests")]
    fn fc_actor_endpoint(
        actor: u32,
        model: u32,
        selector: u8,
        width: u16,
        radius: u16,
        flags: u16,
    ) -> u32;
    #[cfg(feature = "module-tests")]
    fn fc_build_strand(head: u32, tail: u32, style: beam::Style) -> u32;
    #[cfg(feature = "module-tests")]
    fn fc_emit_bolt(
        span: u32,
        width: i16,
        speed: u32,
        color: u32,
        start: *const Vec3,
        end: *const Vec3,
    );
}

#[cfg(feature = "module-tests")]
unsafe extern "C" {
    fn trap_cast_player_beam(start: *const Vec3, end: *const Vec3, point: *mut Vec3) -> u32;
    fn trap_shot_point(source: u32, parent: u32, target: u32, model: u32, socket: u8, amount: u32);
    fn trap_random_primary() -> u32;
    fn trap_fire_actor_weapon(weapon: u32, actor: u32, parent: u32, commit: u8) -> u8;
    fn trap_target_distance(source: u32, target: u32, radius: u32, cutoff: u32) -> u32;
    fn trap_find_target(source: u32, query: search::Query) -> u32;
    fn trap_cast_ray(
        start: *const Vec3,
        end: *const Vec3,
        hit: *mut Vec3,
        height: *mut i32,
        mode: u32,
    ) -> u32;
    fn fc_test_compact(actor: u32, slot: u32);
}

impl<const PROBE: bool> Services<PROBE> {
    fn draw(&self) -> u32 {
        #[cfg(feature = "module-tests")]
        if PROBE {
            // SAFETY: the actor fixture owns its scripted draw sequence.
            return unsafe { trap_random_primary() };
        }
        random::primary()
    }
}

impl<const PROBE: bool> actor::Events for Services<PROBE> {
    fn sound_at(&self, sound: u8, x: u32, z: u32) {
        crate::sound::point(sound.into(), x, z)
    }
    fn blocked(&self, r: Records<'_>, start: Vec3, end: Vec3) -> bool {
        #[cfg(feature = "module-tests")]
        if PROBE {
            // SAFETY: synchronous observer reads exactly three coordinates.
            return unsafe {
                trap_cast_ray(
                    &start,
                    &end,
                    core::ptr::null_mut(),
                    core::ptr::null_mut(),
                    1,
                ) != 0
            };
        }
        terrain_ffi::surface(r, start, end, true) != 0
    }
    fn bolt(&self, _r: Records<'_>, origin: Vec3, end: Vec3) {
        #[cfg(not(feature = "module-tests"))]
        crate::effects::bolt::emit(_r, 320, 96, 0x30000, 0x08087f00, origin, end);
        #[cfg(feature = "module-tests")]
        // SAFETY: both points remain readable throughout effect creation.
        unsafe {
            fc_emit_bolt(320, 96, 0x30000, 0x08087f00, &origin, &end)
        }
    }
}

impl<const PROBE: bool> beam::Host for Services<PROBE> {
    fn draw(&self) -> u32 {
        self.draw()
    }
    fn wall(&self, r: Records<'_>, start: Vec3, end: Vec3) -> Option<Vec3> {
        #[cfg(feature = "module-tests")]
        if PROBE {
            let mut point = [0; 3];
            // SAFETY: the fixture writes only the supplied point on hit.
            let surface =
                unsafe { trap_cast_ray(&start, &end, &mut point, core::ptr::null_mut(), 1) };
            return (surface != 0).then_some(point);
        }
        terrain_ffi::intersection(r, start, end)
    }
    fn impact(&self, r: Records<'_>, handler: u32, target: Actor, hit: Impact) {
        crate::actors_ffi::send_impact(r, handler, target, hit)
    }
    fn fixed(&self, _r: Records<'_>, point: Vec3, width: u16) -> u32 {
        #[cfg(not(feature = "module-tests"))]
        {
            crate::effects_ffi::world(_r).fixed_endpoint(|i| point[i], 0, width, 0)
        }
        #[cfg(feature = "module-tests")]
        // SAFETY: coordinates are copied before the endpoint is returned.
        unsafe {
            fc_fixed_endpoint(&point, 0, width, 0)
        }
    }
    fn attached(&self, _r: Records<'_>, actor: Actor, width: u16) -> u32 {
        #[cfg(not(feature = "module-tests"))]
        {
            crate::effects_ffi::world(_r).actor_endpoint(actor.key(), 0, 255, 0, width, 0)
        }
        #[cfg(feature = "module-tests")]
        // SAFETY: the live target is referenced by key.
        unsafe {
            fc_actor_endpoint(actor.key(), 0, 255, 0, width, 0)
        }
    }
    fn strand(&self, _r: Records<'_>, head: u32, tail: u32, style: beam::Style) {
        #[cfg(not(feature = "module-tests"))]
        crate::effects_ffi::world(_r).build_strand(head, tail, style);
        #[cfg(feature = "module-tests")]
        // SAFETY: both endpoints transfer even if construction fails.
        unsafe {
            fc_build_strand(head, tail, style);
        }
    }
    fn point(&self, r: Records<'_>, shot: crate::weapons::area::ribbon::Shot) {
        #[cfg(feature = "module-tests")]
        if PROBE {
            // SAFETY: the actor fixture observes the immediate request by value.
            unsafe {
                trap_shot_point(
                    shot.source,
                    shot.parent,
                    shot.target,
                    shot.model,
                    shot.socket,
                    shot.amount,
                )
            }
            return;
        }
        shot.start(r, &mut Services::<false>);
    }
}

impl<const PROBE: bool> beam::Player for Services<PROBE> {
    fn repeat(&self, actor: Actor, event: u8) {
        crate::sound::repeat(actor.key(), event.into())
    }
    fn player_wall(&self, r: Records<'_>, start: Vec3, end: Vec3) -> Option<Vec3> {
        // The player checks just the low surface byte. An actor checks
        // the complete result, including the material in the high byte.
        #[cfg(feature = "module-tests")]
        if PROBE {
            let mut point = [0; 3];
            // SAFETY: the observer writes one three-word intersection.
            let surface = unsafe { trap_cast_player_beam(&start, &end, &mut point) };
            return (surface as u8 != 0).then_some(point);
        }
        terrain::beam(r, start, end)
            .filter(|hit| hit.surface as u8 != 0)
            .map(|hit| hit.point)
    }
    fn blast(&self, r: Records<'_>, blast: crate::damage::area::Blast, origin: impl Fn() -> Vec3) {
        crate::actors_ffi::damage::send(r, blast, origin)
    }
    fn player_bolt(
        &self,
        _r: Records<'_>,
        span: u32,
        speed: u32,
        color: u32,
        start: Vec3,
        end: Vec3,
    ) {
        #[cfg(not(feature = "module-tests"))]
        crate::effects::bolt::emit(_r, span, 48, speed, color, start, end);
        #[cfg(feature = "module-tests")]
        // SAFETY: both coordinates remain live until the bolt is emitted.
        unsafe {
            fc_emit_bolt(span, 48, speed, color, &start, &end)
        }
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_test_fire_special(actor: u32, slot: u32, effect: u8) {
    // SAFETY: this fixture owns a live player, weapon and target.
    unsafe { enter(|r| beam::special(r, &Services::<true>, owner(actor), slot, effect)) }
}

impl<const PROBE: bool> cadence::Events for Services<PROBE> {
    fn compacting(&self, _actor: Actor, _slot: u32) {
        #[cfg(feature = "module-tests")]
        if PROBE {
            // SAFETY: the observer sees the original inbox before removal.
            unsafe { fc_test_compact(_actor.key(), _slot) }
        }
    }
    fn draw(&self) -> u32 {
        self.draw()
    }
    fn announce(&self, r: Records<'_>, script: u32, dead: bool, number: u32, source: Actor) {
        crate::scripts_ffi::run(r, script, dead.into(), number, source.key());
    }
    fn retained(
        &self,
        r: Records<'_>,
        source: Actor,
        target: Actor,
        radius: u32,
        cutoff: u32,
    ) -> bool {
        #[cfg(feature = "module-tests")]
        if PROBE {
            // SAFETY: scripted fixture receives numeric keys only.
            return unsafe {
                trap_target_distance(source.key(), target.key(), radius, cutoff) as i32 >= 0
            };
        }
        Cone::new(radius, cutoff)
            .distance(r, source, target)
            .is_some()
    }
    fn find(&self, r: Records<'_>, source: Actor, query: search::Query) -> Option<Actor> {
        #[cfg(feature = "module-tests")]
        if PROBE {
            // SAFETY: the query has a checked C layout and no pointers.
            return Actor::at(unsafe { trap_find_target(source.key(), query) });
        }
        search::find(r, source, query, random::primary, |a, b| {
            terrain_ffi::surface(r, a, b, false) != 0
        })
    }
    fn fire(&self, r: Records<'_>, weapon: u32, source: Actor, parent: u32, commit: u8) -> u8 {
        #[cfg(feature = "module-tests")]
        if PROBE {
            // SAFETY: arguments are keys and the original commit byte.
            return unsafe { trap_fire_actor_weapon(weapon, source.key(), parent, commit) };
        }
        actor::fire(r, self, weapon, source, parent, commit != 0)
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_init_cadence(settings: u32, weapon: u32) {
    // SAFETY: setup owns the live settings and weapon.
    unsafe { enter(|r| cadence::initialize(r, settings, weapon)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_update_cadence(w: u32, elapsed: u32, a: u32, p: u32, commit: u32) -> u8 {
    // SAFETY: the actor handler owns this update through synchronous dispatch.
    unsafe {
        enter(|r| {
            cadence::update(
                r,
                &Services::<false>,
                w,
                elapsed as u16,
                owner(a),
                p,
                commit as u8,
            )
        })
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_test_update_cadence(w: u32, elapsed: u32, a: u32, p: u32, commit: u32) -> u8 {
    // SAFETY: the turret fixture supplies its active records and callbacks.
    unsafe {
        enter(|r| {
            cadence::update(
                r,
                &Services::<true>,
                w,
                elapsed as u16,
                owner(a),
                p,
                commit as u8,
            )
        })
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_test_fire_actor_weapon(w: u32, a: u32, p: u32, commit: u8) -> u8 {
    // SAFETY: the fixture supplies this weapon and observes dispatch.
    unsafe { enter(|r| actor::fire(r, &Services::<true>, w, owner(a), p, commit != 0)) }
}

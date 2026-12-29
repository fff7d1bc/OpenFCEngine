//! Host services that publish sound, model and effect requests. A callback
//! only sees its own values. The simulation owns the records on return.
use crate::weapons::{
    Launch, Payload, Prediction, Shots, ammo,
    area::{pulse::loadout, ribbon::Shot},
    player::{self, Controls},
};
use crate::{
    actors::Actor,
    effects::request::Placement,
    geometry::{self, Vec3},
    records::Records,
    targeting,
};
use core::ffi::c_void;
use core::ptr;

mod actor;
mod area;
pub(crate) mod impact;
#[cfg(feature = "module-tests")]
use crate::module_tests::shots as probes;
pub(crate) mod requests;

#[cfg(not(feature = "module-tests"))]
pub(crate) use crate::effects_ffi::request::fc_request_effect;
pub(crate) use requests::debris;

pub(crate) fn placement_data(placement: Option<&Placement>) -> *const c_void {
    placement.map_or(ptr::null(), |p| p.words().as_ptr().cast())
}

pub(crate) fn emit_effect(owner: u32, code: u8, placement: Option<&Placement>, bank: u32) {
    // SAFETY: this synchronous request finishes before the placement expires.
    unsafe {
        fc_request_effect(owner, code.into(), placement_data(placement), bank, 0);
    }
}

unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn probe_model_socket(instance: u32, slot: u32, out: *mut c_void);
    #[cfg(feature = "module-tests")]
    pub(crate) fn fc_request_effect(
        owner: u32,
        code: u32,
        data: *const c_void,
        bank: u32,
        handler: u32,
    ) -> u32;
    #[cfg(feature = "module-tests")]
    fn fc_shot_chain(actor: u32, target: u32, model: u32, socket: u8, amount: u32);
    #[cfg(feature = "module-tests")]
    fn fc_area_effect(actor: u32, amount: u32, variant: u32) -> i32;
    #[cfg(feature = "module-tests")]
    fn fc_fire_special(actor: u32, slot: u32, effect: u8);
}

#[cfg(feature = "module-tests")]
use crate::{records::enter, weapons::ammo::Slot};

#[cfg(feature = "module-tests")]
fn owner(key: u32) -> Actor {
    Actor::at(key).expect("missing weapon owner")
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_weapon_definition(id: u8) -> u32 {
    // SAFETY: the live table belongs to this synchronous mission call.
    unsafe { enter(|r| ammo::definition(r, id).unwrap_or(0)) }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_refill_slot(actor: u32, slot: u32, amount: i32) -> i32 {
    // SAFETY: a pickup or recovery supplies the live player's key.
    unsafe { enter(|r| ammo::refill(r, Slot::of(r, owner(actor), slot), amount).into()) }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_boost_slot(actor: u32, slot: u32) {
    // SAFETY: this simulation call owns the weapon table and player.
    unsafe { enter(|r| ammo::boost(r, Slot::of(r, owner(actor), slot))) }
}
pub(crate) fn load_ammo(r: Records<'_>, actor: Actor) -> Result<(), ammo::Missing> {
    ammo::load(r, actor, |slot| {
        loadout::reserve(r, &Services::<false>, actor, slot);
    })
}

#[cfg(feature = "module-tests")]
#[repr(C)]
struct AmmoLoad {
    ok: u16,
    side: u8,
    id: u8,
}

#[cfg(feature = "module-tests")]
const _: () = {
    use core::mem::{align_of, offset_of, size_of};
    assert!(size_of::<AmmoLoad>() == 4 && align_of::<AmmoLoad>() == 2);
    assert!(offset_of!(AmmoLoad, side) == 2 && offset_of!(AmmoLoad, id) == 3);
};

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_load_player_ammo(actor: u32) -> AmmoLoad {
    let actor = owner(actor);
    // SAFETY: mission setup supplies a player. Pulse construction
    // completes before the next weapon ID is sampled.
    let result = unsafe { enter(|r| load_ammo(r, actor)) };
    match result {
        Ok(()) => AmmoLoad {
            ok: 1,
            side: 0,
            id: 0,
        },
        Err(missing) => AmmoLoad {
            ok: 0,
            side: missing.side,
            id: missing.id,
        },
    }
}

pub(crate) struct Services<const PROBE: bool>;
impl<const PROBE: bool> Shots for Services<PROBE> {
    fn socket(&self, r: Records<'_>, instance: u32, slot: u32) -> Vec3 {
        #[cfg(feature = "module-tests")]
        if PROBE {
            let mut point = [0; 3];
            // SAFETY: the observer writes three words and keeps no pointer.
            unsafe { probe_model_socket(instance, slot, point.as_mut_ptr().cast()) }
            return point;
        }
        crate::contacts::Shape::at(instance).socket(r, slot)
    }
    fn effect(&self, owner: u32, id: u8, placement: Option<&[u32; 19]>, player: bool) -> u32 {
        let data = placement.map_or(ptr::null(), |p| p.as_ptr().cast());
        // SAFETY: optional placement stays readable through synchronous use.
        unsafe { fc_request_effect(owner, id.into(), data, player.into(), 0) }
    }
    fn area(&self, r: Records<'_>, actor: Actor, amount: u32, variant: Option<u32>) -> bool {
        #[cfg(feature = "module-tests")]
        if PROBE {
            // SAFETY: the isolated trigger fixture decides whether to charge.
            return unsafe { fc_area_effect(actor.key(), amount, variant.unwrap_or(0)) != 0 };
        }
        loadout::trigger(r, &Services::<false>, actor, amount, variant)
    }
    fn chain(&self, r: Records<'_>, shot: Shot) {
        #[cfg(feature = "module-tests")]
        if PROBE {
            // SAFETY: the dispatch fixture receives its request by value.
            return unsafe {
                fc_shot_chain(
                    shot.source,
                    shot.target,
                    shot.model,
                    shot.socket,
                    shot.amount,
                )
            };
        }
        shot.chain(r, &mut Services::<false>);
    }
    fn normalize(&self, r: Records<'_>, point: Vec3) -> Vec3 {
        #[cfg(feature = "module-tests")]
        if PROBE {
            return probes::normalize(point);
        }
        geometry::normalize(r, point)
    }
    fn lead(&self, r: Records<'_>, prediction: Prediction) -> Vec3 {
        #[cfg(feature = "module-tests")]
        if PROBE {
            return probes::lead(prediction);
        }
        crate::weapons::launch::lead(r, prediction)
    }
    fn arc(&self, r: Records<'_>, speed: i32, origin: Vec3, target: Vec3, gravity: i32) -> Vec3 {
        #[cfg(feature = "module-tests")]
        if PROBE {
            return probes::arc(speed, origin, target, gravity);
        }
        crate::weapons::launch::arc(r, speed, origin, target, gravity)
    }
    fn launch(&self, r: Records<'_>, launch: &mut Launch, payload: Payload) -> u32 {
        #[cfg(feature = "module-tests")]
        if PROBE {
            return probes::launch(r, launch, payload);
        }
        requests::launch(r, launch, payload)
    }
}

impl<const PROBE: bool> Controls for Services<PROBE> {
    fn sound(&self, event: u8, actor: Actor) {
        crate::sound::event(event.into(), actor.key())
    }
    fn special(&self, r: Records<'_>, actor: Actor, slot: u32, effect: u8) {
        #[cfg(feature = "module-tests")]
        if PROBE {
            // SAFETY: the isolated player fixture logs a request by value.
            return unsafe { fc_fire_special(actor.key(), slot, effect) };
        }
        crate::weapons::beam::special(r, self, actor, slot, effect)
    }
    fn cycle(&self, r: Records<'_>, actor: Actor) {
        #[cfg(feature = "module-tests")]
        if PROBE {
            return probes::cycle(actor);
        }
        targeting::acquire(r, actor, false);
    }
    fn latch(&self, r: Records<'_>, actions: u32, key: u32) {
        #[cfg(feature = "module-tests")]
        if let Some(callback) = crate::module_tests::camera::hooks().latch {
            return callback(actions, key);
        }
        crate::input::Latch::sample_at(r, actions, key);
    }
}

pub fn fire(r: Records<'_>, actor: Actor) {
    player::fire(r, &Services::<false>, actor);
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_fire_player_weapons(actor: u32) {
    // SAFETY: player update is synchronous, without any outstanding record borrow.
    unsafe { enter(|r| fire(r, owner(actor))) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_test_fire_player_weapons(actor: u32) {
    // SAFETY: the test supplies an equipped player and observers.
    unsafe { enter(|r| player::fire(r, &Services::<true>, owner(actor))) }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
pub extern "C" fn fc_trigger_weapon(actor: u32, index: u32) {
    // SAFETY: the test supplies a player and isolates one trigger.
    unsafe { enter(|r| player::trigger(r, &Services::<true>, owner(actor), index)) }
}

#[cfg(feature = "module-tests")]
pub mod refills {
    use crate::mission::State;
    type Observer = extern "C" fn(u32, u32, i32);
    static OBSERVER: State<Option<Observer>> = State::new(None);

    #[unsafe(no_mangle)]
    extern "C" fn fc_test_refill_observer(observer: Option<Observer>) {
        OBSERVER.try_with(|current| *current = observer).unwrap();
    }
    pub fn observe(actor: u32, slot: u32) {
        if let Some(observer) = OBSERVER.try_with(|current| *current).unwrap() {
            observer(actor, slot, -1);
        }
    }
}

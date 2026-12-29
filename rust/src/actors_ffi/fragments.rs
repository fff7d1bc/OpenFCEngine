//! Effect placements live only for a synchronous request. The actor
//! scheduler owns a breakup's identity and publishes it after assembly.
use super::{Actor, Call, Construction, Records, construct, drawing, enter, retire};
use crate::{
    actors::{handler, messages::Method},
    effects_ffi::{self, Message},
    effects_ffi::{fc_attach_effect, fc_spawn_effect},
    fragments::{
        Events, Impulse, World,
        components::{self, Start},
    },
    geometry::Vec3,
    pool::Route,
    pool_ffi::storage,
    terrain_ffi,
    weapons_ffi::fc_request_effect,
};
use core::ptr;

unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn fc_draw_model_pieces(shape: u32, groups: u32, motion: u32, selection: u32);
    #[cfg(feature = "module-tests")]
    fn trap_random_primary() -> u32;
}

struct Assembly<'a> {
    r: Records<'a>,
    start: Start,
}

impl Construction for Assembly<'_> {
    fn handler(&self, _: Records<'_>) -> u32 {
        handler::BREAKUP
    }
    fn size(&self, target: u32) -> u32 {
        Call::new(1, 0, 0, 0).local(target, || components::BYTES)
    }
    fn initialize(&self, target: u32, actor: Actor) {
        Call::new(2, actor.key(), 0, 0).local(target, || {
            world(self.r).assemble(actor, self.start);
            0
        });
    }
}

pub(crate) struct Effects<'a>(Records<'a>);

pub(crate) fn world(r: Records<'_>) -> World<'_, Effects<'_>> {
    World {
        r,
        host: Effects(r),
    }
}

impl Events for Effects<'_> {
    fn draw(&self) -> u32 {
        #[cfg(not(feature = "module-tests"))]
        {
            crate::random::primary()
        }
        #[cfg(feature = "module-tests")]
        // SAFETY: standalone fixtures supply a scripted draw sequence.
        unsafe {
            trap_random_primary()
        }
    }
    fn floor(&self, point: Vec3) -> i32 {
        terrain_ffi::query(self.0, point, false, false, false).map_or(0, |sample| sample.height)
    }
    fn allocate(&self, bytes: u32, route: Route) -> u32 {
        storage::allocate(bytes, route)
    }
    fn release(&self, key: u32) {
        storage::release(key);
    }
    fn crowded(&self) -> bool {
        storage::crowded()
    }
    fn attach(&self) -> u32 {
        // SAFETY: a blank attachment retains no placement or actor.
        unsafe { fc_attach_effect(0, 0, 0, ptr::null(), 0, 0) }
    }
    fn spawn(&self, link: u32, code: u32, motion: Option<Impulse>, bank: u32) {
        let mut data = [0u32; 19];
        let placement = if let Some(impulse) = motion {
            data[1..4].copy_from_slice(&impulse.direction.map(|axis| axis as u32));
            data[16] = impulse.magnitude.into();
            data[18] = 2 << 8;
            data.as_ptr().cast()
        } else {
            ptr::null()
        };
        // SAFETY: the live attachment and optional placement remain
        // valid until this synchronous constructor returns.
        unsafe {
            fc_spawn_effect(link, 0, code, placement, bank);
        }
    }
    fn request(&self, code: u8, radius: i32, position: Vec3, bank: u32) {
        let mut data = [0u32; 19];
        data[0] = radius as u32;
        data[4..7].copy_from_slice(&position.map(|axis| axis as u32));
        data[18] = 5 << 8;
        // SAFETY: the request copies its placement while the array is live.
        unsafe {
            fc_request_effect(0, code.into(), data.as_ptr().cast(), bank, 0);
        }
    }
    fn split(&self, start: Start) {
        construct(self.0, &Assembly { r: self.0, start });
    }
}

unsafe fn start(r: Records<'_>, owner: u32, data: *const u8) -> u32 {
    // SAFETY: the effect callback lends an optional 76-byte placement
    // until return. Read just the fields selected by its motion flag.
    unsafe {
        let impulse = if !data.is_null() && data.add(73).read() & 2 != 0 {
            Some(Impulse {
                direction: data.add(4).cast::<Vec3>().read_unaligned(),
                magnitude: data.add(64).cast::<u16>().read_unaligned(),
            })
        } else {
            None
        };
        world(r).start(owner, impulse).into()
    }
}

pub(crate) unsafe fn message(r: Records<'_>, message: Message) -> u32 {
    match message.method {
        // SAFETY: the dispatcher lends the placement for the entire launch.
        0 => unsafe { start(r, message.owner, message.overrides.cast()) },
        1 => 0,
        10 => {
            world(r).release(message.owner);
            0
        }
        _ => effects_ffi::common(r, message),
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_start_fragments(owner: u32, data: *const u8) -> i32 {
    // SAFETY: the standalone fixture provides a live placement or null.
    unsafe { enter(|r| start(r, owner, data) as i32) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_free_fragment_owner(owner: u32) {
    // SAFETY: the effect release callback owns this generator.
    unsafe { enter(|r| world(r).release(owner)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_update_fragments(first: u32, elapsed: u32) {
    // SAFETY: the effect pass lends the current list through this walk.
    unsafe { enter(|r| world(r).update(first, elapsed)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_remove_fragments(first: u32) {
    // SAFETY: expiry is synchronous and may start more effects.
    unsafe { enter(|r| world(r).remove(first)) }
}

// Initial construction uses the typed Assembly above. Later dispatch
// needs only the new actor and its owned motion records.
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_model_breakup_method(call: Call) -> u32 {
    // SAFETY: the scheduler holds storage until the release callback.
    unsafe {
        enter(|r| {
            let actor = || Actor::at(call.actor).expect("breakup actor");
            match call.kind() {
                Method::Size => return components::BYTES,
                Method::Color => return 1,
                Method::Draw => drawing::with_shifts(r, actor(), || {
                    let (groups, motion, selection) = components::draw(r, call.actor);
                    #[cfg(feature = "module-tests")]
                    fc_draw_model_pieces(call.actor + 40, groups, motion, selection);
                    #[cfg(not(feature = "module-tests"))]
                    crate::render_ffi::pieces(r, call.actor + 40, groups, motion, selection);
                }),
                Method::Tick if components::finished(r, actor(), call.argument) => {
                    retire(r, actor())
                }
                Method::Release => {
                    let motion = components::motion(r, call.actor);
                    if motion != 0 {
                        storage::release(motion);
                    }
                }
                _ => {}
            }
            0
        })
    }
}

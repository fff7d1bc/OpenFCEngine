//! The game thread holds the message and all synchronous payloads until
//! delivery returns. A sweep can run after either actor has lost its ID.
use super::{Call, damage, player};
use crate::{
    actors::{
        Actor, SESSION,
        messages::Method,
        pilots::{self, Action},
    },
    bindings,
    damage::Recipient,
    player::{Player, turn::Live},
    records::{Records, enter},
};

#[cfg(feature = "module-tests")]
unsafe extern "C" {
    fn fc_draw_player_proxy(proxy: u32);
}

fn release(r: Records<'_>, actor: u32) {
    let block = r.u32(actor + pilots::BLOCK);
    if block == 0 {
        return;
    }
    // The slot and its generation must disappear before the allocator
    // returns the block. The proxy may already have been reclaimed.
    bindings::release(actor, block);
    crate::pool_ffi::storage::release(block);
    r.set_u32(actor + pilots::BLOCK, 0);
}

fn pilot<const FULL: bool>(r: Records<'_>, call: Call) -> u32 {
    let key = call.actor;
    match pilots::pilot(call.kind()) {
        Action::Size(size) => return size,
        Action::Query => {
            return pilots::can_touch(r, Actor::at(key).expect("pilot"), call.argument).into();
        }
        Action::Initialize => {
            assert!(FULL, "unexpected pilot setup in a hit");
            player::initialize(r, call);
        }
        Action::Tick => {
            assert!(FULL, "unexpected pilot tick in a hit");
            bindings::with_pilot(r, key, |pilot| pilot.tick(call.argument, &Live));
        }
        Action::Down => bindings::with_pilot(r, key, Player::down),
        Action::Release => release(r, key),
        Action::Damage => return damage::receive(r, call, Recipient::Player),
        Action::Ignore => (),
        Action::Common => return call.common(r),
        Action::Draw | Action::Stop => unreachable!("proxy response on a pilot"),
    }
    0
}

fn proxy(r: Records<'_>, call: Call) -> u32 {
    let body = || Actor::at(call.actor).expect("player proxy");
    let owner = || pilots::owner(r, body());
    match pilots::proxy(call.kind()) {
        Action::Size(size) => return size,
        Action::Initialize => {
            super::factory::proxy(r, body(), call);
        }
        Action::Query => return (owner() != call.argument).into(),
        Action::Draw => {
            if let Some(pilot) = Actor::at(owner())
                && pilot.flags(r) & 32 == 0
            {
                #[cfg(not(feature = "module-tests"))]
                crate::render_ffi::player::draw(r, body());
                #[cfg(feature = "module-tests")]
                // SAFETY: the actor fixture owns the current player.
                unsafe {
                    fc_draw_player_proxy(call.actor)
                };
                return 5;
            }
        }
        Action::Damage => {
            if let Some(pilot) = Actor::at(owner()) {
                return damage::receive(r, call.for_actor(pilot.key()), Recipient::Player);
            }
        }
        Action::Stop if r.u32(r.u32(SESSION) + 92) == 1 => (),
        Action::Stop | Action::Common => return call.common(r),
        Action::Ignore => (),
        Action::Tick | Action::Down | Action::Release => unreachable!("pilot response on a proxy"),
    }
    0
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_player_mech_method(call: Call) -> u32 {
    // SAFETY: the dispatcher enters with the live world for this callback.
    unsafe { enter(|r| pilot::<true>(r, call)) }
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_player_proxy_method(call: Call) -> u32 {
    // SAFETY: the dispatcher enters with the live world for this callback.
    unsafe { enter(|r| proxy(r, call)) }
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_lost_player_method(call: Call) -> u32 {
    if call.kind() == Method::Release {
        // SAFETY: the actor is still resident for its final callback.
        unsafe { enter(|r| release(r, call.actor)) }
    }
    0
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(super) extern "C" fn fc_lost_proxy_method(call: Call) -> u32 {
    if call.kind() == Method::Release {
        // SAFETY: common release runs before the sweep frees the proxy.
        unsafe { enter(|r| call.common(r)) }
    } else {
        0
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_test_player_hit_method(call: Call) -> u32 {
    // SAFETY: the packet fixture owns live records through release.
    unsafe { enter(|r| pilot::<false>(r, call)) }
}

#[cfg(feature = "module-tests")]
pub(crate) fn deliver(target: u32, call: Call) -> Option<u32> {
    use crate::actors::handler;
    let method = match target {
        handler::PLAYER => fc_player_mech_method,
        handler::PLAYER_PROXY => fc_player_proxy_method,
        handler::LOST_PLAYER => fc_lost_player_method,
        handler::LOST_PROXY => fc_lost_proxy_method,
        _ => return None,
    };
    Some(call.local(target, || method(call)))
}

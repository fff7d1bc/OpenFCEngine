//! The game thread holds the message and all synchronous payloads until
//! delivery returns. A sweep can run after either actor has lost its ID.
#[cfg(feature = "module-tests")]
use super::enter;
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
    records::Records,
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

pub(super) fn proxy(r: Records<'_>, call: Call) -> u32 {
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

pub(super) fn mech(r: Records<'_>, call: Call) -> u32 {
    pilot::<true>(r, call)
}

pub(super) fn lost_player(r: Records<'_>, call: Call) -> u32 {
    if call.kind() == Method::Release {
        release(r, call.actor);
    }
    0
}

pub(super) fn lost_proxy(r: Records<'_>, call: Call) -> u32 {
    if call.kind() == Method::Release {
        call.common(r)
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
pub(crate) fn deliver(r: Records<'_>, target: u32, call: Call) -> Option<u32> {
    use crate::actors::handler;
    let method = match target {
        handler::PLAYER => mech,
        handler::PLAYER_PROXY => proxy,
        handler::LOST_PLAYER => lost_player,
        handler::LOST_PROXY => lost_proxy,
        _ => return None,
    };
    Some(call.local(target, || method(r, call)))
}

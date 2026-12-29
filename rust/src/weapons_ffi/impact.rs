//! Immediate effect requests borrow the caller's optional placement record.
#[cfg(feature = "module-tests")]
use super::enter;
use super::{Actor, fc_request_effect};
use crate::{random, weapons::impact};
use core::ffi::c_void;

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_matches_player_impact(source: u32) -> u32 {
    // SAFETY: the C caller supplies a live source or zero.
    unsafe {
        enter(|r| {
            Actor::at(source)
                .is_some_and(|actor| impact::player_bank(r, actor))
                .into()
        })
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_emit_impact(
    selector: u8,
    key: u32,
    overrides: *const c_void,
    mask: u16,
    mode: u32,
) {
    let actor = Actor::at(key).expect("impact actor");
    // SAFETY: the caller keeps the placement alive until all requests return.
    unsafe { enter(|r| emit(r, actor, selector, overrides, mask, mode)) }
}

pub(crate) unsafe fn emit(
    r: crate::records::Records<'_>,
    actor: Actor,
    selector: u8,
    overrides: *const c_void,
    mask: u16,
    mode: u32,
) {
    let key = actor.key();
    // SAFETY: optional placement data stays live through the synchronous request.
    unsafe {
        impact::emit(r, actor, selector, mask, mode, random::primary, |effect| {
            let code = u32::from(effect.id);
            if effect.wreckage {
                crate::actors::wreckage::CURRENT.impact(key, effect.id);
            }
            fc_request_effect(key, code, overrides, effect.player.into(), 0);
        });
    }
}

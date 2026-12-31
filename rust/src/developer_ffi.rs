//! Replay and pause-menu command boundary. Meter sounds and injury
//! processing can re-enter simulation code and run after releasing Tools.
use crate::{
    actors::Actor,
    actors_ffi::vitals,
    damage::Recipient,
    developer::{Change, Command, Tools},
    exclusive::State,
    records::{Records, enter},
};

static TOOLS: State<Tools> = State::new(Tools::new());

fn tools<T>(f: impl FnOnce(&mut Tools) -> T) -> T {
    TOOLS.try_with(f).expect("nested developer state")
}

fn report_reset(previous: u32) {
    if previous != 0 {
        crate::log!("developer reset flags={}", previous);
    }
}

pub(crate) fn reset() {
    report_reset(tools(Tools::reset));
}

pub(crate) fn update(r: Records<'_>) {
    #[cfg(not(feature = "module-tests"))]
    if crate::lan_ffi::active() {
        return;
    }
    if !tools(|t| t.update(r)) {
        crate::log!("developer unlimited refused missing weapon definition");
    }
}

pub(crate) fn on(command: Command) -> bool {
    tools(|t| t.on(command))
}

pub(crate) fn apply(r: Records<'_>, command: Command) -> bool {
    #[cfg(not(feature = "module-tests"))]
    if crate::lan_ffi::active() || crate::lan_ffi::reserved() {
        return false;
    }
    let Some(change) = tools(|t| t.apply(r, command)) else {
        return false;
    };
    match change {
        Change::Reset(previous) => {
            report_reset(previous);
            return true;
        }
        Change::Health {
            actor,
            previous,
            block,
            amount,
        } => {
            vitals::meter(r, block, amount);
            if actor.effect_group(r).is_some() {
                vitals::injury(r, actor, i32::from(previous));
            }
        }
        Change::Score {
            side,
            before,
            after,
        } => crate::log!(
            "developer points side={} before={} after={}",
            side,
            before,
            after
        ),
        Change::Queued { side, amount } => {
            crate::log!("developer points side={} pending={}", side, amount)
        }
        Change::Boost([gun, heavy, special]) => crate::log!(
            "developer boost gun={} heavy={} special={}",
            gun,
            heavy,
            special
        ),
        Change::Toggle => (),
    }
    crate::log!(
        "developer action={} flags={}",
        command as u32,
        tools(|t| t.flags)
    );
    true
}

pub(crate) fn protected(r: Records<'_>, actor: Actor, target: Recipient) -> bool {
    #[cfg(not(feature = "module-tests"))]
    if crate::lan_ffi::active() {
        return false;
    }
    if !tools(|t| t.protected(r, actor, target)) {
        return false;
    }
    match target {
        Recipient::Player => crate::log!("developer damage player={:x}", actor.key()),
        Recipient::Ordinary => crate::log!(
            "developer damage tank={:x} team={} template={}",
            actor.key(),
            actor.team(r),
            actor.number(r) & 0x7fff
        ),
    }
    true
}

// SAFETY: the session and pause frontend enter on the game thread.
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_dev_reset() {
    reset()
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_dev_update() {
    unsafe { enter(update) }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_dev_on(id: u32) -> i32 {
    Command::from_id(id).is_some_and(on).into()
}
#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_dev_apply(id: u32) -> i32 {
    Command::from_id(id)
        .is_some_and(|action| unsafe { enter(|r| apply(r, action)) })
        .into()
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_dev_boost_counts(counts: *mut [u32; 3]) -> i32 {
    let Some(rounds) = (unsafe { enter(crate::developer::boost_counts) }) else {
        return 0;
    };
    // SAFETY: the developer dialog reserves one counter per weapon group.
    unsafe {
        counts.write(rounds);
    }
    1
}

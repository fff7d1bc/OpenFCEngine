//! The lobby owns a launch until the menu commits it. Temporary progress
//! lasts across PA rematches. Restore it only after the final recording
//! and camera pair have closed, before the next local setup reads rewards.
use super::*;
use crate::{
    frontend_ffi,
    lan::setup::{Draft, Settings},
    mainmenu::layout::PATH,
    maps_ffi::chooser,
    menu, menu_ffi,
    mission::{level::ROLE, phase},
    records::Records,
};

struct Match {
    peer: Option<Peer>,
    returning: Option<(Peer, LobbyReturn)>,
    settings: Settings,
    saved: Option<(Draft, chooser::LocalPicker)>,
    error: Option<Failure>,
}

static PENDING: State<Option<Match>> = State::new(None);

fn edit<T>(f: impl FnOnce(&mut Option<Match>) -> T) -> T {
    PENDING.try_with(f).expect("nested LAN reservation")
}

pub(crate) fn reserve(peer: Peer, settings: Settings) -> Result<()> {
    if !settings.valid() || active() || reserved() {
        return Err(Failure::Invalid);
    }
    crate::log!(
        "lan agreed host={} seat={} map={} kits={:?}",
        u8::from(peer.host),
        peer.pilot,
        settings.map,
        settings.kits
    );
    crate::log!("lan match custom={}", u8::from(settings.custom.is_some()));
    edit(|s| {
        *s = Some(Match {
            peer: Some(peer),
            returning: None,
            settings,
            saved: None,
            error: None,
        })
    });
    Ok(())
}

pub(crate) fn reserved() -> bool {
    edit(|s| s.is_some())
}

pub(super) fn take() -> Option<Peer> {
    edit(|s| s.as_mut()?.peer.take())
}

pub(super) fn park(peer: Peer, route: LobbyReturn) {
    edit(|s| s.as_mut().expect("connected room").returning = Some((peer, route)));
}

fn cancel_pending() {
    if let Some(mut peer) = take()
        && let Ok(cancel) = Item::new(Kind::Cancel, crate::lan::lobby::VISIT, 0, &[])
        && peer.queue.push(cancel).is_ok()
    {
        let mut packet = [0; MAX_PACKET];
        let n = peer.queue.packet(sdl_ffi::ticks(), &mut packet);
        if n > 0 {
            let _ = peer.port.send(&packet[..n]);
        }
    }
}

pub(super) fn settings() -> Option<Settings> {
    edit(|s| s.as_ref().map(|m| m.settings))
}

pub(super) fn stopped(reason: Failure) {
    edit(|s| {
        if let Some(m) = s {
            m.error.get_or_insert(reason);
        }
    })
}

/// A file can disappear after Ready or between rounds. In that case the
/// archive hook will never open a visit to report the failure for us.
pub(crate) fn missing_archive() {
    let reason = Failure::Mismatch(Kind::Setup);
    stopped(reason);
    if active() {
        fail(reason);
    }
}

fn enter(r: Records<'_>, settings: Settings) -> Result<()> {
    // The local catalogue is a lobby snapshot. Pin and recheck the selected
    // content before replacing any local setup. Keep it through rematches.
    let local = chooser::lan_prepare(settings.custom).ok_or(Failure::Mismatch(Kind::Setup))?;
    let saved = match frontend_ffi::setup(|s| Draft::enter(r, s, settings)) {
        Ok(draft) => draft,
        Err(reason) => {
            local.restore();
            return Err(reason);
        }
    };
    edit(|s| s.as_mut().unwrap().saved = Some((saved, local)));
    crate::developer_ffi::reset();
    input_ffi::reset_shortcuts();
    r.set_u32(ROLE, u32::MAX);
    menu_ffi::restore(r);
    r.set_u32(menu::ACTION, phase::PLAY);
    Ok(())
}

pub(crate) fn action(r: Records<'_>, next: impl FnOnce() -> u32) -> u32 {
    let Some(settings) = settings() else {
        return next();
    };
    let result = enter(r, settings).map(|()| next());
    if let Ok(phase::PLAY) = result
        && r.u8(PATH) != 0
    {
        return phase::PLAY;
    }
    // A missing archive or a refused start never reaches the visit loop.
    stopped(result.err().unwrap_or(Failure::Mismatch(Kind::Setup)));
    let reason = restore(r);
    menu_ffi::restore(r);
    menu_ffi::redraw(r);
    report(reason);
    if input_ffi::closing() || result == Ok(phase::LEAVE) {
        phase::LEAVE
    } else {
        0
    }
}

/// Window close owns its recording boundary. Returning to the menu here
/// would replace it, particularly if the window closed on a paused frame.
pub(crate) fn shutdown() {
    cancel_pending();
    cancel();
    change(|s| *s = None);
    edit(|s| *s = None);
}

#[derive(Default)]
pub(crate) struct Return {
    issue: Option<Failure>,
    lobby: Option<lobby::Lobby>,
}

pub(crate) fn restore(r: Records<'_>) -> Return {
    if !reserved() {
        return Return::default();
    }
    cancel_pending();
    // Keep the reservation until the round can park its peer or report
    // failure. A missing rematch archive leaves a link but no visit to close.
    lifecycle::menu();
    if active() {
        cancel();
        change(|s| *s = None);
    }
    let prior = edit(Option::take).expect("reserved LAN match");
    if let Some((saved, local)) = prior.saved {
        local.restore();
        menu_ffi::discard_loading_card(r);
        frontend_ffi::setup(|s| saved.restore(r, s));
        crate::developer_ffi::reset();
        input_ffi::reset_shortcuts();
        input_ffi::clear_keys();
        r.set_u8(PATH, 0);
        r.set_u32(ROLE, u32::MAX);
        r.set_u32(menu::ACTION, 0);
        crate::log!("lan restored local setup");
    }
    Return {
        issue: prior.error,
        lobby: prior
            .returning
            .and_then(|(p, route)| p.port.resume(p.queue, route)),
    }
}

pub(crate) fn report(result: Return) {
    if input_ffi::closing() {
        return;
    }
    if let Some(room) = result.lobby {
        // A lost guest still ends the tape as a failure. The host can
        // show the reason in the lobby without blocking a new invitation.
        frontend_ffi::network::resume(room, result.issue);
    } else if let Some(e) = result.issue
        && e != Failure::Cancelled
    {
        frontend_ffi::notice(c"NETWORK PLAY", e.message());
    }
}

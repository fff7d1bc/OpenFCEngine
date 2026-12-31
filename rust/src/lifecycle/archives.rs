//! One archive owns a visit, including failed loads and retries. The
//! campaign can hand the same world from Lax1 to Lax2 without a menu.
use super::{
    PROGRESS, SESSION, actors, change, flow, frontend, phase, progress, state, tape, timing,
    viewer, wide, world,
};
use crate::{
    app, camera_ffi, developer_ffi,
    frontend::controls::Keyboard,
    game_files_ffi,
    input::scan::Scan,
    input_ffi::pad,
    lan::results::RoundEnd,
    maps_ffi::chooser,
    mission::assault,
    mixer_ffi,
    render_ffi::presentation as scene,
    report_ffi as reports,
    session::visits::{self, End},
    stdio::Text,
};
use core::{
    ffi::CStr,
    fmt::{self, Write},
};

unsafe extern "C" {
    fn fc_process_snapshot();
}

pub(super) fn audio(point: &'static CStr) {
    if !app::tracing() {
        return;
    }
    let s = state();
    // SAFETY: the name is static. No access to session state is held.
    unsafe {
        mixer_ffi::fc_audio_mark(point.as_ptr(), s.updates, s.visit.id);
    }
}

fn snapshot(point: &'static CStr) {
    if !app::tracing() {
        return;
    }
    audio(point);
    crate::console::fragment(format_args!(
        "resources visit={} point={} files={} ",
        state().visit.id,
        point.to_str().unwrap(),
        game_files_ffi::open_count()
    ));
    mixer_ffi::fc_audio_snapshot();
    // SAFETY: the platform reports its own resource counters.
    unsafe {
        fc_process_snapshot();
    }
}

pub(super) fn close(end: End) -> RoundEnd {
    let now = state();
    let v = now.visit;
    let Some(archive) = v.archive else {
        return RoundEnd::Local;
    };
    let reason = end.reason();
    let totals = timing::end_visit(v.id);
    scene::diagnostics::fc_scene_report(v.id);
    crate::log!(
        "visit-end id={} archive={} reason={} phase={} updates={} frames={} worst_us={}",
        v.id,
        archive.to_str().unwrap(),
        reason.to_str().unwrap(),
        v.phase,
        v.update_count(now.updates),
        totals.submitted,
        totals.slowest
    );
    // Keep the last frame for a viewer until it has acknowledged the end.
    if !viewer::watching() {
        scene::fc_scene_clear();
    }
    reports::finish();
    // Closing a linked recording can read the next header and install its
    // camera choices. Discard only the visit that just finished.
    let temporary = world(|r| camera_ffi::preferences(|p| visits::close_pilots(r, p)));
    let closed = crate::lan_ffi::close(end);
    // Archive admission can fail before the recorder opens. Only the
    // window-close path has its own validated recording boundary.
    if matches!(closed, RoundEnd::Failed(_))
        && reason != c"window-close"
        && super::capture::is_open()
    {
        crate::capture_ffi::fc_capture_fail();
    }
    tape::close(reason, v.outcome == Some(c"success"));
    world(assault::clear);
    if !temporary && !tape::replaying() {
        frontend::preferences::flush_camera();
    }
    if viewer::watching() {
        scene::fc_scene_clear();
    }
    if end != End::Retry {
        chooser::fc_custom_release();
    }
    developer_ffi::fc_dev_reset();
    change(|s| s.visit.close());
    closed
}

pub(crate) fn archive(name: &'static CStr) {
    if state().visit.archive == Some(name) {
        return;
    }
    close(End::Finish(c"change"));
    // A standalone Lax1 viewer stops on the transfer. Don't open Lax2.
    if viewer::watching() && tape::finished() {
        return;
    }
    let id = change(|s| {
        s.visit.open(name);
        s.visit.id
    });
    let archive = name.to_str().expect("canonical archive");
    let mut sha = [0; 65];
    // SAFETY: name is a static archive name. The picker returns the pinned
    // file's digest, valid until the map is released. Copy before any UI.
    let pinned = unsafe { chooser::fc_custom_digest(name.as_ptr()) };
    let custom = !pinned.is_null();
    if custom {
        // SAFETY: a selected map owns a 64-digit, nul-terminated digest.
        sha = unsafe { pinned.cast::<[u8; 65]>().read() };
    } else {
        let mut path = [0; 64];
        write!(Text(&mut path), "missions/{archive}").expect("short archive name");
        if !crate::stock_ffi::launch::identity(CStr::from_bytes_until_nul(&path).unwrap(), &mut sha)
        {
            sha[..8].copy_from_slice(b"unknown\0");
        }
    }
    let digest = CStr::from_bytes_until_nul(&sha).unwrap();
    let text = digest.to_str().unwrap();
    let assisted = frontend::fc_assisted_progress() != 0;
    let setup = visits::PilotSetup::default();
    let setup = if tape::replaying() {
        setup
    } else {
        crate::lan_ffi::archive(archive, text, custom || assisted).unwrap_or(setup)
    };
    world(|r| camera_ffi::preferences(|p| setup.apply(r, p)));
    tape::open(archive, sha, id, app::identity(), app::probe(), assisted);
    if !tape::replaying() {
        reports::visit(id, name, digest);
    }
    // A legacy untagged replay can select a custom map by digest. Preserve
    // its original header, and report the actual source here.
    let suffix = if custom { " custom=1" } else { "" };
    crate::log!(
        "visit-open id={id} archive={archive} sha256={text} ms={}{suffix}",
        app::elapsed()
    );
}

struct Hex<'a>(&'a [u8]);
impl fmt::Display for Hex<'_> {
    fn fmt(&self, out: &mut fmt::Formatter<'_>) -> fmt::Result {
        for b in self.0 {
            write!(out, "{b:02x}")?;
        }
        Ok(())
    }
}

pub(super) fn update(at: u32) -> bool {
    let current = super::phase();
    if !change(|s| s.visit.update(current, at)) {
        return false;
    }
    let id = state().visit.id;
    let (entity, difficulty) = world(|r| (r.player_key(0), r.u32(r.u32(SESSION) + phase::LEVEL)));
    scene::fc_scene_prepare_textures();
    world(|r| frontend::visit(r, difficulty));
    if !tape::replaying() {
        // The archive may open before the final number of players is known.
        let split = world(|r| r.u8(PROGRESS + progress::PLAYERS as u32) == 2);
        pad::reserve_f8(world(|r| Keyboard::read(r, split).reserved()));
        if pad::report_key() == Scan::F9 {
            crate::log!(
                "keyboard report=F9 players={} reason=F8-in-play",
                1 + u32::from(split)
            );
        }
    }
    world(|r| {
        let save: progress::Progress = core::array::from_fn(|i| r.u8(PROGRESS + i as u32));
        let player = actors::Actor::at(entity);
        let actor = player.map_or(0, |a| a.number(r) & 0x7fff);
        crate::log!(
            "visit-live id={id} tick={at} mode={} pa={} cw={} difficulty={difficulty} player={entity:x} actor={actor} state={}",
            save[progress::MODE],
            save[progress::PA],
            save[progress::MISSION],
            Hex(&save)
        );
        if let Some(a) = player
            && a.class(r) == actors::class::PLAYER
        {
            let block = r.u32(a.key() + actors::pilots::BLOCK);
            if block != 0 {
                let weapons = block + actors::pilots::WEAPON_IDS;
                crate::log!(
                    "equipment visit={id} player=0 ids={},{},{}",
                    r.u8(weapons),
                    r.u8(weapons + 1),
                    r.u8(weapons + 2)
                );
            }
        }
    });
    snapshot(c"live");
    true
}

pub(super) fn mode() -> u8 {
    world(|r| r.u8(PROGRESS + progress::MODE as u32))
}

pub(crate) fn scoreboard() {
    if wide::running() || mode() != 0 {
        return;
    }
    world(|r| {
        let session = r.u32(SESSION);
        if session != 0 {
            let current = r.u32(phase::PHASE);
            change(|s| {
                s.visit.scoreboard(
                    current,
                    r.u32(session + phase::RESULT_A),
                    r.u32(session + phase::RESULT_B),
                )
            });
        }
    });
}

pub(crate) fn result() {
    if wide::running() {
        return;
    }
    frontend::slots::fc_custom_result();
    let v = state().visit;
    if !v.active() {
        return;
    }
    let Some((raw, status)) = world(flow::status) else {
        return;
    };
    let label = change(|s| s.visit.result(status));
    crate::log!(
        "visit-result id={} phase={} raw={raw} outcome={}",
        v.id,
        v.phase,
        label.to_str().unwrap()
    );
    if status == flow::Status::Retry {
        let closed = close(End::Retry);
        if !closed.allows_retry() || !tape::retry(mode().into(), v.phase) {
            world(|r| r.set_u8(crate::mainmenu::layout::PATH, 0));
        }
    }
}

pub(crate) fn cancel_launch(r: crate::records::Records<'_>) {
    // A finished replay can still need the result picture to locate Quit.
    if wide::running() || tape::replaying() {
        return;
    }
    match state().visit.at_setup() {
        visits::Setup::Played => return, // menu() closes the live result after setup is restored.
        visits::Setup::FailedLoad => {
            close(End::Finish(c"load-failed"));
        }
        visits::Setup::NoVisit => {
            // The archive never opened. There is no visit to close, but
            // a direct retry can already have a snapshot and a pinned map.
            tape::discard_pending();
            if chooser::fc_custom_active() != 0 {
                chooser::fc_custom_release();
            }
        }
    }
    crate::menu_ffi::discard_loading_card(r);
}

pub(crate) fn menu() {
    if wide::running() {
        return;
    }
    if let Some(reason) = state().visit.menu_reason() {
        close(End::Finish(reason));
        snapshot(c"menu");
    }
    world(frontend::preferences::return_to_menu);
}

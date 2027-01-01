//! Run one visit on the game thread. The front end owns event pumping,
//! display changes and replay observations, including the clock override.
use super::{begin, release};
use crate::{
    actors::{self, Actor, DELTA, PLAYER_COUNT, SCHEDULER},
    actors_ffi::{self, Host},
    camera,
    catalogue::channels,
    catalogue_ffi::{delivery::drain, reject},
    clock_ffi::Timeline,
    effects_ffi,
    mission::flow::{self, Status, frame},
    mission::phase::{BOARD, FROZEN, LEAVE, OUTRO, PAUSE, PAUSED, PHASE, PLAY},
    records::Records,
    scripts_ffi, weapons_ffi,
};

use crate::mission::level::ROLE;

fn load(r: Records<'_>) -> bool {
    frame::loading(r);
    crate::input_ffi::window::process(r);
    while r.u32(PHASE) != PLAY {
        #[cfg(not(feature = "module-tests"))]
        if crate::lan_ffi::failed() {
            reject(r);
            return false;
        }
        crate::menu_ffi::progress(r, flow::pixels(crate::stream_ffi::progress()));
        if !drain(r) {
            return false;
        }
    }
    crate::mission::assault::prepare(r);
    #[cfg(not(feature = "module-tests"))]
    if r.u32(PLAYER_COUNT) != 2 {
        let playback = crate::lifecycle::current().playback;
        if let Some(body) = crate::camera_ffi::preferences(|p| {
            crate::session::visits::loaded_pilots(r, p, playback)
        }) {
            camera::restore_opening(r, &mut crate::camera_ffi::Host(r), body);
        }
    }
    crate::render_ffi::display::clear_back(r, 0);
    crate::hud::radio::update(r, &crate::render_ffi::Display, false);
    crate::render_ffi::display::clear_back(r, 0);
    crate::sound::enable(1);
    for slot in 0..2 {
        let Some(actor) = Actor::at(r.player_key(slot)) else {
            continue;
        };
        if let Err(missing) = weapons_ffi::load_ammo(r, actor) {
            crate::log!(
                "Cannot load player {} weapon {} (missing definition)",
                u32::from(missing.side) + 1,
                missing.id
            );
            reject(r);
            return false;
        }
    }
    if r.u32(camera::GUIDE) != 0 {
        camera::frame_players(r);
    }
    Status::Defeat.publish(r);
    true
}

/// Speech may still be playing after the loader has left the outro.
fn finish_outro(r: Records<'_>, time: &mut Timeline) -> bool {
    r.set_u32(PHASE, OUTRO);
    while r.u32(PHASE) == OUTRO || crate::sound::speech_active() != 0 {
        time.outro_tick(r);
        crate::render_ffi::display::present(r, true, 0);
        if !drain(r) {
            return false;
        }
    }
    true
}

fn local_sample(r: Records<'_>, time: &mut Timeline) {
    time.measure(r);
    let visit = crate::input_ffi::sample_players(r);
    crate::input_ffi::session::collect(r, visit);
}

fn start_tick(r: Records<'_>, time: &mut Timeline) {
    frame::next(r);
    actors::wreckage::CURRENT.clear();
    crate::input_ffi::window::process(r);
    // Replay timing must be active before the first clock sample.
    crate::lifecycle::tick();
    #[cfg(feature = "module-tests")]
    local_sample(r, time);
    #[cfg(not(feature = "module-tests"))]
    if crate::lan_ffi::active() {
        crate::lan_ffi::step(r, time);
        if crate::lan_ffi::failed() {
            return;
        }
    } else {
        local_sample(r, time);
    }
    time.publish(
        r,
        || crate::input_ffi::session::publish(r),
        |elapsed| SCHEDULER.with(|s| s.retries.advance(r, elapsed)),
        |elapsed| channels::tick_materials(r, elapsed),
        |elapsed| channels::tick_surfaces(r, elapsed),
    );
    actors::active::palette(r);
}

fn shortcut(r: Records<'_>, player: u32) {
    use crate::input_ffi::shortcut as poll;
    #[cfg(not(feature = "module-tests"))]
    use crate::replay_ffi::reader::visit as tape;

    let role = r.u32(ROLE) as i32;
    #[cfg(feature = "module-tests")]
    let command = flow::Shortcut::sample(role, false, false, poll, || None);
    #[cfg(not(feature = "module-tests"))]
    let command = flow::Shortcut::sample(
        role,
        crate::lan_ffi::active() || crate::lan_ffi::reserved(),
        tape::replaying(),
        poll,
        || tape::shortcut(player),
    );
    let Some(command) = command else { return };
    flow::shortcut(
        r,
        player,
        command,
        |digits| {
            let accepted = scripts_ffi::apply(r, digits, player);
            #[cfg(not(feature = "module-tests"))]
            if accepted {
                crate::observation_ffi::events::shortcut(player, digits);
            }
            accepted
        },
        |event, actor| crate::sound::event(event, actor),
    );
}

fn update_audio_and_shortcuts(r: Records<'_>) {
    // Either view can renew a prop's sound. Age the shared slots only
    // once, after both views have had their turn.
    actors::props::age_voices(r, &Host, r.u32(DELTA));
    let listeners = flow::update_listeners(r, crate::sound::listener, |slot| shortcut(r, slot));
    crate::sound::tick(listeners);
}

fn pause_menu(r: Records<'_>, time: &mut Timeline) {
    if r.u32(PLAYER_COUNT) == 1 {
        crate::hud::radio::update(r, &crate::render_ffi::Display, true);
    }
    if !flow::wants_pause(r) {
        return;
    }
    // Interrupt the current stream before snapshotting its phase.
    crate::stream_ffi::interrupt(r);
    let previous = r.u32(PHASE);
    r.set_u32(PHASE, PAUSE);
    r.set_u32(PAUSED, 1);
    crate::sound::enable(0);
    #[cfg(not(feature = "module-tests"))]
    crate::lan_ffi::prepare_pause(r);
    if r.u8(FROZEN) == 0 {
        time.pause();
    }
    let quit = crate::lifecycle::pause();
    #[cfg(not(feature = "module-tests"))]
    if crate::lan_ffi::failed() {
        r.set_u32(PHASE, LEAVE);
        return;
    }
    if !quit {
        crate::hud::font::select_mode(r);
    }
    time.resume_menu(r);
    #[cfg(not(feature = "module-tests"))]
    if crate::lan_ffi::failed() {
        r.set_u32(PHASE, LEAVE);
        return;
    }
    if flow::resume(r, previous, quit) {
        crate::sound::enable(1);
        r.set_u32(PAUSED, 0);
    }
}

fn play(r: Records<'_>, time: &mut Timeline) {
    use crate::render::software::submit::{self, CAMERA_INDEX};
    time.start(r);
    #[cfg(not(feature = "module-tests"))]
    if !crate::lan_ffi::ready(r) {
        r.set_u32(PHASE, LEAVE);
        return;
    }
    let mut result_input = crate::hud::results::AgreedInput::default();
    while matches!(r.u32(PHASE), PLAY | BOARD | PAUSE) {
        start_tick(r, time);
        #[cfg(not(feature = "module-tests"))]
        if crate::lan_ffi::failed() {
            r.set_u32(PHASE, LEAVE);
            break;
        }
        actors_ffi::tick::advance(r, &Host, time);
        update_audio_and_shortcuts(r);
        if r.u32(PHASE) == BOARD {
            r.set_u32(CAMERA_INDEX, r.u32(ROLE) & 15);
            crate::render_ffi::hud::board(r, &mut result_input);
            submit::packets(r, &crate::render_ffi::software::Surface, true);
        }
        pause_menu(r, time);
        if matches!(r.u32(PHASE), PLAY | BOARD) {
            flow::advance_countdown(
                r,
                || crate::stream_ffi::service(r),
                |actor| crate::sound::sound_loop(39, actor.key()),
            );
            // A rejected resource changes phase. Still present this frame.
            drain(r);
            crate::render_ffi::display::present(r, false, 0);
        }
        #[cfg(not(feature = "module-tests"))]
        {
            crate::lan_ffi::pass(r);
            if crate::lan_ffi::failed() {
                r.set_u32(PHASE, LEAVE);
                break;
            }
        }
    }
}

pub(crate) fn visit(r: Records<'_>, archive: u32) {
    // The front end retains the archive name throughout the visit.
    crate::lifecycle::start();
    flow::reset(r);
    if !crate::game_files_ffi::exists(r, archive) {
        #[cfg(not(feature = "module-tests"))]
        if crate::lan_ffi::reserved() {
            crate::lan_ffi::visit::missing_archive();
            r.set_u32(PHASE, LEAVE);
            Status::Leave.publish(r);
        }
        return;
    }
    #[cfg(not(feature = "module-tests"))]
    if !crate::lan_ffi::begin(r) {
        r.set_u32(PHASE, LEAVE);
        Status::Leave.publish(r);
        return;
    }
    #[cfg(not(feature = "module-tests"))]
    crate::lifecycle::confirm_launch();
    let mut time = begin(r, archive);
    if load(r) {
        effects_ffi::world(r).drain();
        if crate::menu_ffi::close(r) {
            crate::hud::font::select_mode(r);
            play(r, &mut time);
            crate::input_ffi::with(|d| d.results = None);
        } else {
            r.set_u32(PHASE, LEAVE);
        }
    }
    // Record the exit phase before the outro can replace it.
    crate::lifecycle::track_phase();
    flow::result(r, || finish_outro(r, &mut time)).publish(r);
    #[cfg(not(feature = "module-tests"))]
    crate::lan_ffi::finish(r);
    release(r);
}

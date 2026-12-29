//! Live recording events and optional trace output follow the same world.
//! Remember a player only after observing that update, including on respawn.
use super::emit;
use crate::{
    actors::{self, Actor, class},
    exclusive::State,
    mission::phase::PHASE,
    observation::contacts::{self, Contacts},
    records::{self, Records},
    regions, sdl_ffi,
};

struct Journal {
    tracing: bool,
    updates: u32,
    origin: u32,
    capture: Option<u32>,
    pads: bool,
    player: u32,
    contacts: Contacts,
}

static JOURNAL: State<Journal> = State::new(Journal {
    tracing: false,
    updates: 0,
    origin: 0,
    capture: None,
    pads: false,
    player: 0,
    contacts: Contacts::NEW,
});

fn with<T>(f: impl FnOnce(&mut Journal) -> T) -> T {
    JOURNAL.try_with(f).expect("nested recording event")
}

#[cfg(not(feature = "module-tests"))]
fn auxiliary() -> bool {
    crate::render_ffi::wide::running()
}
#[cfg(feature = "module-tests")]
fn auxiliary() -> bool {
    unsafe extern "C" {
        fn fc_wide_running() -> i32;
    }
    // SAFETY: this reads the current pass without rendering or pumping events.
    unsafe { fc_wide_running() != 0 }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_record_events(tick: u32, writing: i32, pads: i32) {
    with(|log| {
        log.capture = (writing != 0).then_some(tick);
        log.pads = pads != 0;
        if tick == 0 {
            log.player = 0;
        }
    });
}

pub(super) fn player(key: u32) {
    with(|log| log.player = key)
}

// Candidate testing only runs in the world's contact pass. A script entry
// can also occur while projecting the extra columns, so check that boundary
// on a match before consuming the candidate.
pub(crate) fn encounter(r: Records<'_>, region: u32, actor: Actor) {
    with(|log| {
        if log.tracing || log.capture.is_some() {
            log.contacts.encounter(r, region, actor)
        }
    });
}

pub(crate) fn script(r: Records<'_>, program: u32, actor: u32) {
    if !with(|j| j.contacts.watching(program)) || auxiliary() {
        return;
    }
    let (candidate, trace, tick, player) = with(|j| {
        (
            j.contacts.confirm(program),
            j.tracing.then_some(j.updates),
            j.capture,
            j.player,
        )
    });
    let Some(c) = candidate else { return };
    let id = r.u16(c.region + regions::ID);
    if let Some(tick) = tick
        && c.actor.key() == player
    {
        emit(
            b'E',
            format_args!("tick={tick} kind=contact id={id} actor={actor}"),
        );
    }
    if let Some(update) = trace {
        crate::log!(
            "contact {update} region={id} actor={actor} script={program:x} entity={:x}",
            c.actor.key()
        );
    }
}

fn pad_capture() -> Option<(u32, u32)> {
    let pair = with(|j| j.capture.filter(|_| j.pads).map(|tick| (tick, j.player)))?;
    (!auxiliary()).then_some(pair)
}

pub(crate) fn pad(r: Records<'_>, device: u32, entrant: u32) {
    if let Some((tick, player)) = pad_capture()
        && let Some((id, actor)) = contacts::pad(r, player, device, entrant)
    {
        emit(
            b'E',
            format_args!("tick={tick} kind=contact id={id} actor={actor} path=pad"),
        );
    }
}

pub(crate) fn signal(number: u32, message: u32, value: u32) {
    if message == 122
        && value == 1
        && let Some((tick, _)) = pad_capture()
    {
        emit(
            b'E',
            format_args!("tick={tick} kind=signal id={number} stage=request"),
        );
    }
}

pub(crate) fn queued(r: Records<'_>, target: u32) {
    if let Some((tick, _)) = pad_capture()
        && let Some(actor) = Actor::at(target)
    {
        for _ in 0..contacts::insertions(r, actor) {
            emit(
                b'E',
                format_args!(
                    "tick={tick} kind=signal id={} stage=queued",
                    contacts::number(r, actor)
                ),
            );
        }
    }
}

fn actor(r: Records<'_>, role: &str, key: u32, update: u32, origin: u32) {
    let Some(a) = Actor::at(key) else { return };
    let ms = (sdl_ffi::ticks() as u32).wrapping_sub(origin);
    let at = |off| r.u32(key + off) as i32;
    crate::log!(
        "actor {update} {ms} {role} {key:x} {} {} {} {} {} {} {} {} {}",
        a.id(r),
        contacts::number(r, a),
        a.class(r),
        r.u8(key + 24),
        a.health(r),
        at(80),
        at(88),
        at(160),
        at(168)
    );
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_trace_world(update: u32, loaded: i32) {
    let first = loaded != 0 || update == 1;
    let origin = with(|j| {
        if first {
            j.contacts = Contacts::NEW;
            j.origin = sdl_ffi::ticks() as u32;
        }
        j.updates = update;
        j.tracing = true;
        j.origin
    });
    if !first && update % 4 != 1 {
        return;
    }
    // SAFETY: the desktop diagnostic samples the active world after input.
    unsafe {
        records::enter(|r| {
            let session = r.u32(actors::SESSION);
            if first {
                crate::log!(
                    "level mode={} pa={} cw={} difficulty={}",
                    r.u8(0x511e03),
                    r.u8(0x511e00),
                    r.u8(0x511e01),
                    r.u32(session + 76)
                );
            }
            actor(r, "player", r.player_key(0), update, origin);
            // Historical labels for script words 16 and 25. For the actual
            // result use visit-result. Hollywood Keys uses word 25 for speech.
            let users = r.u32(0x511e48);
            let read = |address| r.u32(address) as i32;
            crate::log!(
                "session {update} phase={} mode={} funds={} ground={} air={} request={} win={} loss={} countdown={}",
                read(PHASE),
                read(session + 92),
                read(session + 100),
                read(session + 108),
                read(session + 112),
                read(users + 44),
                read(users + 64),
                read(users + 100),
                read(crate::mission::phase::COUNTDOWN)
            );
        })
    }
}

pub(crate) fn animated(r: Records<'_>, key: u32) {
    if let Some((update, origin)) =
        with(|j| (j.tracing && j.updates % 4 == 1).then_some((j.updates, j.origin)))
        && key != 0
        && r.u8(key + 22) == class::ANIMATED
        && !auxiliary()
    {
        actor(r, "unit", key, update, origin);
    }
}

pub(crate) fn marker(r: Records<'_>, key: u32) {
    let Some(a) = Actor::at(key) else { return };
    if !with(|j| j.tracing) || auxiliary() {
        return;
    }
    let flags = r.u32(key + 164);
    let [a0, b, c, d] = r.u32(key + 12).to_le_bytes();
    if let Some(update) = with(|j| j.contacts.marker(flags, a0 != 0).then_some(j.updates)) {
        crate::log!(
            "marker {update} id={} flags={flags} queue={a0:02x},{b:02x},{c:02x},{d:02x}",
            contacts::number(r, a)
        );
    }
}

// The event journal already knows the published tick. Never borrow the
// tape from an assist which might itself be executing inside a tape read.
pub(crate) fn bookmark() {
    if let Some(tick) = with(|j| j.capture) {
        crate::log!("recording bookmark tick={tick}");
        crate::capture_ffi::push(b'E', format_args!("tick={tick} kind=mark"));
    }
}

/// Notes stay on this player's tape, including during a shared pause.
pub(crate) fn note(text: [u8; crate::replay::NOTE + 1]) {
    if let Some(tick) = with(|j| j.capture) {
        let mark = crate::replay::Mark {
            tick,
            elapsed: 0,
            text,
        };
        crate::log!("recording note tick={tick}");
        crate::capture_ffi::push(b'E', format_args!("{}", crate::replay::output::Note(&mark)));
    }
}

pub(crate) fn assist(id: u32) -> bool {
    if crate::developer_ffi::fc_dev_apply(id) == 0 {
        return false;
    }
    if let Some(tick) = with(|j| j.capture) {
        crate::capture_ffi::push(b'A', format_args!("tick={tick} action={id}"));
    }
    true
}

#[cfg(not(feature = "module-tests"))]
pub(crate) fn shortcut(player: u32, digits: u32) {
    if let Some(tick) = with(|j| j.capture) {
        crate::capture_ffi::push(
            b'K',
            format_args!("tick={tick} player={player} code={digits:08x}"),
        );
    }
}

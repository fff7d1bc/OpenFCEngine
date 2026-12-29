//! Restore clocks before binding keys. Publish both action words together
//! after handling Escape, even on a tactical-map sample without a world step.
use super::super::{command, fc_choose_seed, fc_map_time, fc_publish_commands, sample};
use super::{Tape, capture, fatal, viewer, with, world};
use crate::{
    actors::{CLOCK, DELTA, SESSION},
    input::keyboard::BUTTONS,
    mission::flow::frame::REAL_CLOCK,
    observation_ffi,
    replay::v1::Input,
};
use core::ptr;

impl Tape {
    pub(super) fn next_command(&mut self, kind: u8) {
        // SAFETY: this is the current visit on the game thread. Drift and
        // assists use a separate event journal and cannot move the reader.
        if let Err(failure) = unsafe { command(&mut self.reader, kind) } {
            failure.report(self.inputs.tick);
            fatal(c"replay command mismatch");
        }
    }
}

pub(crate) fn seed(live: u32) -> u32 {
    with(|v| {
        if v.inputs.pending == 0 && !v.running() {
            return live;
        }
        let replay = v.replay();
        if replay {
            v.next_command(b'S');
        }
        fc_choose_seed(
            &mut v.inputs,
            live,
            &v.reader.cursor,
            replay,
            capture::fc_capture_active(),
        )
    })
}

pub(crate) fn timed() {
    with(|v| v.inputs.timed = v.running().into());
}

pub(crate) fn timed_replay() -> bool {
    with(|v| v.replay() && v.inputs.timed != 0)
}

/// Consume only the command at this listener. Release the visit before
/// applying the effect, which may call back into the engine.
pub(crate) fn shortcut(player: u32) -> Option<u32> {
    with(|v| {
        if !v.reader.shortcuts.due(v.inputs.tick, player) {
            return None;
        }
        v.next_command(b'K');
        Some(
            v.reader
                .cursor
                .shortcut(player)
                .unwrap_or_else(|| fatal(c"invalid replay shortcut")),
        )
    })
}

pub(crate) fn command_input() {
    let source = with(|v| {
        v.inputs.timed = 0;
        // SAFETY: no stream or input reference survives delivery of a row.
        // The archive loader completes independently of the visit cursor.
        match unsafe {
            sample(
                &mut v.reader,
                &mut v.inputs,
                capture::fc_capture_active(),
                v.evidence.pads,
            )
        } {
            Ok(false) => None,
            Ok(true) => Some(v.reader.cursor.sample),
            Err(failure) => {
                failure.report(v.inputs.tick);
                fatal(c"bad replay sample");
            }
        }
    });
    if let Some(s) = source {
        if viewer::watching() {
            viewer::fc_watch_step(s.tick, s.delta);
        }
        world(|r| {
            r.set_u32(CLOCK, s.clock);
            r.set_u32(REAL_CLOCK, s.other);
            r.set_u32(DELTA, s.delta);
        });
    }
}

pub(crate) fn publish() {
    with(|v| {
        if v.inputs.publishing == 0 {
            return;
        }
        world(|r| {
            let mut input = Input {
                tick: v.inputs.tick,
                clock: r.u32(CLOCK),
                delta: r.u32(DELTA),
                actions: [r.u32(BUTTONS), r.u32(BUTTONS + 4)],
                other: r.u32(REAL_CLOCK),
            };
            if fc_publish_commands(&v.reader, &mut v.inputs, &mut input) {
                r.set_u32(BUTTONS, input.actions[0]);
                r.set_u32(BUTTONS + 4, input.actions[1]);
            }
        });
    });
}

pub(crate) fn map_clock(live: u32) -> u32 {
    with(|v| {
        if !v.running() || v.inputs.tick == 0 {
            return live;
        }
        if v.replay() {
            v.next_command(if v.reader.record.map_clocks == 0 {
                b'L'
            } else {
                b'R'
            });
        }
        fc_map_time(&v.reader, &v.inputs, live)
    })
}

pub(crate) fn observe() {
    with(|v| {
        if !v.running() || world(|r| r.u32(SESSION) == 0) {
            return;
        }
        let replay = v.replay();
        if replay {
            v.reader.observed += 1;
        }
        let writing = capture::fc_capture_active();
        if !writing && !viewer::watching() {
            return;
        }
        let e = &mut v.evidence;
        let flags = e.spawns as u32 | (e.debris as u32) << 1 | (replay as u32) << 2;
        let sink = if writing {
            ptr::null_mut()
        } else {
            ptr::from_mut(&mut v.reader.cursor.live)
        };
        // SAFETY: the observer finishes copying its evidence before returning.
        e.last_id =
            unsafe { observation_ffi::fc_observe_recording(v.inputs.tick, flags, e.last_id, sink) };
    });
}

/// Caller supplies a readable 640 x 480 RGB565 frame for this submission.
/// The returned tick identifies the frame for optional diagnostic captures.
pub(crate) unsafe fn picture(pixels: *const u8, elapsed: u32) -> Option<u32> {
    let tick = with(|v| {
        let tick = v.inputs.tick;
        if tick == 0 || tick == v.evidence.visual {
            return None;
        }
        v.evidence.visual = tick;
        Some(tick)
    })?;
    // SAFETY: the frame is borrowed synchronously for its checksum.
    unsafe {
        observation_ffi::fc_record_picture(pixels.cast(), tick, elapsed);
    }
    Some(tick)
}

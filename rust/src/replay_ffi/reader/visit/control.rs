//! Menu playback, viewer ownership and the pause boundary. A viewer can
//! stop at any point. Automatic comparisons must reach the recorded close.
use super::{
    Boundary, CStr, CString, Post, Reader, Tape, camera_ffi, capture, chooser, fatal, push,
    sdl_ffi, viewer, with,
};
use crate::{input_ffi, mainmenu::driver::Progress, mainmenu_ffi, observation::start::CameraPair};

pub(crate) enum Source<'a> {
    Compare {
        first: &'a CStr,
        next: Option<&'a CStr>,
    },
    Viewer(&'a CStr),
}

impl Reader {
    pub(crate) fn read_path(&mut self, path: &CStr) -> bool {
        // SAFETY: take_stream consumes the returned handle on success or
        // failure. It also checks for null before reading from the file.
        unsafe {
            self.take_stream(
                super::super::chain::fopen(path.as_ptr(), c"rb".as_ptr()),
                None,
            )
        }
    }
}

pub(crate) fn attach(source: Source<'_>) -> bool {
    let mut visit = Tape::new();
    let reader = &mut visit.reader;
    let watch = match source {
        Source::Compare { first, next } => {
            if !reader.read_path(first) {
                crate::log!("invalid or incomplete replay");
                return false;
            }
            visit.next = next.map(CString::from);
            false
        }
        Source::Viewer(token) => {
            // SAFETY: the incoming mapping transfers a file for the child.
            // No viewer commands can run while the index is being built.
            let ok = unsafe {
                let file = viewer::fc_watch_open(token.as_ptr());
                !file.is_null() && viewer::load_index(|index| reader.take_stream(file, Some(index)))
            };
            if !ok {
                crate::log!("replay viewing unavailable");
                viewer::fc_watch_finish(0);
                return false;
            }
            true
        }
    };
    let record = &reader.record;
    let archive = record.archive.as_ptr().cast();
    let sha = record.sha.as_ptr().cast();
    let tagged = i32::from(record.custom);
    // LAX2 inherits its running world from the first airport visit. It
    // can't initialize from a standalone recording.
    let linked = super::super::chain::text(&record.archive).eq_ignore_ascii_case("Lax2");
    // SAFETY: these names are bounded and terminated by the file parser.
    // The setup menu copies the selected custom file and its digest.
    let ok = !linked
        && unsafe {
            (!watch || viewer::fc_watch_validate(archive, sha, tagged, &record.progress) != 0)
                && chooser::fc_custom_replay(archive, sha, tagged, viewer::fc_watch_custom_bytes())
                    != 0
        };
    if !ok {
        if linked {
            crate::log!("LAX Part 2 requires playback from Part 1");
        }
        reader.close_file();
        if watch {
            crate::log!("replay viewing unavailable");
            viewer::fc_watch_finish(0);
        }
        return false;
    }
    with(|v| {
        v.reader.close_file();
        *v = visit;
    });
    true
}

pub(crate) fn shutdown() {
    if viewer::watching() && !super::finished() {
        viewer::fc_watch_finish(0);
    }
    with(|v| v.reader.close_file());
}

pub(crate) fn drive(ms: u32, frame: u32) {
    let viewer = viewer::watching();
    let now = with(|v| Progress {
        ms,
        frame,
        since_return: (sdl_ffi::ticks() as u32).wrapping_sub(v.returned),
        loaded: (v.reader.loaded != 0).into(),
        started: (v.reader.started != 0).into(),
        finished: (v.reader.finished != 0).into(),
        continuing: (v.inputs.pending != 0 || v.linked).into(),
        viewer: viewer.into(),
    });
    let failed = mainmenu_ffi::fc_drive_replay(now);
    if failed != 0 {
        crate::log!("replay menu did not accept action={failed} after 3 attempts");
        fatal(c"replay menu did not accept action");
    }
}

pub(crate) fn pause_choice() -> bool {
    with(|v| {
        v.next_command(b'D');
        v.reader.cursor.value != 0
    })
}

pub(crate) fn pause_record(leave: bool) {
    with(|v| {
        let tick = v.inputs.tick;
        v.dialog = tick;
        if leave {
            push(b'D', format_args!("tick={tick} action=leave"));
            return;
        }
        // Keep legacy recordings byte compatible. A newer file can
        // distinguish an explicit reset from an unchanged preference.
        let include = if v.replay() {
            v.reader.cursor.fields.text().contains(" cameras=")
        } else {
            camera_ffi::preferences(|p| p.take_edits())
        };
        if include {
            let pair = CameraPair(camera_ffi::preferences(|p| p.pair()));
            push(b'D', format_args!("tick={tick} action=resume{pair}"));
        } else {
            push(b'D', format_args!("tick={tick} action=resume"));
        }
    });
}

fn read_menu_clock(reader: &mut Reader) -> Option<Option<u32>> {
    // SAFETY: the game thread owns the visit's file. The next row has
    // already been validated and no callbacks run during this lookahead.
    unsafe {
        crate::stdio::Stream::borrow(reader.file, |file| {
            let at = file.tell();
            if at < 0 {
                return None;
            }
            let clock = reader.cursor.menu_clock(|buf| file.line(buf))?;
            (clock.is_some() || file.seek(at)).then_some(clock)
        })?
    }
}

/// Paired visits supply the agreed reading. A viewer can consume the
/// same row without a writer. Preserve the local clock on older tapes.
pub(crate) fn menu_clock(live: u32, paired: bool) -> u32 {
    with(|v| {
        let tick = v.inputs.tick;
        if tick == 0 || v.dialog != tick || !v.running() {
            return live;
        }
        let clock = if v.replay() {
            let Some(saved) = read_menu_clock(&mut v.reader) else {
                fatal(c"invalid replay menu clock");
            };
            let Some(clock) = saved else { return live };
            clock
        } else if paired {
            live
        } else {
            return live;
        };
        push(
            b'E',
            format_args!("tick={tick} kind=menu-clock clock={clock}"),
        );
        clock
    })
}

fn at(v: &Tape, session: Boundary) -> Boundary {
    Boundary {
        tick: v.inputs.tick,
        last_dialog: v.dialog,
        publishing: (v.inputs.publishing != 0).into(),
        ..session
    }
}

pub(crate) fn post_close(session: Boundary, paused: bool) -> bool {
    let ready = with(|v| {
        if v.reader.record.close_tick == 0 {
            return false;
        }
        let state = v.playback(at(v, session));
        match state.check(&v.reader.record, paused) {
            Post::Invalid => {
                crate::log!(
                    "invalid replay close at {} phase={}",
                    v.inputs.tick,
                    session.phase
                );
                fatal(c"invalid replay close");
            }
            Post::Wait => return false,
            Post::Ready => (),
        }
        let name = v.reader.record.close_reason;
        let reason = CStr::from_bytes_until_nul(&name).expect("validated close");
        v.expect(reason, paused);
        v.reader.close_posted = 1;
        true
    });
    if ready {
        input_ffi::fc_post_close();
    }
    ready
}

pub(crate) fn window_exit(session: Boundary) -> &'static CStr {
    with(|v| {
        let exit = if v.reader.close_posted != 0 {
            super::super::chain::text(&v.reader.record.close_reason) == "exit"
        } else {
            crate::log!("window close requested");
            false
        };
        if v.running() {
            let status = at(v, session).recording();
            v.closed_paused = status.paused;
            if capture::fc_capture_active() && !status.complete {
                crate::capture_ffi::fc_capture_fail();
            }
        }
        if exit { c"exit" } else { c"window-close" }
    })
}

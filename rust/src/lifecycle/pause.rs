//! Keep the original display transition on both sides of the modal panel.
//! Closing the window is neither Resume nor Leave. No dialog row is
//! recorded until a player or the recording supplies an actual choice.
use super::{archives, boundary, change, frontend, input_ffi, tape, timing, world};
use crate::{
    app,
    render::{
        self,
        display::{self, FULL, HEIGHT, WIDTH},
    },
    render_ffi::display as surfaces,
    report_ffi,
};

fn choose() -> Option<bool> {
    if tape::replaying() {
        if tape::post_close(boundary(), true) {
            return None;
        }
        return Some(tape::pause_choice());
    }
    if app::tracing() && !app::panel_test() {
        return Some(app::abort_pause());
    }
    let leave = frontend::pause::fc_leave_mission() != 0;
    (!input_ffi::closing()).then_some(leave)
}

fn dialog() -> bool {
    crate::log!("dialog id=166");
    archives::audio(c"pause");
    report_ffi::cancel();
    let Some(leave) = choose() else {
        return false;
    };
    let leave = crate::lan_ffi::decision(leave);
    if crate::lan_ffi::failed() {
        return true;
    }
    tape::pause_record(leave);
    archives::audio(if leave { c"leave" } else { c"resume" });
    timing::fc_timing_break();
    if leave {
        change(|s| s.visit.leaving = true);
    }
    crate::log!("pause command={}", if leave { "471" } else { "472" });
    leave
}

pub(crate) fn pause() -> bool {
    let (width, height) = world(|r| {
        if r.u32(render::RENDERER) as i32 > 0 {
            display::status(r);
        }
        let size = (r.u32(WIDTH), r.u32(HEIGHT));
        if size != (640, 480) || r.u32(render::RENDERER) as i32 > 0 {
            surfaces::setup(r, 640, 480, r.u8(FULL), 1);
        }
        let grey = if r.u8(render::RGB565) != 0 {
            0x8410
        } else {
            0x1c2a
        };
        surfaces::fill(r, grey);
        input_ffi::window::process(r);
        size
    });
    let leave = dialog();
    world(|r| {
        if !leave && (width, height) != (640, 480) {
            surfaces::setup(r, width, height, r.u8(FULL), 1);
        }
        input_ffi::window::process(r);
        if !leave && r.u32(render::RENDERER) as i32 > 0 {
            display::status(r);
        }
    });
    leave
}

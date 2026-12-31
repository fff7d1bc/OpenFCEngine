//! Both pilots keep servicing the link while the retained frame is on screen.
//! A ready vote is final. Leaving after that cancels the entire match.
#![forbid(unsafe_code)]
use super::{Panel, Text, mission, recording, text};
use crate::{
    dialogs::Dialog,
    input_ffi,
    lan_ffi::{self, Pause, Vote},
    panel_ffi::{self, Updating},
};

struct Menu {
    submitted: Option<Vote>,
    state: Pause,
    body: Text<208>,
    notice: &'static str,
    recording: bool,
}

impl Updating for Menu {
    fn refresh(&mut self) -> i32 {
        self.state = lan_ffi::vote(None);
        let partner = match self.state {
            Pause::Decided(_) | Pause::Failed => return -1,
            Pause::PartnerReady => true,
            Pause::Waiting => false,
        };
        let status = match self.submitted {
            Some(Vote::Resume) => "YOU ARE READY. WAITING FOR THE OTHER PLAYER.",
            Some(Vote::Lobby) => "RETURNING TO THE LOBBY...",
            None if partner => "THE OTHER PLAYER IS READY TO RESUME.",
            None => "BOTH PLAYERS MUST CHOOSE RESUME TO CONTINUE.",
        };
        let exit = if self.submitted.is_some() {
            "END MATCH NOW DISCONNECTS THE GUEST."
        } else {
            "RETURN TO LOBBY BRINGS BOTH PILOTS BACK."
        };
        let recording = recording::status();
        self.recording = recording == 1;
        let notice = match recording {
            1 => self.notice,
            0 => "RECORDING IS OFF FOR THIS MATCH.",
            _ => "RECORDING STOPPED. CHECK FREE SPACE AND PERMISSIONS.",
        };
        let body = Text::new(format_args!(
            "{}\n{status}\n{exit}\n\x01{notice}",
            text(mission().as_c_str())
        ));
        let redraw = self.body.as_c_str() != body.as_c_str();
        self.body = body;
        redraw.into()
    }

    fn view(&self) -> Dialog<'_> {
        let mut menu = Panel::new(c"LAN GAME PAUSED", self.body.as_c_str(), &[]);
        if self.submitted.is_some() {
            // A second press of Resume must never disconnect the guest.
            menu.push(c"KEEP WAITING");
            menu.push(c"END MATCH NOW");
        } else {
            menu.push(c"RESUME");
            menu.push(c"RETURN TO LOBBY");
            menu.push(c"ADD REPLAY BOOKMARK");
            menu.push(c"ADD BOOKMARK WITH NOTE");
            if !self.recording {
                menu.inactive = (1 << 2) | (1 << 3);
            }
        }
        Dialog::from_panel(&menu)
    }
}

// The note editor uses the same polling interval as an updating panel.
// Only the vote travels to the other player. The note stays in this replay.
extern "C" fn check_note(_: *mut core::ffi::c_void) -> i32 {
    if lan_ffi::vote(None).leave_mission().is_some() {
        -1
    } else {
        0
    }
}

pub(super) fn pause() -> bool {
    let mut menu = Menu {
        submitted: None,
        state: Pause::Waiting,
        body: Text::EMPTY,
        notice: "BOOKMARKS AND NOTES ARE SAVED IN YOUR REPLAY.",
        recording: false,
    };
    let mut focus = 0;
    loop {
        menu.refresh();
        if let Some(leave) = menu.state.leave_mission() {
            return leave;
        }
        let action = panel_ffi::try_modal_live(&mut menu, &mut focus);
        if let Some(leave) = menu.state.leave_mission() {
            return leave;
        }
        if input_ffi::closing() {
            return true;
        }
        let Some(action) = action else {
            lan_ffi::cancel();
            return true;
        };
        if menu.submitted.is_some() {
            if action == 1 {
                // A joint decision can arrive between refresh and click.
                if let Some(leave) = lan_ffi::vote(None).leave_mission() {
                    return leave;
                }
                lan_ffi::cancel();
                return true;
            }
            continue;
        }
        match action {
            2 if menu.recording => {
                crate::lifecycle::bookmark();
                menu.notice = "BOOKMARK ADDED TO YOUR REPLAY.";
            }
            3 if menu.recording => {
                let mut note = [0; crate::replay::NOTE + 1];
                if panel_ffi::note(&mut note, Some(check_note)) {
                    crate::observation_ffi::events::note(note);
                    menu.notice = "NOTE ADDED TO YOUR REPLAY.";
                }
            }
            // As in the local pause menu, Back selects Resume.
            -1..=1 => {
                let choice = if action == 1 {
                    Vote::Lobby
                } else {
                    Vote::Resume
                };
                menu.submitted = Some(choice);
                if let Some(leave) = lan_ffi::submit_vote(choice).leave_mission() {
                    return leave;
                }
                if input_ffi::closing() {
                    return true;
                }
                focus = 0;
            }
            _ => {}
        }
    }
}

//! Pause owns the retained frame throughout all nested pages. Commands
//! still go through the recording owner so the journal sees each edit.
use super::{
    preferences::{aspect, resolution, save_comparison, settings},
    *,
};
use crate::{
    developer::{self, Command},
    developer_ffi,
    dialogs::picture::texture_name,
    input::scan::Scan,
    input_ffi::pad,
    menu::{MODE, PLAYERS},
    pause_ffi,
};
use Command::*;

#[cfg(not(feature = "module-tests"))]
mod lan;

fn assist(command: Command) -> Option<Command> {
    let id = records(|r| developer::live_id(r, command as u32));
    let live = Command::from_id(id)?;
    crate::lifecycle::assist(id).then_some(live)
}
fn custom() -> bool {
    slots::chooser::fc_custom_active() != 0
}

fn compare() {
    let s = settings();
    let [height, ratio] = s.scene;
    let message;
    let (reason, body) = if desktop::active() || desktop::can_switch() {
        let mut p = s.picture();
        let keep = crate::panel_ffi::compare(&mut p.look, &mut p.texture);
        if keep > 0 {
            save_comparison(p)
        }
        // A preview can replace sheets even if the player discarded it.
        desktop::prepare();
        if keep >= 0 {
            return;
        }
        (
            "frame",
            c"THIS FRAME CANNOT BE PREVIEWED.\nRETURN TO GAMEPLAY AND PAUSE WITH THE MAP CLOSED.",
        )
    } else if height == 0 {
        ("original",c"HD COMPARISON UNAVAILABLE AT THIS SETTING.\nSELECT 720P OR HIGHER IN DISPLAY AND RESTART.")
    } else if s.pending(height, ratio) {
        message = Text::<168>::new(format_args!(
            "RUNNING AT 480P  4:3 WITH CLASSIC SHADOWS.\nSAVED FOR NEXT LAUNCH    {}  {}\nQUIT THE GAME AND REOPEN TO COMPARE IN HD.",
            resolution(height),
            aspect(height, ratio)
        ));
        ("restart", message.as_c_str())
    } else {
        ("fallback",c"\x01HD UNAVAILABLE. RUNNING AT 480P WITH CLASSIC SHADOWS.\nCHECK GRAPHICS DRIVER SUPPORT AND RESTART.\nYOUR HD SETTINGS ARE STILL SAVED.")
    };
    crate::log!(
        "appearance comparison unavailable reason={reason} saved={height} aspect={ratio} look={}",
        s.look
    );
    choose(Panel::new(c"COMPARE APPEARANCE", body, &[c"BACK TO PAUSE"]));
}

fn assists(pa: bool) {
    const PLAYER: [(&str, Command); 5] = [
        ("PROTECT PLAYER", Protect),
        ("RESTORE HEALTH", Heal),
        ("REFILL AMMO", Ammo),
        ("UNLIMITED AMMO", Unlimited),
        ("BOOST WEAPONS", Boost),
    ];
    const TEAM: [(&str, Command); 4] = [
        ("ADD 100 POINTS", Points),
        ("ADD 100 ENEMY POINTS", EnemyPoints),
        ("PROTECT OUR TANKS", Friendly),
        ("PROTECT ENEMY TANKS", Enemy),
    ];
    let (title, items) = if pa {
        (c"PA TOOLS", TEAM.as_slice())
    } else {
        (c"PLAYER TOOLS", PLAYER.as_slice())
    };
    let mut message = if custom() {
        "CUSTOM MISSIONS DO NOT CHANGE SAVED PROGRESS."
    } else {
        "ASSISTS USE SEPARATE DEVELOPER SAVES."
    };
    let mut focus = 0;
    loop {
        let body = if !pa && let Some([gun, heavy, special]) = records(developer::boost_counts) {
            Text::<160>::new(format_args!(
                "{message}\nBOOST AMMO    GUN {gun}    HEAVY {heavy}    SPECIAL {special}"
            ))
        } else {
            Text::new(format_args!("{message}"))
        };
        let mut labels = [Text::<40>::EMPTY; PLAYER.len()];
        let mut menu = Panel::new(title, body.as_c_str(), &[]);
        menu.focus = focus;
        for (line, &(name, command)) in labels.iter_mut().zip(items) {
            let suffix = if matches!(command, Protect | Unlimited | Friendly | Enemy) {
                if developer_ffi::on(command) {
                    "  ON"
                } else {
                    "  OFF"
                }
            } else {
                ""
            };
            *line = Text::new(format_args!("{name}{suffix}"));
            menu.push(line.as_c_str());
        }
        menu.push(c"BACK");
        focus = choose(menu);
        let Some(&(_, command)) = items.get(focus as usize) else {
            return;
        };
        let Some(command) = ui(|u| u.developer.is_some())
            .then(|| assist(command))
            .flatten()
        else {
            message = "UNAVAILABLE FOR THIS PLAYER OR MISSION.";
            continue;
        };
        ui(|u| u.setup.assisted = true);
        message = match command {
            OpeningPoints | OpeningEnemyPoints => "100 POINTS QUEUED FOR THE START.",
            Points | EnemyPoints => "100 POINTS ADDED.",
            Boost => "WEAPONS BOOSTED UNTIL BOOST AMMO RUNS OUT.",
            Ammo => "NORMAL AMMO REFILLED.",
            Heal => "HEALTH RESTORED.",
            _ if custom() => "ASSIST CHANGED FOR THIS MATCH.",
            _ => "ASSIST CHANGED. DEVELOPER SAVES ACTIVE.",
        }
    }
}

fn tools() {
    let hint = c"CHANGES APPLY TO THE NEXT MISSION OR RETRY.";
    let mut message = if recording::status() == 1 {
        c"TOGGLES RESET WHEN YOU LEAVE THE MISSION."
    } else {
        hint
    };
    let mut focus = 0;
    loop {
        let active = recording::status() == 1;
        let record = Text::<40>::new(format_args!(
            "RECORD MATCHES    {}",
            editor::record_label(policy())
        ));
        let mut menu = Panel::new(
            c"DEVELOPER TOOLS",
            message,
            &[
                c"PLAYER TOOLS",
                c"PRECINCT ASSAULT TOOLS",
                if active {
                    c"ADD REPLAY BOOKMARK"
                } else {
                    record.as_c_str()
                },
                c"CLEAR TOGGLES",
                c"BACK",
            ],
        );
        menu.inactive = if records(|r| r.u8(MODE) != 0) { 2 } else { 0 };
        menu.focus = focus;
        focus = choose(menu);
        match focus {
            0 | 1 => assists(focus == 1),
            2 if active => {
                // SAFETY: the recorder owns this visit and validates the tick.
                crate::lifecycle::bookmark();
                message = if recording::status() == 1 {
                    c"BOOKMARK ADDED TO THIS RECORDING."
                } else {
                    c"RECORDING FAILED."
                };
            }
            2 => {
                let next = editor::record_step(policy(), 1);
                if write(Value::Recording(next)).is_ok() {
                    recording::configure(next);
                    message = hint;
                } else {
                    notice(c"RECORDING", c"CANNOT SAVE RECORDING PREFERENCE.")
                }
            }
            3 => {
                let _ = assist(Clear);
                message = c"TOGGLES OFF. GRANTED POINTS AND SUPPLIES REMAIN.";
            }
            _ => return,
        }
    }
}

fn caption() -> Text<304> {
    let status = recording::status();
    let body = if custom() && records(|r| r.u8(PLAYERS) != 1) {
        "RECORDING REQUIRES ONE PLAYER."
    } else if status < 0 {
        "RECORDING STOPPED. CHECK FREE SPACE AND PERMISSIONS."
    } else if status != 0 {
        "RECORDING THIS MATCH. BOOKMARK IN DEVELOPER TOOLS."
    } else {
        match policy() {
            2 => "NOT RECORDING THIS MATCH. ASK IS ON.",
            1 => "RECORDING STARTS NEXT MISSION.",
            _ => "RECORDING OFF. ENABLE IN DEVELOPER TOOLS.",
        }
    };
    let s = settings();
    let [height, ratio] = s.scene;
    let display = if s.pending(height, ratio) {
        let now = if desktop::active() { s.applied[0] } else { 0 };
        Text::<64>::new(format_args!(
            "\n\x01NOW  {} {}    RESTART FOR  {} {}",
            if now == 0 { "480P" } else { resolution(now) },
            aspect(now, s.applied[1]),
            resolution(height),
            aspect(height, ratio)
        ))
    } else if height != 0 && !desktop::active() {
        Text::new(format_args!("\n\x01HD UNAVAILABLE. RUNNING AT 480P."))
    } else {
        Text::EMPTY
    };
    let reports = desktop::status(pad::report_shortcut(), pad::report_key() == Scan::F9);
    let texture = if desktop::active() && desktop::texture() != 0 {
        Text::<64>::new(format_args!(
            "\n\x01TEXTURE UPSCALING    {}",
            ascii(texture_name(desktop::texture()))
        ))
    } else {
        Text::EMPTY
    };
    Text::new(format_args!(
        "{}\n{body}\n{}{}{}",
        text(mission().as_c_str()),
        text(reports),
        text(display.as_c_str()),
        text(texture.as_c_str())
    ))
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_leave_mission() -> i32 {
    pause_ffi::fc_panel_pause_begin();
    #[cfg(not(feature = "module-tests"))]
    if crate::lan_ffi::active() {
        let leave = lan::pause();
        pause_ffi::fc_panel_pause_end();
        return leave.into();
    }
    loop {
        let title = caption();
        let action = choose(Panel::new(
            c"GAME PAUSED",
            title.as_c_str(),
            &[
                c"RESUME",
                c"LEAVE MISSION",
                c"COMPARE APPEARANCE",
                c"CONTROLS",
                c"DEVELOPER TOOLS",
                c"PREFERENCES",
            ],
        ));
        match action {
            2 => compare(),
            3 => editor::controls::pause(),
            4 => tools(),
            5 => editor::preferences(true),
            _ => {
                pause_ffi::fc_panel_pause_end();
                return (action == 1).into();
            }
        }
    }
}

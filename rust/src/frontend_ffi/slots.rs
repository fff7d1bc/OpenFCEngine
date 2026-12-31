//! Custom borrows a slot only after preserving both players' current gear.
//! Disk saves keep the original campaign and Assault state during this visit.
use super::*;
use crate::{
    actors::{PLAYER_COUNT, SESSION},
    input_ffi::closing,
    mainmenu::district,
    mainmenu_ffi, menu, menu_ffi,
    observation::start::PROGRESS,
    profile::progress::{self, Slot},
};
use core::ptr;

#[cfg(not(feature = "module-tests"))]
pub(super) use crate::maps_ffi::chooser;
#[cfg(feature = "module-tests")]
pub(super) use crate::module_tests::frontend as chooser;
#[cfg(not(feature = "module-tests"))]
use crate::stock_ffi::mission_problem;
#[cfg(feature = "module-tests")]
use chooser::mission_problem;

pub(super) fn restore(r: Records<'_>, redraw: bool) {
    if !ui(|u| u.setup.restore(r)) {
        return;
    }
    chooser::fc_custom_leave();
    if redraw {
        menu_ffi::restore(r);
    }
    let pa = r.u8(PROGRESS + progress::PA as u32);
    let level = r.u8(PROGRESS + progress::LEVEL as u32 + u32::from(pa));
    crate::log!(
        "custom restored pa={} level={} assisted={}",
        pa,
        u32::from(level) + 1,
        ui(|u| u.setup.assisted as u8)
    );
}

pub(crate) fn cycle(r: Records<'_>) -> bool {
    if chooser::fc_custom_active() != 0 {
        restore(r, true);
        return false;
    }
    if r.u8(menu::MODE) != 0 {
        return false;
    }
    let session = r.u32(SESSION);
    // MAP can reset both selectors after the last progress publication.
    r.set_u8(
        PROGRESS + progress::PLAYERS as u32,
        r.u32(PLAYER_COUNT) as u8,
    );
    for player in 0..2 {
        menu_ffi::commit_gear(r, player);
    }
    ui(|u| u.setup.capture(r, session));
    chooser::fc_custom_enter();
    ui(|u| u.setup.enter(r));
    menu_ffi::restore(r);
    mainmenu_ffi::custom_focus();
    crate::log!(
        "custom entered players={}",
        r.u8(PROGRESS + progress::PLAYERS as u32)
    );
    true
}

pub(crate) fn blocked(button: u32) -> bool {
    chooser::fc_custom_active() != 0 && frontend::blocked(button, chooser::fc_custom_count() != 0)
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_custom_result() {
    if chooser::fc_custom_active() != 0
        && let Some(level) = records(frontend::result)
    {
        crate::log!("custom result level={}", level);
    }
}

fn record(continuation: bool) -> bool {
    // Continuations and automatic retries keep the answer from their manual start.
    if continuation || automatic() || policy() != 2 {
        return true;
    }
    // Both stock and Custom network matches use the lobby's answer.
    #[cfg(not(feature = "module-tests"))]
    if crate::lan_ffi::reserved() {
        return true;
    }
    ask_to_record(Panel::new(
        c"RECORD THIS MATCH?",
        c"SAVE INPUTS AND EVENTS FOR REPLAY.\nTHIS CHOICE INCLUDES AUTOMATIC RETRIES.",
        &[c"RECORD MATCH", c"PLAY WITHOUT RECORDING", c"BACK"],
    ))
}

fn ask_to_record(panel: Panel<'_>) -> bool {
    let choice = choose(panel);
    if choice < 0 || choice == 2 || closing() {
        return false;
    }
    recording::answer((choice == 0).into());
    true
}

// Answer before opening the lobby. Never make a ready partner wait
// at the loading screen for a private recording decision.
#[cfg(not(feature = "module-tests"))]
pub(super) fn network_record() -> bool {
    automatic()
        || policy() != 2
        || ask_to_record(Panel::new(
            c"RECORD LOBBY MATCHES?",
            c"THIS CHOICE APPLIES TO ALL MATCHES\nUNTIL YOU LEAVE THE LOBBY.",
            &[c"RECORD MATCHES", c"PLAY WITHOUT RECORDING", c"BACK"],
        ))
}

use crate::stock::archive;

/// Validate Start before leaving setup. Refusing at archive load would
/// also run the previous mission's result handler.
pub(crate) fn start_ok(r: Records<'_>, continuation: bool) -> bool {
    let campaign = r.u8(menu::MODE) != 0;
    let slot = r.u8(PROGRESS + u32::from(campaign));
    let name = archive(campaign, slot, continuation);
    let file = name.map_or(ptr::null(), CStr::as_ptr);
    // SAFETY: a static archive name or null is borrowed only for this check.
    if chooser::fc_custom_active() != 0 || !unsafe { chooser::fc_custom_digest(file) }.is_null() {
        let reason = if campaign || continuation || slot as usize != frontend::SLOT {
            c"INVALID CUSTOM SELECTION.".as_ptr()
        } else {
            chooser::fc_custom_prepare()
        };
        if reason.is_null() {
            if !record(continuation) {
                chooser::fc_custom_release();
                return false;
            }
            if chooser::fc_custom_active() != 0 {
                r.set_u8(
                    PROGRESS + progress::PLAYERS as u32,
                    r.u32(PLAYER_COUNT) as u8,
                );
            }
            return true;
        }
        // SAFETY: the chooser returns a static error message.
        let reason = text(unsafe { CStr::from_ptr(reason) });
        crate::log!("custom unavailable reason={}", reason);
        #[cfg(not(feature = "module-tests"))]
        if crate::lan_ffi::reserved() {
            return false;
        }
        if !automatic() {
            let body = Text::<160>::new(format_args!(
                "{}\nCHOOSE REFRESH AND SELECT A PA MAP.",
                reason
            ));
            notice(c"CUSTOM MISSION UNAVAILABLE", body.as_c_str());
        }
        return false;
    }
    let problem = match name {
        Some(name) => mission_problem(name),
        None => Some(c"INVALID MISSION SELECTION."),
    };
    let Some(problem) = problem else {
        return record(continuation);
    };
    #[cfg(not(feature = "module-tests"))]
    if crate::lan_ffi::reserved() {
        // Close the pending link before a blocking error dialog.
        return false;
    }
    let problem = text(problem);
    crate::log!(
        "mission unavailable file=missions/{} reason={}",
        name.map_or("unknown", text),
        problem
    );
    if !automatic() {
        let body = Text::<180>::new(format_args!(
            "MISSIONS/{}\n{}\nCHOOSE ANOTHER MAP OR RESTORE THIS FILE.",
            name.map_or("?", text),
            problem
        ));
        notice(c"MISSION UNAVAILABLE", body.as_c_str());
    }
    false
}

fn row(developer: bool, slot: Slot) -> Result<Text<96>> {
    let (p, time) = store(developer, |s| profile::load(s, slot))?;
    let utc = Store::utc(time);
    let when = CStr::from_bytes_until_nul(&utc)
        .ok()
        .map_or("UTC time unavailable", text);
    let date = when.get(5..10).unwrap_or("");
    let selection = progress::selection(&p);
    let label = text(district::label(
        p[progress::MODE] != 0,
        selection.slot as usize,
    ));
    let summary = if p[progress::MODE] != 0 {
        Text::<32>::new(format_args!("CW {}", label))
    } else {
        Text::<32>::new(format_args!("PA {} L{}", label, selection.level))
    };
    Ok(Text::new(format_args!(
        "{:02}  {:<21} {}",
        slot.number(),
        text(summary.as_c_str()),
        date
    )))
}

fn choose_progress(r: Records<'_>, load: bool) -> bool {
    #[cfg(not(feature = "module-tests"))]
    if crate::lan_ffi::reserved() {
        return false;
    }
    if ui(|u| u.ordinary.is_none()) {
        notice(c"PROFILE", c"PLAYER PROFILE UNAVAILABLE.");
        return false;
    }
    let custom = !load && chooser::fc_custom_active() != 0;
    if custom && ui(|u| u.setup.original(r).is_none()) {
        notice(c"PROFILE", c"SAVED PROGRESS UNAVAILABLE.");
        return false;
    }
    let mut dev = ui(|u| u.setup.developer_store());
    let mut page = 0u32;
    let mut focus = 0;
    loop {
        if dev && ui(|u| u.developer.is_none()) {
            notice(c"DEVELOPER SAVES", c"DEVELOPER PROFILE UNAVAILABLE.");
            return false;
        }
        let title = match (load, dev) {
            (true, true) => c"LOAD DEVELOPER SAVE",
            (false, true) => c"SAVE DEVELOPER GAME",
            (true, false) => c"LOAD GAME",
            (false, false) => c"SAVE GAME",
        };
        let mut menu = Panel::new(title, c"", &[]);
        menu.focus = focus;
        let mut valid = 0u32;
        let ids = core::array::from_fn::<_, 4, _>(|i| Slot::new(page * 4 + i as u32 + 1).unwrap());
        let mut labels = [Text::<96>::EMPTY; 4];
        for (i, &id) in ids.iter().enumerate() {
            labels[i] = match row(dev, id) {
                Ok(label) => {
                    valid |= 1 << i;
                    label
                }
                Err(error) => {
                    let empty = error == Error::Empty;
                    if !empty || load {
                        menu.inactive |= 1 << i;
                    }
                    Text::new(format_args!(
                        "{:02}   {}",
                        id.number(),
                        if empty { "EMPTY" } else { "UNAVAILABLE" }
                    ))
                }
            };
        }
        for label in &labels {
            menu.push(label.as_c_str());
        }
        let pages = Text::<40>::new(format_args!("<   PAGE {} OF 5   >", page + 1));
        menu.push(pages.as_c_str());
        menu.push(c"BACK");
        if load {
            menu.push(if dev {
                c"SHOW ORDINARY SAVES"
            } else {
                c"SHOW DEVELOPER SAVES"
            });
            menu.push(c"UNLOCK ALL FOR TESTING");
            menu.body = if valid != 0 {
                c"SELECT SAVED PROGRESS."
            } else {
                c"NO SAVED GAMES AVAILABLE ON THIS PAGE."
            };
        } else {
            menu.body = if custom {
                c"SAVE CRIME WAR AND PRECINCT ASSAULT PROGRESS."
            } else {
                c"SAVE PROGRESS AND EQUIPMENT IN A SLOT."
            };
        }
        let selected = panel::show(&mut menu);
        focus = menu.focus;
        match selected {
            6 if load => {
                dev = !dev;
                page = 0;
                focus = 0;
                continue;
            }
            7 if load => {
                if ui(|u| u.developer.is_none()) || !progress::supported(&frontend::progress(r)) {
                    notice(c"DEVELOPER TOOLS", c"DEVELOPER SETUP UNAVAILABLE.");
                    continue;
                }
                if !prompt(
                    c"UNLOCK ALL",
                    c"ALL MAPS, LEVELS AND WEAPONS.\nUSE SEPARATE DEVELOPER SAVES?",
                    c"UNLOCK",
                ) {
                    continue;
                }
                restore(r, false);
                let mut p = frontend::progress(r);
                frontend::unlock(&mut p);
                r.write_bytes(PROGRESS, &p);
                ui(|u| u.setup.select(r, true));
                crate::log!("development unlocked all");
                return true;
            }
            4 | panel::REVERSE.. => {
                if selected >= panel::REVERSE {
                    panel::click();
                }
                page = (page + if selected / panel::REVERSE == 1 { 4 } else { 1 }) % 5;
                focus = 0;
                continue;
            }
            0..=3 => (),
            _ => return false,
        }
        let id = ids[selected as usize];
        let saved = if load {
            store(dev, |s| profile::load(s, id)).map(|(p, _)| {
                restore(r, false);
                r.write_bytes(PROGRESS, &p);
                ui(|u| u.setup.select(r, dev));
                p
            })
        } else {
            let replace = valid & (1 << selected) != 0;
            if replace
                && !prompt(
                    c"OVERWRITE",
                    c"REPLACE THE SAVED PROGRESS IN THIS SLOT?",
                    c"OVERWRITE",
                )
            {
                continue;
            }
            let p = if custom {
                let Some(p) = ui(|u| u.setup.original(r)) else {
                    return false;
                };
                p
            } else {
                frontend::progress(r)
            };
            store(dev, |s| profile::save(s, id, &p, replace)).map(|()| p)
        };
        match saved {
            Ok(p) => {
                crate::log!(
                    "progress {} slot={} mode={} pa={} cw={}",
                    if load { "loaded" } else { "saved" },
                    id.number(),
                    p[3],
                    p[0],
                    p[1]
                );
                return true;
            }
            Err(error) => {
                crate::log!(
                    "profile failure slot={} reason={}",
                    id.number(),
                    text(profile::description(error as i32))
                );
                notice(
                    c"PROFILE",
                    if load {
                        c"CANNOT LOAD THIS SLOT."
                    } else {
                        c"COULD NOT SAVE PROGRESS."
                    },
                );
                return false;
            }
        }
    }
}

pub(crate) fn slots(r: Records<'_>, load: bool) -> bool {
    crate::log!("frontend dialog=163");
    // SAFETY: a pending replay may replace progress before opening the menu.
    let done =
        (load && crate::lifecycle::replay_load()) || (!automatic() && choose_progress(r, load));
    if done {
        explain(if load { 3 } else { 4 });
    }
    done
}

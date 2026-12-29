//! The setup Help action consumes one matching movie request. Briefings
//! which use the same clip do not open the guide.
use super::{slots::chooser, *};
use crate::{mainmenu::district, profile::progress, stock::archive};
use alloc::ffi::CString;

pub(crate) struct Movie {
    pub help: Option<&'static [u8]>,
    pub drive: Driver,
    pub automatic: bool,
    pub captures: Option<CString>,
}

pub(crate) fn movie() -> Movie {
    ui(|u| Movie {
        help: u.help.take(),
        drive: u.drive,
        automatic: u.automatic,
        captures: u.captures.clone(),
    })
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_help_requested(campaign: i32) {
    ui(|u| {
        u.help = Some(if campaign != 0 {
            b"cwrules.mpg"
        } else {
            b"multibrf.mpg"
        })
    });
}

pub(crate) fn guide(campaign: bool, video: bool) -> bool {
    let rules = if campaign {
        "FOLLOW THE RADAR TO YOUR NEXT OBJECTIVE.\n\
         COMPLETE THE MISSION TO UNLOCK THE NEXT AREA.\n\
         SAVE AT THE MENU TO KEEP YOUR PROGRESS.\n\
         LOAD A SAVE AND CHOOSE START TO CONTINUE."
    } else {
        "GET ONE TANK TO THE HEART OF THE ENEMY BASE TO WIN.\n\
         CLEAR ITS PATH AND DEFEND YOUR OWN BASE.\n\
         USE ACTION AT A PAD TO BUY UNITS.\n\
         EACH SPECIAL COSTS 50 POINTS. ONE OF EACH AT A TIME."
    };
    let body = Text::<400>::new(format_args!(
        "{}\n\x01DEFAULT KEYS\n\
        ARROWS  MOVE AND TURN     Q/W  STEP SIDEWAYS\n\
        Z  FIRE     A  ACTION     SPACE  JUMP\n\
        TAB  MAP     E  CAMERA     ESC  PAUSE",
        rules
    ));
    let mut focus = i32::from(!video);
    loop {
        let mut menu = Panel::new(
            if campaign {
                c"CRIME WAR"
            } else {
                c"PRECINCT ASSAULT"
            },
            body.as_c_str(),
            &[
                if video {
                    c"PLAY RULES VIDEO"
                } else {
                    c"RULES VIDEO UNAVAILABLE"
                },
                c"CHANGES FROM THE 1998 PC GAME",
                c"BACK",
            ],
        );
        menu.inactive = u32::from(!video);
        menu.focus = focus;
        match choose(menu) {
            1 => {
                crate::panel_ffi::fc_panel_pc_guide();
                focus = 1;
            }
            answer => return answer == 0 && video,
        }
    }
}

pub(crate) fn visit(r: Records<'_>, difficulty: u32) {
    let p = frontend::progress(r);
    let pa = p[progress::PA];
    let level = difficulty.wrapping_add(1);
    let players = p[progress::PLAYERS];
    // SAFETY: the only borrowed archive names in this query are static.
    let custom = archive(false, pa, false)
        .is_some_and(|file| !unsafe { chooser::fc_custom_digest(file.as_ptr()) }.is_null());
    let label = if p[progress::MODE] != 0 {
        let slot = p[progress::MISSION] as usize;
        let name = if slot < progress::CAMPAIGN.len() {
            text(district::label(true, slot))
        } else {
            ""
        };
        Text::new(format_args!("CRIME WAR    {}", name))
    } else if custom {
        // SAFETY: the chooser owns this label until the next scan or selection.
        let index = chooser::fc_custom_index();
        let label = chooser::fc_custom_name(index);
        let name = if label.is_null() {
            ""
        } else {
            text(unsafe { CStr::from_ptr(label) })
        };
        let short = Text::<32>::new(format_args!("MAP {}", index + 1));
        let name = if name.contains('?') {
            text(short.as_c_str())
        } else {
            name
        };
        if players == 1 {
            Text::new(format_args!(
                "CUSTOM  {:.22}  SKY CAPTAIN LEVEL {}",
                name, level
            ))
        } else {
            Text::new(format_args!("CUSTOM  {:.32}  2 PLAYER", name))
        }
    } else {
        let name = if (pa as usize) < progress::ASSAULT.len() {
            text(district::label(false, pa as usize))
        } else {
            "PRECINCT ASSAULT"
        };
        if players == 2 {
            Text::new(format_args!("{}    2 PLAYER", name))
        } else {
            Text::new(format_args!("{}    SKY CAPTAIN LEVEL {}", name, level))
        }
    };
    ui(|u| u.mission = label);
    if custom {
        // Filenames can resemble log fields. Only disclose the catalogue row.
        crate::log!(
            "live label=CUSTOM selection={} level={}",
            chooser::fc_custom_index() + 1,
            level
        );
    } else {
        crate::log!("live label={}", text(label.as_c_str()));
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_visit_label(difficulty: u32) {
    records(|r| super::visit(r, difficulty));
}

//! Read-only in-game help comparing this build with the Windows edition.
use super::{Dialog, Page};

pub struct Section {
    pub title: &'static [u8],
    pub lines: &'static [&'static [u8]],
}
pub struct Topic {
    pub name: &'static [u8],
    pub notes: [Section; 3],
}
pub const TOPICS: &[Topic] = &[
    Topic {
        name: b"OVERVIEW",
        notes: [
            Section {
                title: b"MISSIONS AND RULES",
                lines: &[
                    b"CRIME WAR AND PRECINCT ASSAULT KEEP THE PC",
                    b"MAPS, RULES AND GAME SPEED, EVEN IN HD.",
                    b"FOR TWO-PLAYER PRECINCT ASSAULT ON A TRUSTED",
                    b"LAN, OPEN NETWORK TO HOST OR JOIN BY ADDRESS.",
                ],
            },
            Section {
                title: b"CLOSEST TO THE PC LOOK",
                lines: &[
                    b"OPEN PREFERENCES > DISPLAY AND CHOOSE",
                    b"480P ORIGINAL FOR RESOLUTION. RETURN TO",
                    b"PREFERENCES AND CHOOSE SAVE CHANGES.",
                ],
            },
            Section {
                title: b"WHAT STILL CHANGES",
                lines: &[
                    b"EVEN AT 480P YOU GET THE RESTORED MINI",
                    b"GUN FLASH, NEW MENUS, MODERN GAMEPAD SUPPORT",
                    b"AND A NEW SAVE FORMAT. MENUS STAY SHARP",
                    b"AT EVERY RESOLUTION.",
                ],
            },
        ],
    },
    Topic {
        name: b"VISUAL FIXES",
        notes: [
            Section {
                title: b"MINI GUN   /   ALL RESOLUTIONS",
                lines: &[
                    b"THE PC GAME COULD HIDE THE MUZZLE FLASH",
                    b"EVEN IN THE MIDDLE OF THE SCREEN. YOU CAN",
                    b"NOW SEE THE FLASH IN 480P ORIGINAL AND HD.",
                ],
            },
            Section {
                title: b"URBAN JUNGLE LIFTS   /   HD ONLY",
                lines: &[
                    b"AS YOU TURNED, THE WALL BEHIND A LIFT COULD",
                    b"CUT THROUGH ITS PLATFORM. ALL HD MODES FIX",
                    b"THIS, INCLUDING CLASSIC. THE WALL CAN STILL",
                    b"SHOW THROUGH AT 480P ORIGINAL.",
                ],
            },
            Section {
                title: b"OUTPOST SIGNS   /   HD ONLY",
                lines: &[
                    b"AS THE CAMERA TURNED, PART OF A PURCHASE",
                    b"SIGN COULD SHOW THROUGH A HIGHER WALKWAY.",
                    b"BOTH HD PRESETS KEEP THE LEDGE IN FRONT.",
                    b"THE SIGN AND PURCHASE AREA STAY IN PLACE.",
                ],
            },
        ],
    },
    Topic {
        name: b"APPEARANCE",
        notes: [
            Section {
                title: b"CLASSIC   /   HD PRESET",
                lines: &[
                    b"CLASSIC KEEPS THE ORIGINAL TEXTURES,",
                    b"CENTERED HUD AND CLASSIC SHADOWS.",
                    b"YOU STILL GET HD RENDERING AND VISUAL FIXES.",
                    b"FOR SOFTWARE RENDERING CHOOSE 480P ORIGINAL.",
                ],
            },
            Section {
                title: b"ENHANCED   /   HD PRESET",
                lines: &[
                    b"ENHANCED ADDS SURFACE SHADOWS AND MOVES",
                    b"THE HUD TO THE EDGES IN WIDESCREEN.",
                    b"ALL FIVE HD EFFECTS ARE ON IN ENHANCED.",
                    b"WORLD TEXTURES USE 4X UPSCALING IN HD.",
                ],
            },
            Section {
                title: b"SCREENSHOTS",
                lines: &[
                    b"PAUSE > COMPARE APPEARANCE FREEZES THE GAME.",
                    b"TAB SWAPS THE ORIGINAL AND HD VIEWS.",
                    b"CHOOSE THE HD SIZE AND EFFECTS IN SETTINGS.",
                    b"P SAVES ONE PNG. SHIFT+P SAVES BOTH VIEWS.",
                ],
            },
        ],
    },
    Topic {
        name: b"DISPLAY",
        notes: [
            Section {
                title: b"ORIGINAL AND HD",
                lines: &[
                    b"IN 480P ORIGINAL THE CPU DRAWS THE GAME",
                    b"AT 640 X 480. THE OUTPUT DRIVER SHOWS",
                    b"THE FINISHED PICTURE. AT 720P AND ABOVE,",
                    b"THE GPU DRAWS THE GAME IN HD.",
                ],
            },
            Section {
                title: b"WIDESCREEN",
                lines: &[
                    b"HD OFFERS 4:3, 16:9 AND 16:10.",
                    b"FOR 4K CHOOSE 2160P AND 16:9. WIDESCREEN",
                    b"ALSO WORKS IN SPLIT SCREEN. THE TACTICAL",
                    b"MAP AND MOVIES KEEP THEIR ORIGINAL SHAPE.",
                ],
            },
            Section {
                title: b"WINDOWS AND MONITORS",
                lines: &[
                    b"WINDOWED FITS THE AVAILABLE DESKTOP.",
                    b"BORDERLESS FILLS THE CURRENT MONITOR. F11",
                    b"SWITCHES BETWEEN WINDOWED AND YOUR LAST",
                    b"FULLSCREEN OR BORDERLESS MODE.",
                ],
            },
        ],
    },
    Topic {
        name: b"MENUS / SOUND",
        notes: [
            Section {
                title: b"MENUS IN BOTH PRESETS",
                lines: &[
                    b"OPEN PREFERENCES IN THE MAIN MENU OR PAUSE.",
                    b"SAVE CHANGES APPLIES YOUR EDITS. BACK LETS",
                    b"YOU DISCARD THEM. CHANGE RESOLUTION AND",
                    b"ASPECT RATIO FROM THE MAIN MENU.",
                ],
            },
            Section {
                title: b"HELP AND MOVIES",
                lines: &[
                    b"HELP OPENS THE RULES AND DEFAULT KEYS FIRST.",
                    b"PLAY RULES VIDEO USES THE ORIGINAL MOVIE",
                    b"WHEN INSTALLED. BRIEFING PLAYS DIRECTLY.",
                ],
            },
            Section {
                title: b"AUDIO",
                lines: &[
                    b"A NEW MIXER PLAYS THE ORIGINAL RECORDINGS.",
                    b"SOME EFFECTS MAY SOUND CRISPER THAN IN 1998.",
                    b"ZERO SOUND FX ALSO MUTES MENU CLICKS.",
                    b"SPEECH HAS ITS OWN VOLUME CONTROL.",
                ],
            },
        ],
    },
    Topic {
        name: b"CONTROLS",
        notes: [
            Section {
                title: b"KEYBOARD AND GAMEPAD",
                lines: &[
                    b"USE BOTH AT ONCE. CONTROLS.TXT SETS THE KEYS.",
                    b"CONNECT A PAD ANYTIME. PRESS ITS D-PAD TO",
                    b"SWITCH IN AUTO. THE CLASSIC BUTTON LAYOUT",
                    b"IS INDEPENDENT OF CLASSIC APPEARANCE.",
                ],
            },
            Section {
                title: b"GAMEPAD OPTIONS",
                lines: &[
                    b"PREFERENCES > CONTROLS > STICK MOVEMENT SETS",
                    b"MOVE, TURN AND STRAFE FOR EACH STICK. REMAP",
                    b"BUTTONS SETS L3 AND R3 CLICKS. Y CLEARS A ROW.",
                    b"BOTH BUTTON PRESETS USE R3 FOR MAP.",
                ],
            },
            Section {
                title: b"PAUSE AND MAP",
                lines: &[
                    b"BRIEF ESC TAPS NOW REACH THE NEXT GAME UPDATE.",
                    b"ALT-TAB SWITCHES WINDOWS WITHOUT OPENING THE",
                    b"MAP. TAB ALONE STILL USES YOUR KEY BINDING.",
                ],
            },
        ],
    },
    Topic {
        name: b"SAVE GAMES",
        notes: [
            Section {
                title: b"SEPARATE PROGRESS",
                lines: &[
                    b"OPENFCENGINE USES ITS OWN PROFILE BESIDE THE",
                    b"GAME. THE ORIGINAL SAVE.CFG STAYS UNTOUCHED.",
                    b"OLD SAVES DO NOT APPEAR IN LOAD GAME.",
                ],
            },
            Section {
                title: b"TWENTY SHARED SLOTS",
                lines: &[
                    b"EACH SLOT HOLDS YOUR CRIME WAR AND PRECINCT",
                    b"ASSAULT PROGRESS TOGETHER. SAVING KEEPS YOUR",
                    b"SETUP BETWEEN MISSIONS. LOAD AND CHOOSE",
                    b"START TO CONTINUE.",
                ],
            },
            Section {
                title: b"BACKING UP",
                lines: &[
                    b"BACK UP OPENFCENGINE-PROFILE FOR YOUR SAVES",
                    b"AND SETTINGS. OLDER INSTALLS MAY STILL USE",
                    b"OPENFC-PREVIEW-PROFILE. KEEP ANY SEPARATE",
                    b"DEVELOPER PROFILE FOLDER TOO.",
                ],
            },
        ],
    },
    Topic {
        name: b"CUSTOM MAPS",
        notes: [
            Section {
                title: b"A SEPARATE MAP LIST",
                lines: &[
                    b"MAP NOW CYCLES THROUGH CRIME WAR, PRECINCT",
                    b"ASSAULT AND CUSTOM. CUSTOM LETS YOU ADD MAPS",
                    b"WHILE KEEPING THE ORIGINAL MISSIONS IN PLACE.",
                ],
            },
            Section {
                title: b"ADDING MAPS",
                lines: &[
                    b"PUT COMPILED PC PRECINCT ASSAULT MAPS IN",
                    b"MODS/CUSTOM_MISSIONS BESIDE THE GAME.",
                    b"KEEP THEIR NAMES. CHOOSE REFRESH TO RESCAN.",
                ],
            },
            Section {
                title: b"TEMPORARY UNLOCKS",
                lines: &[
                    b"ALL EQUIPMENT AND SKY CAPTAIN LEVELS 1-10",
                    b"ARE OPEN IN CUSTOM. SAVE GAME KEEPS YOUR",
                    b"PROGRESS FROM BEFORE YOU ENTERED CUSTOM.",
                ],
            },
        ],
    },
    Topic {
        name: b"RECORDINGS",
        notes: [
            Section {
                title: b"OPTIONAL MATCH RECORDING",
                lines: &[
                    b"RECORD MATCHES IS OFF BY DEFAULT. CHOOSE",
                    b"ASK OR ALWAYS IN PREFERENCES AND SAVE.",
                    b"ASK PROMPTS BEFORE A MATCH. EACH RECORDED",
                    b"MISSION GETS ITS OWN FILE.",
                ],
            },
            Section {
                title: b"WATCH AND ANNOTATE",
                lines: &[
                    b"SPACE, ESC OR START PAUSES A REPLAY.",
                    b"IN VIEW FRAME, LEFT GOES BACK FIVE SECONDS.",
                    b"STEP WITH SHIFT+LEFT OR RIGHT. N ADDS A NOTE.",
                    b"C OPENS COMPARE. NOTES SAVE TO A COPY.",
                ],
            },
            Section {
                title: b"FRAME REPORTS",
                lines: &[
                    b"F8 SAVES A REPORT IN OPENFCENGINE-LOGS AND",
                    b"MARKS AN ACTIVE RECORDING. USE F9 IF F8 IS",
                    b"BOUND TO A GAME ACTION. DURING A REPLAY,",
                    b"F8 PAUSES AND ADDS A BOOKMARK.",
                ],
            },
        ],
    },
    Topic {
        name: b"TEST TOOLS",
        notes: [
            Section {
                title: b"UNLOCK ALL FOR TESTING",
                lines: &[
                    b"LOAD GAME OFFERS A SHORTCUT TO BOTH MODES,",
                    b"ALL SKY CAPTAIN LEVELS AND EXTRA EQUIPMENT.",
                    b"ORDINARY PLAY KEEPS THE PC UNLOCK RULES.",
                ],
            },
            Section {
                title: b"OPTIONAL ASSISTS",
                lines: &[
                    b"PAUSE > DEVELOPER TOOLS > PLAYER TOOLS",
                    b"SHOWS BOOST AMMO. BOOST WEAPONS REFILLS IT",
                    b"IN BOTH MODES. IN PRECINCT ASSAULT YOU CAN",
                    b"ADD POINTS OR PROTECT EITHER TEAM'S TANKS.",
                ],
            },
            Section {
                title: b"KEEPING SAVES SEPARATE",
                lines: &[
                    b"ASSISTED PROGRESS USES DEVELOPER SAVES.",
                    b"LOAD AN ORDINARY SAVE OR CHOOSE NEW GAME",
                    b"TO RETURN TO NORMAL PLAY. RECORDING ALONE",
                    b"LEAVES YOU ON ORDINARY SAVES.",
                ],
            },
        ],
    },
];

pub fn dialog() -> Dialog<'static> {
    let mut guide = Dialog {
        title: b"OPENFCENGINE",
        body: b"CHANGES FROM THE ORIGINAL 1998 WINDOWS GAME",
        page: Page::Guide,
        rows: TOPICS.len() as i32 + 1,
        ..Dialog::default()
    };
    for (row, topic) in TOPICS.iter().enumerate() {
        guide.labels[row] = topic.name
    }
    guide.labels[TOPICS.len()] = b"BACK TO HELP";
    guide
}

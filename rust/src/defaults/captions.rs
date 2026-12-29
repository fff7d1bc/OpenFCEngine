//! Writable captions. The weapon racks use item-ID order and each slot has a
//! separate identity, including those which share the same initial label.
use super::{KEYBOARD, PEER, UNKNOWN, World};

// The two ink commands mark an action name in game-font text.
const QUIT: &str = "\x13CAMERA\x12 to quit";
type Caption = (u32, u32, &'static str);

pub(super) const EQUIPMENT: &[Caption] = &[
    (0x4863b4, 12, "Mini Gun"),
    (0x4863ac, 8, "Laser"),
    (0x48639c, 16, "Flame Thrower"),
    (0x48638c, 16, "Electric Gun"),
    (0x486380, 12, "Riot Shield"),
    (0x486378, 8, "HF 2000"),
    (0x48636c, 12, "Beam Cannon"),
    (0x486360, 12, "HV Rocket"),
    (0x486350, 16, "Fusion Torpedo"),
    (0x486344, 12, "K9 Drone"),
    (0x48633c, 8, "Mortar"),
    (0x48632c, 16, "Plasma Flare"),
    (0x486324, 8, "Mine"),
    (0x486318, 12, "Shockwave"),
    (0x486310, 8, "Grenade"),
];

const SETTINGS: &[Caption] = &[
    (0x48666c, 4, "OK"),
    (0x486664, 8, "Cancel"),
    (0x486488, 12, "Resume"),
    (0x48647c, 12, "End game"),
    (0x4864c8, 8, "Audio"),
    (0x486698, 24, "Effects volume"),
    (0x486680, 16, "Music"),
    (0x486670, 16, "Movies"),
    (0x486694, 4, "Off"),
    (0x486494, 4, "Min"),
    (0x486690, 4, "Max"),
    (0x486540, 16, "Display"),
    (0x486520, 32, "Windowed mode only"),
    (0x486514, 12, "Fullscreen"),
    (0x486500, 20, "Texture tint"),
    (0x4864b8, 16, "3dfx setup"),
    (0x4864ac, 12, "Filtering"),
    (0x486498, 20, "Gamma"),
    (0x4864ec, 20, "Processor"),
    (0x4863d4, 12, "Automatic"),
    (0x4863cc, 8, "Pentium"),
    (0x4863c0, 12, "Pentium II"),
    (0x4863e0, 4, "D3D"),
    (0x4863e4, 8, "Glide"),
];

const CONTROLS: &[Caption] = &[
    (0x4864d0, 28, "Set up controls"),
    (0x486470, 12, "Controller"),
    (0x486658, 12, "Player 1"),
    (0x48664c, 12, "Player 2"),
    (0x486634, 24, "Default layout"),
    (0x486774, 28, "Choose an input layout"),
    (0x486790, 4, ": "),
    // Input profiles also use these names outside the dialogs.
    (KEYBOARD, 12, "Keyboard"),
    (0x486560, 20, "Sidewinder Gamepad"),
    (0x486550, 16, "Gravis Gamepad"),
    (UNKNOWN, 8, "Unknown"),
    (0x486624, 16, "Forward"),
    (0x486614, 16, "Reverse"),
    (0x486608, 12, "Turn left"),
    (0x4865fc, 12, "Turn right"),
    (0x486594, 12, "Jink left"),
    (0x4865a0, 12, "Jink right"),
    (0x4865f0, 12, "Fire gun"),
    (0x4865e0, 16, "Fire heavy"),
    (0x4865d0, 16, "Fire special"),
    (0x4865c8, 8, "Jump"),
    (0x4865bc, 12, "Action"),
    (0x4865ac, 16, "Next target"),
    (0x48658c, 8, "Map"),
    (0x486580, 12, "Camera"),
];

const PROFILE: &[Caption] = &[
    // The profile reader copies two words and one byte including NUL.
    (0x4875bc, 12, "X1-Alpha"),
    (0x4867cc, 8, "-EMPTY-"),
    (0x4867b4, 12, "Save"),
    (0x486798, 28, "Progress saved."),
    (0x4867c0, 12, "Load"),
    (0x486810, 28, "Progress loaded."),
    (0x4867e8, 20, "Invalid save."),
    (0x4867fc, 20, "Enter a name."),
    // The front end routes confirmation actions by title.
    (0x488bfc, 12, "New Game"),
    (0x488bd0, 44, "Start a new game from the beginning?"),
    (0x488c30, 16, "Quit FutureCop"),
    (0x488c14, 28, "Exit Future Cop?"),
    (0x488c78, 8, "Help"),
    (0x488c64, 20, "Mission missing."),
    (0x488ccc, 16, "Display"),
    (
        0x488c8c,
        64,
        "Display failed. Try a smaller size or windowed mode.",
    ),
    (0x488d18, 20, "3D display"),
    (0x488cdc, 60, "3D mode failed. Try a lower resolution."),
];

const NETWORK: &[Caption] = &[
    (0x486418, 20, "Split screen"),
    // The local session copies a pair of fixed eight-byte names in reverse seat order. The spaces on the control labels don't apply.
    (0x48706c, 8, "Player2"),
    (0x487074, 8, "Player1"),
    (0x4866ec, 8, "Network"),
    (0x486434, 20, "Link status"),
    (0x486448, 12, "Your name"),
    (0x486454, 12, "Game name"),
    (0x486460, 16, "Connection"),
    (0x48690c, 24, "Choose a connection"),
    (0x486924, 28, "<Choose a provider>"),
    (0x486940, 36, "Requires DirectX 5 or newer."),
    (0x486878, 28, "Try a different connection."),
    (0x486894, 52, "Could not select the network provider."),
    (0x4868c8, 32, "Provider unavailable."),
    (0x486870, 8, "Session"),
    (0x486ae4, 28, "Network error"),
    (0x48642c, 8, "Host"),
    (0x486964, 20, "Host a game"),
    (0x4868e8, 24, "Select Host to begin."),
    (0x48682c, 28, "Waiting for a player..."),
    (0x486848, 40, "Could not start a hosted game."),
    (0x4863f8, 8, "Join"),
    (0x486a90, 20, "Join a game"),
    (0x486978, 24, "Select Join to enter."),
    (0x486400, 24, "Games found"),
    (0x4866b0, 24, "Pick a game to join."),
    (0x486990, 16, "Choose game"),
    (0x4869a0, 24, "Finding games..."),
    (0x486a58, 36, "Could not list games."),
    (0x486a30, 28, "Search for games again?"),
    (0x486a4c, 12, "Go on?"),
    (0x4869b8, 28, "Waiting for approval..."),
    (0x486a7c, 20, "Join refused"),
    (0x4869d4, 40, "Could not join this game."),
    (0x486a04, 44, "Join failed. %s"),
    (0x488c40, 14, PEER),
    (0x4866c8, 36, "The other player disconnected."),
    (0x4873f0, 20, "Link lost"),
    (0x487404, 28, "Players out of sync"),
];

const PROVIDER_STATUS: &[Caption] = &[
    (0x486b28, 8, "OK"),
    (0x486b00, 20, "Not signed in"),
    (0x486b14, 20, "Sign-in refused"),
    (0x486b38, 20, "CAPI missing"),
    (0x486b4c, 32, "No encryption support"),
    (0x486b6c, 32, "Security package missing"),
    (0x486b8c, 20, "Signing failed"),
    (0x486ba0, 24, "Encryption failed"),
    (0x486bb8, 20, "SSPI missing"),
    (0x486bcc, 28, "Authentication failed"),
    (0x486be8, 20, "Not registered"),
    (0x486bfc, 24, "Already registered"),
    (0x486c14, 28, "Provider already loaded"),
    (0x486c30, 20, "No lobby"),
    (0x486c44, 28, "Unknown application"),
    (0x486c60, 24, "No provider"),
    (0x486c78, 24, "Invalid interface"),
    (0x486c90, 20, "Game not running"),
    (0x486ca4, 24, "Launch failed"),
];

const SESSION_STATUS: &[Caption] = &[
    (0x486cbc, 24, "Buffer too large"),
    (0x486cd4, 16, "Aborted"),
    (0x486ce4, 16, "Canceled"),
    (0x486cf4, 20, "Unhandled event"),
    (0x486d08, 24, "Invalid priority"),
    (0x486d20, 20, "Cancel failed"),
    (0x486d34, 24, "Unknown message"),
    (0x486d4c, 24, "Connection lost"),
    (0x486d64, 20, "Connecting"),
    (0x486d78, 24, "Wrong password"),
    (0x486d90, 20, "Closed to joins"),
    (0x486da4, 20, "Not initialized"),
    (0x486db8, 20, "Session lost"),
    (0x486dcc, 20, "Player lost"),
    (0x486de0, 28, "Server start failed"),
    (0x486dfc, 20, "User canceled"),
    (0x486e10, 12, "Busy"),
    (0x486e1c, 20, "Unavailable"),
    (0x486e30, 16, "Timed out"),
    (0x486e40, 20, "Send too large"),
    (0x486e54, 20, "No games"),
    (0x486e68, 16, "No players"),
    (0x486e78, 24, "No name server"),
    (0x486e90, 20, "No messages"),
    (0x486ea4, 20, "No connection"),
];

const REQUEST_STATUS: &[Caption] = &[
    (0x486eb8, 16, "No features"),
    (0x486ec8, 20, "Invalid group"),
    (0x486edc, 20, "Invalid player"),
    (0x486ef0, 20, "Invalid object"),
    (0x486f04, 20, "Invalid flags"),
    (0x486f18, 16, "Exception"),
    (0x486f28, 28, "Capabilities pending"),
    (0x486f44, 24, "Session setup failed"),
    (0x486f5c, 24, "Player setup failed"),
    (0x486f74, 24, "Group setup failed"),
    (0x486f8c, 20, "Cannot add player"),
    (0x486fa0, 24, "Buffer too small"),
    (0x486fb8, 20, "Players active"),
    (0x486fcc, 20, "Access denied"),
    (0x486fe0, 28, "Already initialized"),
    (0x486ffc, 20, "Invalid arguments"),
    (0x487010, 20, "Out of memory"),
    (0x487024, 16, "General error"),
    (0x487034, 20, "No interface"),
    (0x487048, 20, "Unsupported"),
    (0x48705c, 16, "Pending"),
];

pub(super) const RESULTS: &[Caption] = &[
    (0x4873e4, 12, "W I N N E R"),
    (0x4873d8, 12, "L O S E R"),
    // The board replaces bytes six and seven with the level number.
    (0x4873cc, 12, "LEVEL 10"),
    (0x4873c4, 8, "Created"),
    (0x4873b8, 12, "Destroyed"),
    (0x4873b0, 8, "Claimed"),
    (0x4873a8, 8, "Deaths"),
    (0x4873a0, 8, "Kills"),
    (0x487398, 8, "Tanks"),
    (0x487390, 8, "Jets"),
    (0x487380, 16, "Dreadnoughts"),
    (0x48736c, 20, "Flying Fortresses"),
    (0x487364, 8, "Turrets"),
    (0x487350, 20, "Outposts Claimed"),
    (0x487348, 8, "Walkers"),
    (0x487338, 16, "Current Points"),
    (0x487328, 16, "Points Scored"),
    (0x48731c, 12, "Total Time"),
    (0x487310, 12, "First Death"),
    (0x487300, 16, "First Outpost"),
    (0x4872f0, 16, "Time as Walker"),
    (0x4872dc, 20, "Time as Hovercraft"),
    (0x487234, 32, QUIT),
    (
        0x487254,
        72,
        "\x13MAP\x12 to continue or \x13CAMERA\x12 to quit",
    ),
    (
        0x48729c,
        64,
        "\x13MAP\x12 to replay or \x13CAMERA\x12 to quit",
    ),
];

const GROUPS: &[&[Caption]] = &[
    EQUIPMENT,
    SETTINGS,
    CONTROLS,
    PROFILE,
    NETWORK,
    PROVIDER_STATUS,
    SESSION_STATUS,
    REQUEST_STATUS,
    RESULTS,
];

impl World<'_> {
    pub fn language(&mut self) {
        for &group in GROUPS {
            for &(slot, width, caption) in group {
                self.text(slot, width, caption);
            }
        }
    }
}

#[cfg(test)]
#[test]
fn captions_fit_their_writable_slots() {
    for &group in GROUPS {
        for &(slot, width, caption) in group {
            assert!(caption.len() < width as usize, "{slot:x}: {caption}");
            assert!(!caption.as_bytes().contains(&0));
        }
    }
}

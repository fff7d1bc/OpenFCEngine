//! Build the two home panels, shared weapon selector and both mission maps.
//! The row count and current choice are separate 16-bit fields. A button
//! has the same picture row as a decoration, with an action and an ID.
use super::{World, captions};
use crate::{
    mainmenu::layout,
    menu::{self, command},
    mission::loadout,
    profile::progress,
};
const HOME: u32 = 0x4879b8;
const LINKED: u32 = 0x487ac8;
const LEFT: u32 = 0x488148;
const RIGHT: u32 = 0x488170;
const EMPTY: u32 = 0x488198;
const LEVEL_PANEL: u32 = 0x4888a0;
const ASSAULT_PANEL: u32 = 0x488768;
const CAMPAIGN_PANEL: u32 = 0x48878c;
const CARDS: u32 = 0x487af0;
const ICONS: u32 = 0x487b80;
const DIFFICULTY: u32 = 0x487bc8;
const AMMO: u32 = 0x487bd8;
const STATUS: u32 = 0x487c38;
const ARROWS: u32 = 0x487e08;
const FACE: u32 = 16;

// Atlas IDs select the background, normal and pressed graphics. An empty
// third (hover) picture inherits the normal one.
struct Panel {
    origin: [u32; 2],
    background: u32,
    buttons: (u32, u32),
    rows: (u32, u32),
    backing: u32,
    caption: u32,
}

impl World<'_> {
    fn panel(&mut self, slot: u32, panel: Panel) {
        let [x, y] = panel.origin;
        self.words(
            slot,
            &[
                x,
                y,
                panel.background,
                panel.buttons.0,
                panel.buttons.1,
                panel.rows.0,
                panel.rows.1,
                panel.backing,
                panel.caption,
            ],
        );
    }

    fn row(&mut self, key: u32, pos: [u32; 2], pictures: u32, count: u16, animated: bool) {
        self.words(key, &[pos[0], pos[1], pictures]);
        self.half(key + menu::COUNT, count);
        self.word(key + menu::FLAGS, if animated { 2 } else { 0 });
    }

    fn button(&mut self, base: u32, id: u32, pos: [u32; 2], faces: u32, command: u32) -> u32 {
        let button = base + layout::BUTTON * id;
        self.word(button, id);
        self.row(button + menu::BUTTON_ROW, pos, faces, 1, false);
        self.word(button + menu::COMMAND, command);
        button
    }

    pub(super) fn home(&mut self) {
        use command::*;
        const ACTIONS: [([u32; 2], u32, u32); 13] = [
            ([68, 32], 82, NEW),
            ([68, 62], 63, LOAD),
            ([68, 92], 135, SAVE),
            ([68, 147], 43, HOST),
            ([68, 177], 50, JOIN),
            ([68, 229], 92, SETTINGS),
            ([68, 259], 35, HELP),
            ([68, 289], 98, QUIT),
            ([465, 62], 76, PLAYERS),
            ([465, 32], 69, MODE),
            ([275, 291], 7, BRIEFING),
            ([420, 291], 130, START),
            ([68, 147], 174, LEAVE),
        ];
        self.bytes(0x4875e0, &[1]);
        self.bytes(0x4875e4, &[1]);
        self.word(0x4876a8, 66); // initial animation countdown in ms
        self.words(0x4876b0, &[86, 16, 1, 2]);
        for (page, buttons, rows, actions) in [
            (
                HOME,
                layout::MAIN,
                0x4876c0,
                &[0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11][..],
            ),
            (LINKED, 0x487a18, 0x4879e0, &[12, 5, 9, 11][..]),
        ] {
            self.row(rows, [290, 32], 0x4876b0, 2, false);
            self.row(rows + menu::ROW_BYTES, [290, 62], 0x4876b8, 2, false);
            for (id, &index) in actions.iter().enumerate() {
                let (pos, picture, action) = ACTIONS[index];
                let faces = if action == LEAVE {
                    0x487a08
                } else {
                    0x4876e8 + FACE * index as u32
                };
                if page == HOME || action == LEAVE {
                    self.words(
                        faces,
                        &[picture, picture + if action == START { 2 } else { 1 }],
                    );
                }
                self.button(buttons, id as u32, pos, faces, action);
            }
            self.panel(
                page,
                Panel {
                    origin: [0, 0],
                    background: 65,
                    buttons: (buttons, actions.len() as u32),
                    rows: (rows, 2),
                    backing: 0,
                    caption: 0,
                },
            );
        }
    }

    pub(super) fn equipment(&mut self) {
        // (weapon ID, icon, card, first campaign stage) in caption order.
        // Each selector has its own order. Codes 4 and 17 are unused.
        let weapons = [
            (0, 74, 75, 0),
            (1, 56, 57, 4),
            (2, 22, 23, 1),
            (3, 20, 21, 7),
            (5, 123, 101, 0),
            (16, 37, 40, 0),
            (18, 13, 14, 1),
            (19, 39, 45, 3),
            (20, 24, 25, 6),
            (21, 52, 53, 0),
            (32, 78, 79, 0),
            (33, 88, 89, 3),
            (34, 143, 73, 2),
            (35, 137, 124, 5),
            (36, 28, 29, 0),
        ];
        for (i, (id, icon, card, first)) in weapons.into_iter().enumerate() {
            let bank = i / 5;
            let position = loadout::MENU_ROWS[bank]
                .iter()
                .position(|&n| n == id)
                .unwrap();
            self.words(0x486298 + 8 * i as u32, &[id, captions::EQUIPMENT[i].0]);
            self.bytes(
                loadout::pa_slot(bank, position),
                &[u8::from(loadout::stock_pa(bank, position))],
            );
            let index = (5 * bank + position) as u32;
            for stage in 0..=progress::CAMPAIGN.len() as u32 {
                self.bytes(0x487620 + 15 * stage + index, &[u8::from(stage >= first)]);
            }
            let offset = 24 * bank as u32 + 4 * position as u32;
            self.word(ICONS + offset, icon);
            self.word(CARDS + offset, card);
            self.word(CARDS + 72 + offset, card);
        }
        // Three eight-frame ammunition loops, followed by difficulty and status.
        self.words(AMMO, &[87, 129, 160, 161, 162, 163, 164, 165]);
        self.words(AMMO + 32, &[166, 167, 168, 169, 170, 171, 172, 173]);
        self.words(AMMO + 64, &[159, 153, 154, 155, 156, 157, 158, 152]);
        self.words(DIFFICULTY, &[17, 84, 19]);
        self.words(STATUS, &[144, 145, 146]);

        for (i, normal) in [32, 48, 127, 30, 46, 125, 3, 5].into_iter().enumerate() {
            self.words(ARROWS + FACE * i as u32, &[normal, normal + 1]);
        }
        self.loadout(0, LEFT, command::GEAR_ONE, command::DIFFICULTY_ONE);
        self.loadout(1, RIGHT, command::GEAR_TWO, command::DIFFICULTY_TWO);
    }

    fn loadout(&mut self, player: u32, page: u32, gear: u32, difficulty: u32) {
        let rows = layout::loadout(player);
        let buttons = layout::GEAR_BUTTONS + layout::GEAR as u32 * layout::BUTTON * player;
        let dx = 326 * player;
        let stride = menu::ROW_BYTES;
        for bank in 0..3 {
            let y = 333 + 49 * bank;
            let icon = rows + stride * bank;
            self.row(icon, [dx + 104, y], ICONS + 24 * bank, 5, false);
            self.row(
                icon + 3 * stride,
                [dx + 176, y - 2],
                CARDS + 72 * player + 24 * bank,
                5,
                false,
            );
            self.row(
                icon + 7 * stride,
                [dx + 154, y + 11],
                AMMO + 32 * bank,
                8,
                true,
            );
            // Reset redraws from one pixel above the resting icon.
            let slot = 3 * player + bank;
            self.word(0x488958 + 4 * slot, dx + 104);
            self.word(0x488970 + 4 * slot, y - 1);
            self.word(0x488988 + 4 * slot, icon);
            for down in 0..2 {
                let id = bank + 3 * down;
                self.button(
                    buttons,
                    id,
                    [dx + 153, y + 31 * down],
                    ARROWS + FACE * id,
                    gear,
                );
            }
        }
        self.row(rows + 6 * stride, [dx + 18, 453], DIFFICULTY, 3, false);
        self.row(rows + 10 * stride, [dx + 6, 330], STATUS, 3, true);
        self.button(buttons, 6, [dx + 83, 453], ARROWS + 7 * FACE, difficulty);
        self.button(buttons, 7, [dx + 3, 453], ARROWS + 6 * FACE, difficulty);
        self.panel(
            page,
            Panel {
                origin: [320 * player, 324],
                background: 66 + player,
                buttons: (buttons, layout::GEAR as u32),
                rows: (rows, 11),
                backing: 0,
                caption: 1 + player,
            },
        );
    }

    pub(super) fn missions(&mut self) {
        // (preview, loading image, title index, title art, marker art, position).
        // Atlas title order differs from both file and mission order.
        type District = (&'static str, &'static str, u32, u32, u32, [u32; 2]);
        const MAPS: [District; 14] = [
            ("slim", "Slim", 0, 91, 90, [321, 145]),
            ("jungle", "ConF", 1, 138, 139, [490, 171]),
            ("hk", "Hk", 2, 41, 42, [419, 136]),
            ("ovmp", "OVMP", 3, 140, 142, [443, 230]),
            ("mp", "", 4, 11, 12, [484, 97]),
            ("joke", "Jk", 5, 9, 10, [342, 165]),
            ("griff", "Grf", 1, 26, 27, [442, 97]),
            ("zuma", "Cuc", 0, 150, 151, [376, 103]),
            ("walka", "Maw", 4, 55, 61, [425, 182]),
            ("venice", "OV", 6, 140, 142, [443, 230]),
            ("hell", "Hg", 2, 38, 34, [457, 148]),
            ("studio", "UN", 3, 133, 134, [472, 198]),
            ("space", "LAX1", 5, 58, 59, [395, 208]),
            ("lbeach", "Lb", 7, 60, 62, [489, 230]),
        ];
        let mut files = 0x488bd0;
        let mut briefing = 0;
        self.word(0x4881f8, 18);
        self.words(0x488488, &[80, 81]);
        for (campaign, archives, page, buttons, background) in [
            (
                false,
                &progress::ASSAULT[..],
                ASSAULT_PANEL,
                layout::ASSAULT,
                72,
            ),
            (
                true,
                &progress::CAMPAIGN[..],
                CAMPAIGN_PANEL,
                layout::CAMPAIGN,
                71,
            ),
        ] {
            let first = if campaign { progress::ASSAULT.len() } else { 0 };
            let rows = menu::titles(campaign);
            let count = archives.len() as u32;
            let backing = 0x4883a0 + 4 * u32::from(campaign);
            let titles = 0x4881c0 + 4 * first as u32;
            self.word(backing, background);
            self.row(rows, [305, 269], titles, count as u16, false);
            self.row(rows + menu::ROW_BYTES, [305, 256], 0x4881f8, 1, false);
            for (index, archive) in archives.iter().enumerate() {
                let (preview, loading, title, picture, marker, pos) = MAPS[first + index];
                // The last two Assault markers swap slots on the atlas.
                let marker_slot = if !campaign && index >= 4 {
                    title ^ 1
                } else {
                    title
                };
                let faces = 0x4883a8 + FACE * (first as u32 + marker_slot);
                self.word(titles + 4 * title, picture);
                self.words(faces, &[0, marker]);
                let id = index as u32;
                let button = self.button(buttons, id, pos, faces, command::MAP);
                self.word(button + 4, 4);
                let initial = if campaign { 0 } else { 1 }; // Griffith Park and Urban Jungle
                self.word(button + menu::STATE, u32::from(id == initial));
                self.bytes(button + menu::BACKING, &[1]);
                let archive = self.prepend(&mut files, archive);
                if campaign {
                    briefing = self.format_label(&mut files, format_args!("brief{}.mpg", id + 1));
                } else if index == 0 {
                    briefing = self.prepend(&mut files, "multibrf.mpg");
                }
                let preview = self.format_label(&mut files, format_args!("po_{preview}.mpg"));
                let load = if loading.is_empty() {
                    self.prepend(&mut files, "Load.bmp")
                } else {
                    self.format_label(&mut files, format_args!("Ld{loading}.bmp"))
                };
                let record = menu::map_row(campaign, id);
                self.words(record, &[id, archive, briefing, preview, load]);
                self.half(record + 20, title as u16);
            }
            let movie = self.button(buttons, count, [300, 98], 0x488488, command::OUTRO);
            self.half(movie + menu::BUTTON_ROW + menu::COUNT, 2);
            self.panel(
                page,
                Panel {
                    origin: [296, 95],
                    background,
                    buttons: (buttons, count + 1),
                    rows: (rows, 2),
                    backing,
                    caption: 0,
                },
            );
        }
    }

    pub(super) fn page_layouts(&mut self) {
        let buttons = layout::LEVELS;
        for (side, (x, y, arrow, art)) in [(394, 453, 416, 5), (335, 348, 329, 3)]
            .into_iter()
            .enumerate()
        {
            let side = side as u32;
            let list = 0x4887b0 + 40 * side;
            // Each atlas strip stores level 10 between levels 1 and 2.
            self.words(
                list,
                &[0, 2, 3, 4, 5, 6, 7, 8, 9, 1].map(|i| 103 + 10 * side + i),
            );
            self.row(
                menu::LEVEL + menu::ROW_BYTES * side,
                [x, y],
                list,
                10,
                false,
            );
            let faces = menu::LEVEL + 2 * menu::ROW_BYTES + side * FACE;
            self.words(faces, &[art, art + 1]);
            let button = self.button(buttons, side, [arrow, 453], faces, command::LEVEL);
            self.bytes(button + menu::BACKING, &[1]);
        }
        self.panel(
            LEVEL_PANEL,
            Panel {
                origin: [320, 324],
                background: 68,
                buttons: (buttons, 2),
                rows: (menu::LEVEL, 2),
                backing: 0,
                caption: 0,
            },
        );
        self.panel(
            EMPTY,
            Panel {
                origin: [320, 324],
                background: 15,
                buttons: (0, 0),
                rows: (0, 0),
                backing: 0,
                caption: 0,
            },
        );
        for (i, (home, right, map)) in [
            (HOME, EMPTY, CAMPAIGN_PANEL),
            (HOME, RIGHT, CAMPAIGN_PANEL),
            (HOME, LEVEL_PANEL, ASSAULT_PANEL),
            (HOME, RIGHT, ASSAULT_PANEL),
            (LINKED, RIGHT, ASSAULT_PANEL),
            (LINKED, RIGHT, CAMPAIGN_PANEL),
        ]
        .into_iter()
        .enumerate()
        {
            self.words(layout::CW_SOLO + 24 * i as u32, &[home, LEFT, right, map]);
        }
        self.word(0x488954, 10);
    }
}

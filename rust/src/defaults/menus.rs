//! Writable tables shared with the front end, settings, and results display.
use super::{KEYBOARD, UNKNOWN, World, captions};

const ACCEPT: u32 = 0x48666c;
const CANCEL: u32 = 0x486664;

impl World<'_> {
    pub fn menus(&mut self) {
        self.dialogs();
        self.display_modes();
        self.file_formats();
        self.results();
        self.home();
        self.equipment();
        self.missions();
        self.page_layouts();
    }

    fn bindings(&mut self, base: u32, pairs: &[(u32, u32)]) {
        for (i, &(control, label)) in pairs.iter().enumerate() {
            self.words(base + 8 * i as u32, &[control, label]);
        }
    }

    // IDs are local to the panel. In particular 1112 is brightness in the
    // display dialog and accepts a save in the slot dialog.
    fn dialogs(&mut self) {
        self.bindings(
            0x486040,
            &[
                (1120, 0x486698),
                (1150, 0x486694),
                (1153, 0x486690),
                (1121, 0x486680),
                (1123, 0x486670),
                (1104, ACCEPT),
                (1105, CANCEL),
            ],
        );
        self.bindings(
            0x486078,
            &[
                (1025, 0x486658),
                (1154, 0x48664c),
                (1135, 0x486634),
                (1136, 0x486634),
                (1024, 0x486624),
                (1036, 0x486614),
                (1039, 0x486608),
                (1045, 0x4865fc),
                (1048, 0x4865f0),
                (1051, 0x4865e0),
                (1054, 0x4865d0),
                (1046, 0x4865c8),
                (1050, 0x4865bc),
                (1029, 0x4865ac),
                (1057, 0x4865a0),
                (1060, 0x486594),
                (1062, 0x48658c),
                (1063, 0x486580),
                (1027, ACCEPT),
                (1028, CANCEL),
            ],
        );
        self.bindings(
            0x486118,
            &[
                (1130, KEYBOARD),
                (1131, 0x486560),
                (1132, 0x486550),
                (1133, ACCEPT),
                (1134, CANCEL),
            ],
        );
        self.bindings(
            0x486140,
            &[
                (1155, 0x486540),
                (1110, 0x486520),
                (1012, 0x486514),
                (1014, 0x486500),
                (1111, 0x4864ec),
                (1099, 0x4864d0),
                (1100, 0x4864c8),
                (1001, ACCEPT),
                (1002, CANCEL),
                (1125, 0x4864b8),
                (1013, 0x4864ac),
                (1112, 0x486498),
                (1127, 0x486494),
                (1128, 0x486690),
            ],
        );
        self.bindings(
            0x4861b0,
            &[
                (1138, 0x486488),
                (1137, 0x48647c),
                (1139, 0x4864c8),
                (1140, 0x486470),
            ],
        );
        self.bindings(0x4861d0, &[(1112, ACCEPT), (1113, CANCEL)]);
        self.bindings(
            0x4861e0,
            &[
                (1156, 0x486460),
                (1151, 0x486454),
                (1152, 0x486448),
                (1143, 0x486434),
                (1146, 0x48642c),
                (1147, CANCEL),
                (1158, 0x486418),
            ],
        );
        self.bindings(
            0x486218,
            &[
                (1157, 0x486460),
                (1150, 0x486400),
                (1152, 0x486448),
                (1144, 0x486434),
                (1139, 0x4863f8),
                (1140, CANCEL),
            ],
        );
    }

    fn display_modes(&mut self) {
        self.bytes(0x486248, &[1]); // stay in the application until Quit
        self.word(0x48624c, 1);
        for (i, (driver, cpu)) in [
            (0x4863ec, 0x4863d4),
            (0x4863e4, 0x4863cc),
            (0x4863e0, 0x4863c0),
        ]
        .into_iter()
        .enumerate()
        {
            let i = i as u32;
            self.words(0x486250 + 12 * i, &[driver, i]);
            self.words(0x486278 + 8 * i, &[cpu, i]);
        }
        self.bytes(0x486264, &[1]); // Glide
        self.bytes(0x486271, &[1]); // Direct3D
        self.word(0x486274, 3);
        self.word(0x486290, u32::MAX); // no input profile
        let mut end = UNKNOWN;
        for (i, width) in [320, 400, 480, 512, 640, 800, 960, 1024, 1120, 1280, 1600]
            .into_iter()
            .enumerate()
        {
            // 4:3 modes. The display probe fills bytes 12..19 at runtime.
            let height = width * 3 / 4;
            self.words(0x487080 + 20 * i as u32, &[width, height, 16]);
            self.format_label(&mut end, format_args!("{width}x{height}"));
        }
    }

    fn file_formats(&mut self) {
        for (key, value) in [
            (0x4863ec, "Software"),
            (0x486794, "rt"),
            (0x4867d4, "rb"),
            (0x4867d8, "%s\\save.cfg"),
            (0x4867e4, "wb"),
            (0x4866f4, "  %s"),
            (0x4866fc, "* %s"),
            (0x486b30, "0x%08X"),
            (0x487420, "%02d"),
            (0x487428, "%ld"),
            (0x48742c, "%02ld:%02ld"),
            (0x488c50, "LdLax2.bmp"),
            (0x488c5c, "Lax2"),
            (0x488c80, "febmp.bin"),
        ] {
            self.text(key, value.len() as u32 + 1, value);
        }
    }

    fn results(&mut self) {
        // The last three strings occupy the slots in reverse prompt order.
        let (labels, prompts) = captions::RESULTS.split_at(22);
        for (i, (key, _, _)) in labels.iter().chain(prompts.iter().rev()).enumerate() {
            self.word(0x487160 + 4 * i as u32, *key);
        }
        self.word(0x4871c4, 0x487160);

        // Results scripts advance one column at a time. Caption indices
        // precede the spacing commands. Statistic keys begin at 64.
        const BLANK: u8 = 25;
        const GAP: u8 = 26;
        const END: u8 = 27;
        const STAT: u8 = 64;
        self.bytes(
            0x4871c8,
            &[
                BLANK, 8, 9, 10, 11, GAP, BLANK, 12, BLANK, GAP, 14, GAP, 13, 15, 16, GAP, 17, 18,
                19, 20, 21, END,
            ],
        );
        self.bytes(
            0x487210,
            &[
                BLANK,
                BLANK,
                BLANK,
                BLANK,
                BLANK,
                GAP,
                BLANK,
                BLANK,
                GAP,
                BLANK,
                BLANK,
                GAP,
                STAT + 12,
                STAT + 13,
                STAT + 14,
                GAP,
                STAT + 19,
                STAT + 15,
                STAT + 16,
                STAT + 17,
                STAT + 18,
                END,
            ],
        );
        // Unit counts alternate created and destroyed. The last row
        // reverses that order to show kills beside deaths.
        for (loss, heading, column, labels) in [
            (0, 0x4871e0, 0x487228, [3, 5, 7]),
            (1, 0x4871f0, 0x487200, [4, 4, 6]),
        ] {
            self.bytes(
                heading,
                &[
                    labels[0], BLANK, BLANK, BLANK, BLANK, GAP, labels[1], BLANK, GAP, labels[2],
                    END,
                ],
            );
            let first = STAT + loss;
            self.bytes(
                column,
                &[
                    BLANK,
                    first,
                    first + 2,
                    first + 4,
                    first + 6,
                    GAP,
                    BLANK,
                    first + 8,
                    GAP,
                    BLANK,
                    STAT + 11 - loss,
                    END,
                ],
            );
        }
    }
}

//! Defaults for camera profiles, terrain hazards and the on-screen indicators.
use super::World;
use core::f64::consts::{FRAC_PI_2, PI};

#[cfg(test)]
use self::testing::{atan, sin, sqrt};
#[cfg(not(test))]
use crate::defaults_ffi::{atan, sin, sqrt};
const STEP: i32 = 512; // one eighth of a turn
const FOLLOW: u16 = 330;
const UNIT: i32 = 4096;
const AUTO: i32 = -1;

const PROBE: u32 = 4;
const REGION: u32 = 8;
const FIXED_YAW: u32 = 2;
const RISE: u32 = 1;

impl World<'_> {
    pub fn geometry(&mut self) {
        self.math();
        // Costs by surface tag 6..15 for walkers and hovercraft. 255 is
        // fatal, zero skips the callback.
        self.bytes(0x48c290, &[16, 32, 16, 32, 255, 255, 8, 16, 1, 1]);
        self.bytes(0x48c29a, &[16, 32, 8, 16, 8, 16, 0, 0, 1, 1]);
        self.views();
        self.effects();
        self.display();
        self.terrain();
        self.settings();
    }

    pub fn math(&mut self) {
        // Q16 unit vector pointing along (2,4,1).
        let unit = 65536.0 / sqrt(21.0);
        self.words(0x48b7a8, &[2.0, 4.0, 1.0].map(|n| (n * unit + 0.5) as u32));
        // A 4096-phase turn needs just one quarter. Cosine indexes the same
        // Q15 samples in reverse. Round before the consumer doubles the value.
        for phase in 0..=1024u32 {
            let y = sin(FRAC_PI_2 * f64::from(phase) / 1024.0);
            self.half(0x48b8c8 + 2 * phase, (32768.0 * y + 0.5) as u16);
        }

        // Signed ratios can address across the wave, these fractions and the
        // transform. Their adjacency matters to the bearing lookup.
        for bit in 1..=16 {
            self.word(
                0x48c0cc + 4 * bit,
                (1_000_000_000 + (1 << (bit - 1))) >> bit,
            );
        }
        // Each chord spans 1/16 of the slope range. These measured offsets
        // in 2^-32 turns keep the interpolation error below 0.01 degrees.
        const ADJUST: [i32; 15] = [
            -66790, 64582, -27800, 64315, 38931, 100148, 113013, 110746, 109226, 112459, 113777,
            106415, 87659, 66493, 117673,
        ];
        for (i, adjustment) in ADJUST.into_iter().enumerate() {
            let sample = i as u32 + 1;
            let turn = atan(f64::from(sample) / 16.0) * (2147483648.0 / PI);
            self.word(
                0x48c110 + 4 * sample,
                ((turn + 0.5) as i32 + adjustment) as u32,
            );
        }
        self.word(0x48c150, 1 << 29);
        self.bytes(0x48c154, &[1]);
        for axis in 0..3 {
            self.word(0x48c158 + 16 * axis, 1 << 16);
        }

        // The zero and one entries start cleared with the page.
        let scores = &mut self.0[0xc188..0xc288];
        for n in 2..scores.len() {
            scores[n] = scores[n / 2].wrapping_add(1);
        }
    }

    fn camera(&mut self, slot: u32, yaw: i32, pitch: u16, height: i32, lift: i32, depth: i32) {
        let p = 0x48c2a8 + 20 * slot;
        self.half(p, yaw as u16);
        self.half(p + 2, pitch);
        self.word(p + 4, height as u32);
        self.words(p + 12, &[lift as u32, depth as u32]);
    }

    fn choices(&mut self, slot: u32, tag: u8, views: &[u8]) -> u32 {
        // Tag and length are independent. The first negative value ends a list.
        let p = 0x48c428 + 8 * slot;
        let mut row = [0xff; 8];
        row[0] = tag;
        row[1..=views.len()].copy_from_slice(views);
        self.bytes(p, &row);
        p
    }

    pub fn views(&mut self) {
        // During reset the player adjusts only the heights of the first nine.
        for (slot, (steps, pitch, height, lift, depth)) in [
            (0, FOLLOW, AUTO, 4, 0),
            (0, FOLLOW + 200, AUTO, 0, 2),
            (0, FOLLOW + 600, AUTO, 4, 2),
            (2, FOLLOW, AUTO, 4, 2),
            (6, FOLLOW, AUTO, 4, 2),
            (0, FOLLOW + 100, 0, 5, 0),
            (1, FOLLOW, AUTO, 4, 2),
            (7, FOLLOW, AUTO, 4, 2),
            (4, FOLLOW, AUTO, 4, 2),
        ]
        .into_iter()
        .enumerate()
        {
            self.camera(
                slot as u32,
                steps * STEP,
                pitch,
                height,
                lift * UNIT,
                depth * UNIT,
            );
        }
        // Preserve the signed yaw in the last steep view.
        for q in 0..4 {
            let yaw = (1 + 2 * q as i32) * STEP;
            self.camera(9 + q, (yaw + 2 * STEP) % (8 * STEP), 512, 11 * UNIT, 0, 0);
            self.camera(
                13 + q,
                if q == 3 { -STEP } else { yaw },
                768,
                9 * UNIT,
                0,
                0,
            );
        }
        self.camera(17, 0, 512, 11 * UNIT, 0, 0);
        self.camera(18, 0, 255, AUTO, 11 * UNIT / 2, 0);
        let normal = self.choices(0, 3, &[0, 1, 2]);
        let high = self.choices(1, 3, &[18, 0, 1, 2]);
        self.choices(2, 3, &[2]);
        let close = self.choices(3, 3, &[5, 2]);
        let left = self.choices(4, 4, &[6, 5, 2]);
        let right = self.choices(5, 4, &[7, 5, 2]);
        let behind = self.choices(6, 4, &[8, 5, 2]);
        let raised = self.choices(7, 4, &[1, 5, 2]);

        let elevated = PROBE | RISE;
        for (i, (choices, flags)) in [
            (normal, PROBE),
            (normal, PROBE | 1),
            (normal, PROBE | 2),
            (normal, PROBE | 3),
            (close, PROBE),
            (high, REGION),
            (high, REGION | FIXED_YAW),
            (left, elevated),
            (left, elevated | FIXED_YAW),
            (right, elevated),
            (right, elevated | FIXED_YAW),
            (normal, elevated),
            (normal, elevated | FIXED_YAW),
            (behind, elevated),
            (raised, elevated),
        ]
        .into_iter()
        .enumerate()
        {
            self.words(0x48c468 + 8 * i as u32, &[choices, flags]);
        }
    }

    fn effects(&mut self) {
        self.bytes(0x48c4e0, &[0, 127, 0, 0]); // initial beacon tint
        self.bytes(0x48c4e4, &[1, 2]); // sockets
        // Other player's arrow, four shaft corners and a triangular head.
        for (i, (x, z)) in [
            (-64, 0),
            (64, 0),
            (64, -128),
            (-64, -128),
            (-128, 0),
            (0, 128),
            (128, 0),
        ]
        .into_iter()
        .enumerate()
        {
            let p = 0x48c4e8 + 8 * i as u32;
            if x != 0 {
                self.half(p, x as u16);
            }
            if z != 0 {
                self.half(p + 4, z as u16);
            }
        }
        // Beam endpoint tints and widths, atlas UV, sheet and flags.
        self.words(0x48c520, &[0x7f7f7f00, 0x7f7f7f00, 64, 64]);
        self.bytes(0x48c530, &[207, 177, 226, 240]);
        self.words(0x48c534, &[9, 3]);
        self.bytes(
            0x48c540,
            &[215, 22, 227, 52, 229, 22, 240, 52, 242, 22, 254, 52],
        );
        self.words(0x48c568, &[9, 144, 84, 19, 64]);
        for frame in 0..4 {
            self.words(0x48c57c + 20 * frame, &[8, 25 * frame, 167, 25, 43]);
        }
        self.bytes(0x48c854, &[0, 255, 8, 8, 0, 12, 255, 12]); // hit feedback
    }

    fn display(&mut self) {
        let full = 300;
        self.words(0x48c550, &[full, full, (96 << 16) / full, full / 3]);
        self.bytes(0x48c560, &[2]);
        self.bytes(0x48c562, &[20, 14]);
        // Radar arrow and outline in half-resolution pixels. The two sides
        // exclude corner pixels already covered by the horizontal edges.
        for (i, n) in [24, -3, 30, 0, 24, 3].into_iter().enumerate() {
            self.half(0x48c5d0 + 2 * i as u32, n as u16);
        }
        for (i, rect) in [
            [2, 2, 56, 1],
            [2, 57, 56, 1],
            [2, 3, 1, 54],
            [57, 3, 1, 54],
            [3, 3, 54, 54],
        ]
        .into_iter()
        .enumerate()
        {
            for (j, n) in rect.into_iter().enumerate() {
                self.half(0x48c5e0 + 8 * i as u32 + 2 * j as u32, n);
            }
        }
        self.bytes(0x48c838, b"P");
    }

    fn settings(&mut self) {
        let mut end = 0x48b890;
        for (i, name) in [
            "Standard Camera",
            "Close-Up Camera",
            "Standard Side Camera",
            "Close-Up Side Camera",
            "Sky Camera",
            "Crowd Control Camera",
            "Crowd Control Side Camera",
        ]
        .into_iter()
        .enumerate()
        {
            let key = self.prepend(&mut end, name);
            self.word(0x48b7e0 + 4 * i as u32, key);
        }
        self.word(0x48b7fc, 0x48b7e0);
        self.word(0x48c890, u32::MAX); // no display selected
        self.text(0x48c8a0, 12, "Legal_e.bmp");
        self.text(0x48c8c4, 21, "Future Cop LAPD");
        self.text(0x48c8f8, 35, "\nNot enough memory to start.");
        self.text(0x48c91c, 5, "slim");
        self.text(0x48c95c, 4, "Ace");
    }
}

#[cfg(test)]
mod testing {
    pub fn atan(x: f64) -> f64 {
        x.atan()
    }
    pub fn sin(x: f64) -> f64 {
        x.sin()
    }
    pub fn sqrt(x: f64) -> f64 {
        x.sqrt()
    }
}

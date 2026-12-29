use super::*;
use Light::{Beacon, Burn, Electric, Flame, Flash, Glow, Laser, Trail, WideGlow};

const WHITE: u32 = 0x7f7f_7f00;
const HOT: u32 = 0x0080_ff00;
const GREEN: u32 = 0x0cff_0c00;
const ARC: u32 = 0x6060_6000;

#[test]
fn the_low_byte_is_not_colour_and_the_farther_reach_is_capped() {
    let mut q = Queue::new();
    q.emit(Glow, [0; 3], 4560, 0xff);
    q.emit(Glow, [0; 3], 0, WHITE);
    q.emit(Beacon, [0; 3], 0, 0x3ff);
    assert_eq!(q.pass.count, 0);
    q.emit(Glow, [0; 3], 4560, 0x4000_0000);
    q.emit(WideGlow, [0, 0, 2 * CELL], 1280, 0x2000);
    assert_eq!(q.pass.count, 2);
    let [a, b, ..] = q.pass.sources;
    assert!(a.rgb[2] > 0. && a.rgb[0] == 0.);
    assert!(b.rgb[0] > 0. && b.rgb[2] == 0. && b.reach < a.reach);
    q.clear();
    q.emit(Beacon, [0; 3], 0, 0x7f00);
    assert_eq!(q.pass.sources[0].rgb, [2.4, 0., 0.]);
    q.emit(Flash, [0, 0, 64], 0, WHITE);
    q.emit(Trail, [0, 0, 64], 0, 0x4040_4000);
    let source = q.pass.sources[0];
    assert_eq!(q.pass.count, 1);
    assert_eq!((source.kind, source.center[2]), (Flash, 64));
    let [r, g, b] = source.rgb;
    assert!(r > g && g > b && b > 0.);
    for i in 1..LIMIT as i32 {
        q.emit(
            Glow,
            [i * CELL, 0, 64],
            CELL,
            if i == 1 { 0x0808_0800 } else { WHITE },
        );
    }
    assert!(q.pass.full());
    let last = LIMIT as i32 * CELL;
    q.emit(Beacon, [last, 0, 64], 0, 0x0400_0000);
    assert_eq!(q.pass.sources[1].center[0], CELL);
    q.emit(WideGlow, [last, 0, 64], i32::MAX, WHITE);
    assert_eq!(q.pass.sources[1].center[0], last);
    assert_eq!(q.pass.sources[1].reach, 3.75 * TILE);
    let full = q.pass.sources;
    q.emit(Burn, [last + CELL, 0, 64], CELL, WHITE);
    q.emit(Flame, [last + CELL, 0, 64], 0, HOT);
    assert_eq!(q.pass.sources, full);
}

#[test]
fn flames_may_replace_flames_but_never_a_crossing_shot() {
    let mut q = Queue::new();
    q.emit(Trail, [0; 3], 0, 0x0030_8000);
    let shot = q.pass.sources[0];
    q.emit(Flame, [5200, 0, 0], 0, HOT);
    assert_eq!(q.pass.count, 2);
    assert_eq!(q.pass.sources[0], shot);
    q.emit(Flame, [5200, 0, 4096], 0, 0x003c_7800);
    assert_eq!(q.pass.count, 2);
    assert_eq!(q.pass.sources[1].center[2], 0);
    q.emit(Flame, [5200, 0, CELL], 0, HOT);
    q.emit(Burn, [-2 * CELL, 0, CELL], 0, WHITE);
    assert_eq!(q.pass.count, 3);
    q.emit(Burn, [-2 * CELL, 0, CELL], 4096, WHITE);
    q.emit(Burn, [-2 * CELL, 1600, CELL], 4096, 0x0020_4000);
    assert_eq!(q.pass.count, 4);
    assert_eq!(q.pass.sources[3].center[1], 0);
    assert!(q.pass.sources[3].reach > 2. * TILE);
}

#[test]
fn arcs_spread_from_the_first_brightest_segment_and_pulses_keep_their_tint() {
    let mut q = Queue::new();
    q.emit(Electric, [0; 3], 0, 0);
    assert_eq!(q.count, 0);
    for _ in 0..2 {
        q.emit(Electric, [0; 3], 0, ARC);
    }
    q.emit(Electric, [0, 0, 1024], 0, 0x2424_2400);
    q.emit(Electric, [0, 0, 3 * CELL], 0, ARC);
    q.emit(Electric, [2 * CELL, 0, 3 * CELL], 0, ARC);
    q.spread();
    assert_eq!((q.pass.count, q.count), (3, 0));
    let [a, b, c, ..] = q.pass.sources;
    assert_eq!((a.center, a.kind), ([0; 3], Electric));
    assert!(a.rgb[0] > 0. && a.rgb[0] == a.rgb[2]);
    assert_eq!((b.center[0], c.center[2]), (2 * CELL, 3 * CELL));
    q.clear();
    q.emit(Laser, [2 * CELL, 0, 3 * CELL], 0, GREEN);
    q.emit(Laser, [6 * CELL, 0, 3 * CELL], 0, 0x0808_ff00);
    q.pulses();
    assert_eq!((q.pass.count, q.shots.count), (2, 0));
    let [a, b, ..] = q.pass.sources;
    assert_eq!((a.kind, b.kind), (Laser, Laser));
    assert!(a.rgb[1] > a.rgb[0] && a.rgb[0] == a.rgb[2]);
    assert!(b.rgb[0] > b.rgb[1] && b.rgb[1] == b.rgb[2]);
    assert!(a.reach + b.reach < 4. * TILE);
    q.pass.count = 0;
    q.pulses();
    q.spread();
    assert_eq!(q.pass.count, 0);
}

#[test]
fn pulse_before_arc_priority_is_independent_of_draw_order() {
    for reverse in [false, true] {
        let mut q = Queue::new();
        for step in [false, true] {
            if step == reverse {
                for i in 0..32 {
                    q.emit(Electric, [i * CELL / 2, 0, 0], 0, ARC);
                }
            } else {
                for i in 1..=9 {
                    q.emit(
                        if i == 1 { Trail } else { Glow },
                        [-i * CELL, 0, 0],
                        1024,
                        0x0808_0800,
                    );
                }
                q.emit(Laser, [-9 * CELL, 0, 0], 0, GREEN);
                q.emit(Laser, [0; 3], 0, GREEN);
            }
        }
        let before = q.pass.sources;
        q.pulses();
        q.spread();
        assert_eq!(
            (q.pass.count as usize, q.count, q.shots.count),
            (LIMIT, 0, 0)
        );
        assert_eq!(before[..9], q.pass.sources[..9]);
        assert_eq!(q.pass.sources[9].kind, Laser);
        assert_eq!(q.pass.sources[10].kind, Electric);
        assert_eq!(q.pass.sources[10].center[0], 0);
        assert_eq!(q.pass.sources[11].center[0], 31 * CELL / 2);
    }
}

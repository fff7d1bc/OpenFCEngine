//! Arithmetic limits important to movement, targeting and rendering. The
//! integer identities are independent of the implementation under test.
use super::*;
use crate::records::fixture;

#[test]
fn squared_bounds_cover_exact_roots_and_their_neighbours() {
    fn check(n: u32) {
        let s = u64::from(root_q16(n));
        let area = u64::from(n) << 16;
        assert!(s * s <= area && (s + 1) * (s + 1) > area);
    }
    for n in 0u32..=65535 {
        let square = n * n;
        assert_eq!(root_q16(square), n << 8);
        check(square.wrapping_sub(1));
        check(square + 1);
        check(n.wrapping_mul(0x9e3779b9));
    }
}

#[test]
fn the_packed_table_brackets_all_reciprocal_roots() {
    fixture(0x4a0000, 65536, |r| {
        const TABLE: u32 = 0x4a5000;
        begin_roots(r, |bytes| {
            assert_eq!(bytes, 2048);
            TABLE
        });
        for i in 0u32..1024 {
            let code = r.u16(TABLE + 2 * i);
            let shift = code & 31;
            let mantissa = u64::from(code >> 5);
            let area = u64::from(u32::MAX / i.max(1)) << 16;
            let lower = mantissa << shift;
            let upper = (mantissa + 1) << shift;
            assert!(mantissa >= 1024 && (9..=13).contains(&shift));
            assert!(lower * lower <= area && area < upper * upper);
            assert_eq!(inverse_root(r, i as i32), lower as i32);
            if i >= 256 {
                for step in 1..=11 {
                    if i <= (i32::MAX as u32 >> (2 * step)) {
                        assert_eq!(
                            inverse_root(r, (i << (2 * step)) as i32),
                            (lower >> step) as i32
                        );
                    }
                }
            }
        }
        let lo = i32::MIN;
        let hi = i32::MAX;
        for (v, want) in [
            ([1, 0, 0], [65504, 0, 0]),
            ([-1, 0, 0], [-65504, 0, 0]),
            ([0, 32768, 32768], [0, 46336, 46336]),
            ([-100, 51, -1], [-58400, 29784, -584]),
            ([196608, -262144, 0], [39312, -52416, 0]),
            ([65536, -65537, 3], [46336, -46337, 2]),
            ([lo, 0, 0], [-65504, 0, 0]),
            ([0, lo, 0], [0, lo, 0]),
            ([0, 0, lo], [0, 0, lo]),
            ([hi, lo, 1], [46367, -46368, 0]),
            ([lo; 3], [-37824; 3]),
        ] {
            assert_eq!(normalize(r, v), want, "{v:?}");
        }
    });
}

#[test]
fn signed_products_floor_before_the_sum_and_banks_decay_one_step_at_a_time() {
    for (x, y) in scalar_samples() {
        let floor = (i64::from(x) * i64::from(y)).div_euclid(65536);
        assert_eq!(product(x, y), floor as i32);
    }
    assert_eq!(dot([1; 3], [-1; 3]), -3);
    assert_eq!(dot([i32::MAX; 3], [65536; 3]), i32::MAX - 2);
    let next = smooth([4000, -35, -7000], [6144, 3072, -3072]);
    assert_eq!(next, [4536, 741, -6018]);
    assert_eq!(smooth(next, [0; 3]), [3402, 555, -4514]);
    assert_eq!(distance3([-100, 51, -1]), 113);
    assert_eq!(distance2(-100, -100), 141);
}

#[test]
fn map_and_attachment_quarter_turns_apply_roll_on_opposite_sides() {
    fn turn(mut v: Vec3, axis: usize, steps: i32) -> Vec3 {
        for _ in 0..steps {
            let [x, y, z] = v;
            v = match axis {
                0 => [x, -z, y],
                1 => [z, y, -x],
                _ => [-y, x, z],
            };
        }
        v
    }
    fixture(0x480000, 65536, |r| {
        r.set_u16(0x48b8c8 + 2048, 32768);
        for yaw in 0..4 {
            for pitch in 0..4 {
                for roll in 0..4 {
                    let map = world_axes(r, yaw << 10, pitch << 10, roll << 10);
                    let part = attachment_axes(r, yaw << 10, pitch << 10, roll << 10);
                    let sweep = |v| turn(turn(v, 0, pitch), 1, yaw);
                    for i in 0..3 {
                        let mut v = [0; 3];
                        v[i] = 65536;
                        assert_eq!(map[i], sweep(turn(v, 2, roll)));
                        assert_eq!(part[i], turn(sweep(v), 2, roll));
                    }
                }
            }
        }
    });
}

use super::*;
use crate::{records::fixture, weapons::tests::Delivery};

#[test]
fn all_socket_bytes_and_actions_select_their_own_endpoint() {
    fixture(0x480000, 0xa0000, |r| {
        let actor = Actor::at(0x490000).unwrap();
        let other = Actor::at(0x491000).unwrap();
        let weapon = 0x492000;
        let config = 0x493000;
        let custom = 0x494000;
        r.set_u32(weapon, config);
        r.set_u8(custom + 4, 0x58);
        let host = Delivery::default();
        for index in 0..=u8::MAX {
            let code = u32::from(index);
            r.set_u8(config, index);
            r.set_u8(config + SOURCE_EFFECT, index);
            r.set_u8(custom + 30, index);
            for (source, base) in [
                (Source::Player, 0x511000),
                (Source::Actor(weapon), 0x510c00),
            ] {
                r.set_u32(base + 4 * code, custom);
                assert_eq!(source.definition(r, config), (index != 0).then_some(custom));
                r.set_u32(base + 4 * code, 0);
                for key in [None, Some(custom)] {
                    let mut beam = Beam::new(r, [0; 3], config, key);
                    beam.aim(r, &host, source, config, actor, None);
                    assert!(!beam.show_hit);
                    beam.aim(r, &host, source, config, actor, Some(other));
                    let scatter = if key.is_some() {
                        index > 3
                    } else {
                        matches!(source, Source::Actor(_)) || index != SEGMENT
                    };
                    assert_eq!(beam.show_hit, scatter);
                }
            }
        }
    });
}

#[test]
fn every_signed_radius_and_rounded_reach_boundary() {
    fixture(0x490000, 0x10000, |r| {
        let target = Actor::at(0x490000).unwrap();
        let config = 0x491000;
        let custom = 0x492000;
        let source = Source::Actor(0x493000);
        r.set_u32(
            target.shape().key() + crate::contacts::VOLUME_RADIUS,
            0x10001,
        );
        for size in i16::MIN..=i16::MAX {
            let n = i32::from(size);
            r.set_u16(target.shape().key() + crate::contacts::RADIUS, size as u16);
            r.set_u16(custom + 52, size as u16);
            r.set_u16(config + SPREAD, 0);
            let half = n.div_euclid(2);
            assert_eq!(source.radius(r, config, None, target), half);
            let effect = if n < 0 { half } else { n * 16 };
            assert_eq!(source.radius(r, config, Some(custom), target), effect);
            r.set_u16(config + SPREAD, size as u16);
            assert_eq!(source.radius(r, config, Some(custom), target), n);
            assert_eq!(
                Source::Player.radius(r, config, Some(custom), target),
                if n < 0 { 32768 } else { n * 16 }
            );
            let limit = n * n / 4096 * 16;
            for square in [
                limit - 1,
                limit,
                limit + 1,
                limit + 15,
                limit + 16,
                i32::MAX,
                i32::MIN,
            ] {
                assert_eq!(beyond(square, size), square >= limit + 16);
            }
        }
    });
}

#[test]
fn planar_scatter_wraps_before_scaling_but_the_radius_uses_full_products() {
    let v = [
        0i32,
        1,
        -1,
        3,
        -5,
        8191,
        16384,
        -32769,
        65534,
        65536,
        -65536,
        0x12345678,
        i32::MAX,
        i32::MIN,
        i32::MIN + 1,
    ];
    let coarse = |a: i32, b: i32| {
        let first = i64::from(a).div_euclid(4);
        let plane = i64::from(b).div_euclid(4);
        ((first * plane) as i32).div_euclid(4096)
    };
    for radius in v {
        for (i, &x) in v.iter().enumerate() {
            let y = v[(i + 1) % v.len()];
            let product = (i64::from(x).div_euclid(16) * i64::from(radius)) as i32;
            assert_eq!(forward(x, radius), product.div_euclid(256));
            for (j, &plane) in v.iter().enumerate() {
                let z = v[(j + 2) % v.len()];
                let expected = [coarse(x, plane), coarse(y, plane), z]
                    .map(|n| (i64::from(n) * i64::from(radius)).div_euclid(65536) as i32);
                assert_eq!(scatter(radius, (x, y), (z, plane)), expected);
            }
        }
    }
}

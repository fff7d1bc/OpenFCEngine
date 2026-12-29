use super::*;
use crate::records::fixture;

#[test]
fn all_bindings_poll_in_player_order_with_shared_escape() {
    fixture(0x480000, 0xa0000, |r| {
        let scan = [0, 1, 2, 3, 4, 12, 6, 7, 5, 8, 10, 11, 13, 9, 14];
        let by_slot = [30, 31, 29, 28, 27, 22, 25, 24, 19, 18, 20, 21, 26, 23, 16];
        for table in [0x511c20, 0x511ca0] {
            for i in 0..14 {
                r.set_u32(table + 8 * i + 4, i);
            }
            // Neither reserved binding may substitute for Escape.
            r.set_u32(table + 8 * 14 + 4, 201);
            r.set_u32(table + 8 * 15 + 4, 202);
        }
        r.set_u32(0x48afa4, 14);
        for mask in 0..32768 {
            let expected = by_slot.iter().enumerate().fold(0, |out, (i, bit)| {
                if mask & (1 << i) != 0 {
                    out | (1u32 << bit)
                } else {
                    out
                }
            });
            let mut observed = [0u8; 30];
            let mut count = 0;
            sample(r, |key| {
                observed[count] = key;
                count += 1;
                mask & (1 << key) != 0
            });
            assert_eq!(count, 30);
            assert_eq!(observed[..15], scan);
            assert_eq!(observed[15..], scan);
            assert_eq!(r.u32(0x511f38), expected);
            assert_eq!(r.u32(0x511f3c), expected);
        }
    });
}

#[test]
fn one_key_can_fire_two_weapons_and_devices_are_independent() {
    fixture(0x480000, 0xa0000, |r| {
        r.set_u32(TABLE, 1);
        r.set_u32(TABLE + 8, 2);
        r.set_u32(TABLE + 8 * 4 + 4, 300);
        r.set_u32(TABLE + 8 * 6 + 4, 44);
        let mut count = 0;
        sample(r, |key| {
            count += 1;
            key == 44
        });
        assert_eq!(count, 28);
        assert_eq!(r.u32(BUTTONS), published::GUN | published::SPECIAL);
        assert_eq!(r.u32(BUTTONS + 4), 0);
        sample(r, |_| true);
        assert_eq!(r.u32(BUTTONS), 0x3ffd0000);
        assert_eq!(r.u32(BUTTONS + 4), 0xfffd0000);
    });
}

#[test]
fn shortcut_modifier_must_be_present_at_the_edge() {
    let press = |state: &mut Shortcuts, mask: u32, modifier: bool| {
        let mut order = Vec::new();
        let command = state.poll(|key| {
            order.push(key);
            if key == 0x79 {
                modifier
            } else {
                mask & (1 << (key - 0x70)) != 0
            }
        });
        assert_eq!(order, [0x79, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75]);
        command
    };
    for mask in 0u32..64 {
        let last = 32 - mask.leading_zeros();
        let mut keys = Shortcuts::new();
        assert_eq!(press(&mut keys, mask, false), 0);
        assert_eq!(press(&mut keys, mask, true), 0);
        assert_eq!(press(&mut keys, 0, true), 0);
        assert_eq!(press(&mut keys, 0, true), 0);
        assert_eq!(press(&mut keys, mask, true), last);
        assert_eq!(press(&mut keys, mask, true), 0);
        assert_eq!(press(&mut Shortcuts::new(), mask, true), last);
    }
    use Edge::*;
    for initial in [Idle, Pressed, Held, Released] {
        assert_eq!(
            initial.next(false),
            if initial == Held { Released } else { Idle }
        );
        assert_eq!(
            initial.next(true),
            if initial == Idle { Pressed } else { Held }
        );
    }
}

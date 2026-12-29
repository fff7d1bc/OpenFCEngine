use super::*;
use crate::records::fixture;
use core::cell::{Cell, RefCell};

const CODE: u32 = 0x4a0100;
const GLOBALS: u32 = 0x4a1000;
const SAMPLE: u32 = 0x4a2000;
const USER: u32 = 0x4a3000;
const TIMER: u32 = 0x4a4000;
const OWNER: u32 = 0x4a5000;
const EVENT: u32 = 0xdead_beef;
const LINK: u32 = GLOBALS + 0xe4;

struct Host<'a> {
    r: Records<'a>,
    draw: Cell<Option<u32>>,
    calls: RefCell<Vec<(Recipient, u32, u32)>>,
}

impl Services for Host<'_> {
    fn draw(&self) -> u32 {
        self.draw.take().expect("unexpected draw")
    }
    fn speech(&self, key: u32, owner: Option<u32>, priority: bool) -> u32 {
        assert_eq!(key, 7);
        // An unowned request leaves the previous operand exposed. A
        // nested call has just replaced it.
        self.r.set_u32(STACK, 123);
        assert!(owner.is_none() || owner == Some(OWNER));
        88 + u32::from(priority)
    }
    fn query(&self, number: u32, owner: u32, field: u32) -> u32 {
        assert_eq!((number, owner, field), (7, OWNER, 8));
        // A reentrant program takes over the common stack. The outer
        // call keeps only its own depth, even after the inner finish.
        self.execute(&[0x85, 0x80, 0x86, 0x2e], u32::MAX, CODE + 100)
    }
    fn send(&self, to: Recipient, command: u32, value: u32) {
        self.calls.borrow_mut().push((to, command, value));
    }
}

impl Host<'_> {
    fn execute(&self, bytes: &[u8], initial: u32, program: u32) -> u32 {
        for (i, &v) in bytes.iter().chain([0].iter()).enumerate() {
            self.r.set_u8(program + i as u32, v);
        }
        run(self.r, self, program, EVENT, initial, OWNER)
    }
    fn eval(&self, bytes: &[u8]) -> u32 {
        self.execute(bytes, u32::MAX, CODE)
    }
}

fn mission(body: impl FnOnce(&Host<'_>)) {
    fixture(0x4a0000, 0x80000, |r| {
        for (slot, key) in [
            (SESSION, GLOBALS),
            (SAMPLES, SAMPLE),
            (USERS, USER),
            (TIMERS, TIMER),
        ] {
            r.set_u32(slot, key);
        }
        body(&Host {
            r,
            draw: Cell::new(None),
            calls: RefCell::default(),
        });
    })
}

#[test]
fn startup_reloads_each_destination_and_leaves_four_live_references() {
    mission(|h| {
        let r = h.r;
        stop(r);
        assert_eq!(h.eval(&[]), 1);
        assert_eq!(h.eval(&[0x87]), 0);
        let mut draws = 0;
        r.set_u32(USER + 396, 7);
        initialize(r, || {
            // The fourth sample moves to the new array before publication.
            if draws == 7 {
                r.set_u32(SAMPLES, SAMPLE + 256);
            }
            draws += 1;
            1999 + draws
        });
        assert_eq!(draws, 36);
        assert_eq!(r.u32(GLOBALS + 36), 3);
        assert_eq!(r.u32(SAMPLE + 8), 6);
        assert_eq!(r.u32(SAMPLE + 12), 0);
        assert_eq!(r.u32(SAMPLE + 256 + 12), 7);
        assert_eq!(r.u32(SAMPLE + 256 + 124), 35);
        assert_eq!(r.u32(USER + 396), 0);
        for offset in 0..32 {
            assert_eq!(r.u32(TIMER + 4 * offset) as i32, -10);
        }
        for (i, key) in [0x511ee4, 0x511f5c, 0x511fc0, 0x511f8c]
            .into_iter()
            .enumerate()
        {
            assert_eq!(r.u32(LINK + i as u32 * 4), key);
        }
        assert_eq!(h.eval(&[0x87]), 7);
    });
}

#[test]
fn constants_are_big_endian_and_only_the_short_sign_extends() {
    mission(|h| {
        for b in 0..=u8::MAX {
            assert_eq!(h.eval(&[1, b]), !(b as u32));
            assert_eq!(h.eval(&[2, b]), b as u32 + 128);
        }
        for short in 0..=u16::MAX {
            let [hi, lo] = short.to_be_bytes();
            assert_eq!(h.eval(&[3, hi, lo]), short as i16 as u32);
        }
        assert_eq!(h.eval(&[4, 0x80, 0, 1, 0xab]), 0x800001ab);
        assert_eq!(h.eval(&[5]), EVENT);
        assert_eq!(h.execute(&[6], 0x7fff_ffff, CODE), 0x7fff_ffff);
        assert_eq!(h.execute(&[7], 0x8000_0000, CODE), 1);
    });
}

#[test]
fn branches_jump_from_the_offset_byte_and_finish_consumes_both_arguments() {
    mission(|h| {
        assert_eq!(h.eval(&[8, 2, 0x87, 0x88]), 8);
        assert_eq!(h.eval(&[0x80, 0x14, 2, 0x87]), 1);
        assert_eq!(h.eval(&[0x81, 0x14, 2, 0x87]), 7);
        assert_eq!(h.eval(&[0x80, 0x85, 0x2e, 0x87]), 5);
        assert_eq!(h.eval(&[0x81, 0x85, 0x2e, 0x87]), 7);
        h.r.set_u32(EMPTY, 91);
        assert_eq!(h.eval(&[0x83, 0x84, 0x7f]), 91);
        assert_eq!(h.eval(&[0x82, 0x7f]), 0);
        assert_eq!(h.eval(&[0x82; 7]), 2);
        assert_eq!(h.eval(&[0x82; 8]), 0);
    });
}

#[test]
fn timer_scale_and_reference_arithmetic_follow_different_paths() {
    mission(|h| {
        let r = h.r;
        r.set_u32(TIMER + 8, (-14i32) as u32);
        assert_eq!(h.eval(&[0x82, 0x12]) as i32, -2);
        assert_eq!(h.eval(&[0x82, 0x17]), 2);
        assert_eq!(r.u32(TIMER + 8) as i32, -9);
        assert_eq!(h.eval(&[0x85, 0x82, 0x36]), 2);
        assert_eq!(r.u32(TIMER + 8) as i32, -34);
        r.set_u32(LINK, STACK);
        assert_eq!(h.eval(&[0xac, 0x80, 0x1e]), 44);
        assert_eq!(h.eval(&[0x84, 0x80, 0x31]), 0);
        assert_eq!(r.u32(LINK), STACK + 4);
        assert_eq!(h.eval(&[0x8c, 0x80, 0x11]), 12);
        assert_eq!(h.eval(&[0x80, 0x1a]), 0);
        assert_eq!(r.u32(LINK), STACK + 3);
    });
}

#[test]
fn signed_math_rejects_exceptional_pairs_and_keeps_wrapping_products() {
    for a in [0, 1, 2, -1, -17, i32::MIN, i32::MAX] {
        for b in [0, 1, 2, -1, -17, i32::MIN, i32::MAX] {
            let calc = |op| calculate(op, a as u32, b as u32);
            assert_eq!(calc(0x23), Some((a > b).into()));
            assert_eq!(calc(0x25), Some((a < b).into()));
            assert_eq!(calc(0x29), Some((i64::from(a) * i64::from(b)) as u32));
            for op in [0x2a, 0x2b] {
                let (x, y) = (i64::from(a), i64::from(b));
                let expected = (b != 0 && (a, b) != (i32::MIN, -1))
                    .then(|| (if op == 0x2a { x / y } else { x % y }) as u32);
                assert_eq!(calc(op), expected);
            }
        }
    }
}

#[test]
fn positive_random_bounds_read_samples_and_negative_ones_consume_one_draw() {
    mission(|h| {
        h.r.set_u32(SAMPLE + 4, 71);
        h.r.set_u8(BYTES + 1, 0x80);
        assert_eq!(h.eval(&[0xa1, 0x0b]), 71);
        assert_eq!(h.eval(&[0x81, 0x0a]) as i32, -128);
        h.draw.set(Some((-17i32) as u32));
        assert_eq!(h.eval(&[1, 4, 0x0b]), 2);
        h.draw.set(Some(0x8000_0000));
        assert_eq!(h.eval(&[1, 2, 0x0b]) as i32, -2);
        h.draw.set(Some(0x8000_0000));
        assert_eq!(h.eval(&[1, 0, 0x0b]), 0);
        assert!(h.draw.get().is_none());
    });
}

#[test]
fn owned_speech_returns_status_and_a_query_can_replace_live_operands() {
    mission(|h| {
        for (op, value) in [(12, 123), (13, 123), (14, 88), (15, 89)] {
            assert_eq!(h.eval(&[0x87, op]), value);
        }
        assert_eq!(h.eval(&[0x82, 0x87, 0x88, 0x2f, 0x27]), 11);
    });
}

#[test]
fn every_command_preserves_the_full_selector_and_delivers_in_program_order() {
    use Recipient::*;
    mission(|h| {
        let receivers = [
            Owner(OWNER),
            Number(0xffff_ffff),
            Group(9),
            Team(9),
            Graph(9),
            Spawn(9),
            SpawnGroup(9),
            Prop(9),
        ];
        h.eval(&[0x80, 5, 0xff, 0x38, 1, 0, 5, 0xff, 0x38]);
        for op in 0x39..=0x3e {
            h.eval(&[0x89, 5, 0xff, op]);
        }
        assert_eq!(
            h.calls.borrow().as_slice(),
            receivers.map(|to| (to, EVENT, 127))
        );
    });
}

#[test]
fn an_assignment_can_redirect_the_next_write_even_in_one_program() {
    mission(|h| {
        // Global 57 is the address of reference zero. Store a new
        // destination, then assign through the reference in the same frame.
        h.r.set_u32(LINK, TIMER);
        let [a, b, c, d] = USER.to_be_bytes();
        assert_eq!(
            h.eval(&[4, a, b, c, d, 0x80 + 57, 0x1d, 0x8c, 0x80, 0x1e]),
            1
        );
        assert_eq!(h.r.u32(LINK), USER);
        assert_eq!(h.r.u32(USER), 12);
        assert_eq!(h.r.u32(TIMER), 0);
    });
}

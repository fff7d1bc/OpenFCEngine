use super::*;
use crate::records::fixture;
use core::cell::RefCell;

const P: u32 = 0x10000;
const A: u32 = P + 1024;
const B: u32 = A + 512;

#[test]
fn attached_hits_and_signed_spans() {
    fixture(P, 4096, |r| {
        r.set_u32(A + PARENT, P);
        r.set_u32(A + LINK, P);
        for value in 0..=u8::MAX {
            r.set_u8(P + COUNT, value);
            assert_eq!(span(r, P), i32::from(value as i8));
            r.set_u8(P + CLASS, value);
            let attached = match value {
                20 => Reply::Forward(handler::CARRIER, P),
                28 => Reply::Forward(handler::SQUAD, P),
                _ => Reply::Return(0),
            };
            assert_eq!(child(r, A, Method::Contact, B), attached);
            assert_eq!(child(r, A, Method::Impact, B), attached);
            assert_eq!(child(r, A, Method::Packet, B), Reply::Return(0));
        }
        for flags in 0..=u8::MAX {
            r.set_u8(A + HINGE, flags);
            let result = if flags & 1 == 0 {
                Reply::Return(0)
            } else {
                Reply::Common
            };
            assert_eq!(child(r, A, Method::Packet, B), result);
        }
        for raw in 0..=u16::MAX {
            let method = Method::from(u32::from(raw));
            let expected = match raw {
                1 => Reply::Return(184),
                2 => Reply::Initialize,
                6 | 9 => Reply::Return(0),
                10 => Reply::Return(1),
                11 | 14 => Reply::Forward(handler::AIMING, P),
                _ => Reply::Common,
            };
            if raw == 6 {
                r.set_u32(A + 40, B);
            }
            assert_eq!(model(r, A, method, B), expected);
        }
    });
}

#[test]
fn unlink_rereads_attachment_and_owner_after_slot_aliases() {
    fixture(0, 0x11000, |r| {
        let overlaps_flags = A + HINGE - PARTS;
        r.set_u32(A + PARENT, overlaps_flags);
        r.set_u8(A + HINGE, DETACHED);
        assert_eq!(child(r, A, Method::Release, 0), Reply::Common);
        assert_eq!(r.u8(A + HINGE), 0);
        assert_eq!(r.u16(overlaps_flags + HEALTH), u16::MAX);

        r.set_u32(A + PARENT, A + PARENT - PARTS);
        child(r, A, Method::Release, 0);
        assert_eq!(r.u32(A + PARENT), 0);
        assert_eq!(r.u16(HEALTH), u16::MAX);

        r.set_u32(A + PARENT, P);
        r.set_u8(P + CLASS, SQUAD);
        r.set_u32(P + 8, 1);
        r.set_u8(P + COUNT, 6);
        r.set_u32(P + PARTS + 16, A);
        r.set_u32(P + PARTS + 20, A);
        child(r, A, Method::Release, 0);
        assert_eq!(r.u32(P + PARTS + 16), 0);
        assert_eq!(r.u32(P + PARTS + 20), A);
    });
}

struct Probe<'a>(Records<'a>, RefCell<Vec<(u32, i16)>>);
impl Events for Probe<'_> {
    fn animated(&self) -> u32 {
        17
    }
    fn definition(&self) -> u32 {
        panic!()
    }
    fn references(&self) -> u32 {
        panic!()
    }
    fn create(&self, _: u32, _: u32, _: u32, _: bool) -> u32 {
        panic!()
    }
    fn queue(&self, _: u32) {
        panic!()
    }
    fn draw(&self, _: u32) {
        panic!()
    }
    fn step(&self, part: u32) {
        self.1
            .borrow_mut()
            .push((part, self.0.u16(part + HEALTH) as i16));
        if part == A {
            self.0.set_u32(P + PARTS + 4, B);
            self.0.set_u8(P + COUNT, 2);
        }
    }
    fn injury(&self, part: u32, previous: i16) {
        assert_eq!(self.0.u16(part + HEALTH), self.0.u16(P + HEALTH));
        self.1.borrow_mut().push((part, previous));
    }
    fn retire(&self, _: Actor) {
        self.0.set_u32(P + PARTS, B);
        self.0.set_u8(P + COUNT, 1);
    }
}

#[test]
fn squad_uses_the_live_span_for_both_passes() {
    fixture(P, 4096, |r| {
        let host = Probe(r, RefCell::default());
        r.set_u16(P + HEALTH, 47);
        r.set_u32(P + FLAGS, HIT);
        r.set_u8(P + COUNT, 1);
        r.set_u32(P + PARTS, A);
        r.set_u8(A + HINGE, DETACHED);
        r.set_u32(A + 8, 1);
        r.set_u16(A + HEALTH, 11);
        r.set_u16(B + HEALTH, (-2i16) as u16);
        r.set_u8(B + BANDS, 1);
        Owner::Squad.handle(r, P, Method::Tick, &host);
        assert_eq!(*host.1.borrow(), [(A, 11), (B, -2), (B, -2)]);
        assert_eq!(r.u16(A + HEALTH), 11);
        assert_eq!(r.u32(B + FLAGS), HIT);
        assert_eq!(Owner::Squad.handle(r, P, Method::Release, &host), 17);
        assert_eq!(r.u32(P + PARTS), 0);
        assert_eq!(r.u32(P + PARTS + 4), B);

        r.set_u32(P + PARTS, A);
        host.1.borrow_mut().clear();
        Owner::Carrier.handle(r, P, Method::Tick, &host);
        assert_eq!(*host.1.borrow(), [(A, 47)]);
        for bit in 0..32 {
            for hit in [0, HIT] {
                r.set_u32(P + FLAGS, hit);
                r.set_u32(A + FLAGS, 1 << bit);
                Owner::Carrier.handle(r, P, Method::Impact, &host);
                assert_eq!(r.u32(A + FLAGS), ((1 << bit) & !HIT) | hit);
            }
        }
    });
}

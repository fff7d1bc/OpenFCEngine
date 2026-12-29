use super::*;
use crate::{actors::orders::TABLE, records::fixture};

const BASE: u32 = 0x4a0000;
const LIST: u32 = BASE + 128;
const A: u32 = BASE + 256;
const B: u32 = A + 256;
const C: u32 = B + 256;
const POINT: u32 = 32;
const DATA: u32 = 128;

fn registry(r: Records<'_>) {
    r.set_u32(TABLE, LIST);
    r.set_u32(LIST, 3);
    for (i, entry) in [A, B, C].into_iter().enumerate() {
        r.set_u32(LIST + 4 + 4 * i as u32, entry);
        r.set_u32(entry + DESCRIPTOR, entry + POINT);
        r.set_u32(entry + POINT + TEMPLATE, entry + DATA);
        r.set_u32(entry + DATA, 0x10007);
        r.set_u8(entry + DATA + KIND, 7);
        r.set_u16(entry + POINT + LIMIT, 1);
        r.set_u16(entry + POINT + REMAINING, 1);
    }
}

#[test]
fn id_stops_at_the_first_full_match_and_group_reopens_each_slot() {
    fixture(BASE, 65536, |r| {
        registry(r);
        select(r, Selection::Id(7), REQUEST, 0, |_| unreachable!());
        select(r, Selection::Group(0x107), REQUEST, 0, |_| unreachable!());
        let mut visited = vec![];
        select(r, Selection::Id(0x10007), REQUEST, 0, |e| {
            visited.push(e);
            r.set_u32(e + DESCRIPTOR, C + POINT);
        });
        assert_eq!(visited, [A]);
        assert_eq!(r.u16(A + POINT + FLAGS), 0);
        assert_eq!(r.u16(C + POINT + FLAGS), 0x1000);

        r.set_u8(B + DATA + KIND, 6);
        visited.clear();
        select(r, Selection::Group(7), REQUEST, 1, |e| {
            visited.push(e);
            if e == A {
                r.set_u8(B + DATA + KIND, 7);
                r.set_u32(LIST, 1);
            }
        });
        assert_eq!(visited, [A, B, C]);
        assert_eq!(r.u16(B + POINT + FLAGS), 0x100);
        assert_eq!(r.u16(C + POINT + FLAGS), 0x1200);

        r.set_u32(LIST, u32::MAX);
        select(r, Selection::Group(7), REQUEST, 0, |_| unreachable!());
        service(r, 1, |_| unreachable!());
    });
}

#[test]
fn signed_capacity_and_zero_remaining_gate_requests_but_not_queued_attempts() {
    fixture(BASE, 65536, |r| {
        registry(r);
        r.set_u32(LIST, 1);
        let point = A + POINT;
        for (live, limit, remaining, accepted) in [
            (-1, 0, -1, true),
            (0, -1, 1, false),
            (0, 0, 1, false),
            (0, 1, 0, false),
            (i16::MIN, i16::MAX, 1, true),
        ] {
            r.set_u16(point + LIVE, live as u16);
            r.set_u16(point + LIMIT, limit as u16);
            r.set_u16(point + REMAINING, remaining as u16);
            change(r, point, REQUEST, 0);
            change(r, point, REQUEST, 1);
            r.set_u16(point + REMAINING, 0);
            let mut attempts = 0;
            service(r, 1, |_| attempts += 1);
            assert_eq!(attempts, if accepted { 2 } else { 0 });
            assert_eq!(r.u16(point + FLAGS), 0);
        }
    });
}

#[test]
fn queues_are_sampled_separately_and_timer_reuses_the_original_point() {
    fixture(BASE, 65536, |r| {
        registry(r);
        r.set_u32(LIST, 1);
        let point = A + POINT;
        r.set_u16(point + FLAGS, 0x0201);
        r.set_u16(point + PERIOD, 3);
        r.set_u16(point + TIME, 1);
        let mut attempts = 0;
        service(r, 0x10006, |entry| {
            attempts += 1;
            assert_eq!(entry, A);
            if attempts == 1 {
                r.set_u32(entry + DESCRIPTOR, B + POINT);
                r.set_u16(point + FLAGS, 0x1000);
            }
            if attempts == 4 {
                // A long turn can leave the timer negative after a single period.
                assert_eq!(r.u16(point + FLAGS), 0);
                assert_eq!(r.u16(point + TIME) as i16, -2);
            }
        });
        assert_eq!(attempts, 4);
        assert_eq!(r.u16(B + POINT + TIME), 0);
    });
}

#[test]
fn repeated_slots_share_one_clock_and_read_later_entries_after_callbacks() {
    fixture(BASE, 65536, |r| {
        registry(r);
        for slot in 0..3 {
            r.set_u32(LIST + 4 + 4 * slot, A);
        }
        r.set_u16(A + POINT + TIME, 9);
        service(r, 2, |_| unreachable!());
        assert_eq!(r.u16(A + POINT + TIME), 3);
        let mut attempts = vec![];
        service(r, 4, |entry| {
            attempts.push(entry);
            if attempts.len() == 1 {
                r.set_u32(LIST, 0);
                r.set_u32(LIST + 8, B);
            }
        });
        assert_eq!(attempts, [A, B, A]);
    });
}

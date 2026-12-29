use super::*;
use crate::{actors, contacts, geometry, records::fixture};
use core::cell::{Cell, RefCell};

const SESSION_DATA: u32 = 0x10000;
const START: u32 = 0x20000;

fn visit(body: impl FnOnce(Records<'_>)) {
    fixture(0x10000, 0x510000, |r| {
        r.set_u32(SESSION, SESSION_DATA);
        body(r)
    })
}

#[test]
fn reset_observes_both_released_keys_in_order_before_reusing_the_pair() {
    use crate::lifetime::{Error, Roster};
    visit(|r| {
        let store = r.pilots;
        let begin = || {
            store
                .access(|roster| {
                    roster.begin()?;
                    Ok([roster.publish(11, 12, 0)?, roster.publish(21, 22, 1)?])
                })
                .unwrap()
        };
        let keys = || [r.player_key(0), r.player_key(1)];
        let old = begin();
        store.access(|roster| roster.release(old[0])).unwrap();
        assert_eq!(store.check(old[0]), Err(Error::Stale));
        assert_eq!(store.check(old[1]), Ok(()));
        assert_eq!(keys(), [11, 21]);
        store.access(|roster| roster.release(old[1])).unwrap();
        assert_eq!(keys(), [11, 21]);
        reset_slots(r, || {
            assert_eq!(keys(), [0, 21]);
            assert_eq!(store.check(old[1]), Err(Error::Stale));
            // Synchronous reset can re-enter the queue before it returns.
            reset_slots(r, || assert_eq!(keys(), [0, 21]));
            assert_eq!(keys(), [0, 0]);
        });
        store.access(Roster::end).unwrap();
        let new = begin();
        for (prior, current) in old.into_iter().zip(new) {
            assert_ne!(prior.generation(), current.generation());
            assert_eq!(
                store.access(|roster| roster.release(prior)),
                Err(Error::Stale)
            );
            assert_eq!(store.check(current), Ok(()));
        }
        assert_eq!(keys(), [11, 21]);
    });
}

#[test]
fn a_new_visit_clears_the_script_bytes_but_leaves_the_following_clock_alone() {
    visit(|r| {
        r.set_player(0, 17);
        r.set_player(1, 18);
        r.set_u32(PAUSED, 1);
        r.set_u32(SCRIPT_BYTES, 27);
        r.set_u32(SCRIPT_BYTES + 124, 28);
        r.set_u32(SCRIPT_BYTES + 128, 29);
        reset_slots(r, || {
            assert_eq!(r.player_key(0), 0);
            assert_eq!(r.player_key(1), 18);
            assert_eq!(r.u32(PAUSED), 0);
        });
        assert_eq!(r.player_key(1), 0);
        assert_eq!(
            [
                r.u32(SCRIPT_BYTES),
                r.u32(SCRIPT_BYTES + 124),
                r.u32(SCRIPT_BYTES + 128)
            ],
            [0, 0, 29]
        );
        for (choice, id) in [26, 28, 29, 30, 0, 50, 0].into_iter().enumerate() {
            r.set_u32(SESSION_DATA + LOADOUT, choice as u32);
            prepare(r, 27);
            assert_eq!(r.u32(MAPPED), id);
            assert_eq!(r.u32(PATH), 27);
        }
        assert!(!local(r));
        r.set_u32(ROLE, u32::MAX);
        assert!(local(r));
        start_notice(r);
        assert_eq!(r.u32(NOTICE), u32::MAX);
    });
}

#[test]
fn every_packed_root_stays_within_its_eleven_bit_precision() {
    visit(|r| {
        geometry::begin_roots(r, |bytes| {
            assert_eq!(bytes, 2048);
            START
        });
        for i in 0..1024 {
            let word = r.u16(START + i * 2);
            let shift = word & 31;
            let mantissa = (word >> 5) as u64;
            let root = mantissa << shift;
            let scaled = (u32::MAX.checked_div(i).unwrap_or(u32::MAX) as u64) << 16;
            assert!(root * root <= scaled);
            assert!((((mantissa + 1) << shift).pow(2)) > scaled);
            assert!(shift == 0 || mantissa >= 1024);
        }
        geometry::end_roots(r, |key| assert_eq!(key, START));
    });
}

#[test]
fn setup_keeps_the_order_directory_and_palette_at_their_recorded_positions() {
    visit(|r| {
        let requests = RefCell::new(Vec::new());
        let next = Cell::new(START);
        let allocate = |bytes| {
            let key = next.get();
            requests.borrow_mut().push(bytes);
            next.set(key + bytes);
            key
        };
        r.set_u32(actors::HEAD, 42);
        r.set_u32(admission::FLIGHT_FIELD_PENDING, 0x76543210);
        r.set_u32(ammo::COUNT, 3);
        r.set_u32(cadence::COUNT, 4);
        r.set_u16(codes::OVERRIDE, 0xaaaa);
        catalogues(r);
        reset_weapons(r);
        assert_eq!(r.u16(codes::OVERRIDE), 0);
        begin(r, r.scheduler, allocate);
        assert_eq!(*requests.borrow(), [0x204, 1024, 2048, 256]);
        assert_eq!(r.u32(orders::TABLE), START);
        assert_eq!(r.u32(DOME_MASK), START + 0x204);
        assert_eq!(r.u32(PALETTE + 4), 0x00f800);
        assert_eq!(r.u32(PALETTE + 124), 0x78787800);
        assert_eq!(r.u32(actors::HEAD), 0);
        assert_eq!(r.u32(admission::FLIGHT_FIELD_PENDING), 0x76543201);
        assert_eq!((r.u32(ammo::COUNT), r.u32(cadence::COUNT)), (0, 0));
        entities(r, allocate, |n, w| allocate(n * w));
        assert_eq!(
            &requests.borrow()[4..],
            &[384 * 68, 250 * 92, 260, 200 * 88]
        );
        let base = r.u32(FRAGMENTS);
        assert_eq!(r.u32(fragments::FREE), base);
        assert_eq!(r.u32(base + fragments::NEXT), base + 88);
        assert_eq!(r.u32(base + 199 * 88 + fragments::NEXT), 0);
        release_fragments(r, |key| assert_eq!(key, base));
        assert_eq!(r.u32(FRAGMENTS), 0);
        end(r, |key| assert_eq!(key, START));
    })
}

#[test]
fn release_snapshots_each_link_and_rereads_the_font_count_after_each_free() {
    visit(|r| {
        View::reset(r);
        r.set_u32(contacts::IDENTITY, 12);
        assert_eq!(
            View::create(r, |size| {
                assert_eq!(size, 148);
                START
            }),
            0
        );
        assert_eq!(View::create(r, |_| START + 256), 1);
        assert_eq!(r.u32(START + 40), 12);
        assert_eq!(r.u32(START + 256 + 88), 12);
        assert_eq!(r.u32(START + 256 + 144), START);
        let first = START + 512;
        r.set_u32(regions::HEAD, first);
        r.set_u32(first + regions::NEXT, first + 256);
        r.set_u32(FONT_COUNT, 3);
        r.set_u32(FONT_SOURCE, 88);
        let released = RefCell::new(Vec::new());
        release_entities(
            r,
            |key| {
                if key == 0 {
                    return;
                }
                released.borrow_mut().push(key);
                if key == 88 {
                    r.set_u32(FONT_COUNT, 1);
                } else {
                    r.clear(key, 148);
                }
            },
            |_| released.borrow_mut().push(99),
        );
        assert_eq!(
            *released.borrow(),
            [first, first + 256, 99, 88, START, START + 256]
        );
    })
}

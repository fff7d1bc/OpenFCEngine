use super::*;
use Choice::*;
use Edit::*;

const ALL: u8 = (1 << MAPS) - 1;

fn exchange(host: &mut Room, guest: &mut Room) {
    let a = host.update().unwrap();
    let b = guest.update().unwrap();
    host.receive(b).unwrap();
    guest.receive(a).unwrap();
}

fn joined() -> (Room, Room) {
    let mut host = Room::new(true, Kit::default(), ALL).unwrap();
    let mut guest = Room::new(false, Kit::default(), ALL).unwrap();
    exchange(&mut host, &mut guest);
    (host, guest)
}

#[test]
fn a_peer_can_cancel_before_it_has_seen_the_return_to_lobby() {
    let (mut host, mut guest) = joined();
    for (visit, index) in [(VISIT, 0), (1, 18_392)] {
        let cancel = Item::new(Kind::Cancel, visit, index, &[]).unwrap();
        assert_eq!(host.receive(cancel), Err(Failure::Disconnected));
        assert_eq!(guest.receive(cancel), Err(Failure::Disconnected));
        let invalid = Item::new(Kind::Cancel, visit, index, &[1]).unwrap();
        assert_eq!(host.receive(invalid), Err(Failure::Invalid));
    }
}

fn agree(host: &Room, guest: &Room, ready: [bool; 2]) {
    let a = host.snapshot();
    let b = guest.snapshot();
    assert!(a.joined && b.joined);
    assert_eq!(a.ready, ready);
    assert_eq!(a.pilot ^ b.pilot, 1);
    assert_eq!(
        a,
        View {
            pilot: a.pilot,
            ..b
        }
    );
}

#[test]
fn a_new_guest_inherits_neither_the_old_kit_nor_the_ready_vote() {
    let mut host = Room::new(true, Kit::default(), ALL).unwrap();
    for choice in [Map, Seat, Gun, Heavy, Special] {
        host.apply(choice, Cycle(false)).unwrap();
    }
    let waiting = host.snapshot();
    let mut first = Room::new(false, Kit::default(), ALL).unwrap();
    first.apply(Gun, Cycle(false)).unwrap();
    exchange(&mut host, &mut first);
    first.receive(host.ready().unwrap()).unwrap();
    agree(&host, &first, [false, true]);
    assert_eq!(first.release_guest(), Err(Failure::Unexpected));
    host.release_guest().unwrap();
    assert_eq!(host.snapshot(), waiting);
    assert_eq!(host.ready(), Err(Failure::Invalid));

    let mut second = Room::new(false, Kit::default(), ALL).unwrap();
    exchange(&mut host, &mut second);
    agree(&host, &second, [false, false]);
    assert_eq!(second.snapshot().settings, waiting.settings);
    host.receive(second.ready().unwrap()).unwrap();
    agree(&host, &second, [true, false]);
    host.release_guest().unwrap();
    assert_eq!(host.snapshot(), waiting);
}

#[test]
fn pre_join_choices_follow_players_and_only_a_shared_map_can_start() {
    let mut host = Room::new(true, Kit::default(), 0b100).unwrap();
    let mut guest = Room::new(false, Kit::default(), 0b110).unwrap();
    assert!(!host.snapshot().joined);
    assert_eq!(host.snapshot().pilot, 0);
    assert_eq!(guest.snapshot().pilot, 1);
    assert_eq!(host.snapshot().settings, Settings::default());
    assert_eq!(guest.ready(), Err(Failure::Invalid));
    for choice in [Map, Seat] {
        assert_eq!(guest.apply(choice, Cycle(false)), Err(Failure::Invalid));
    }
    host.apply(Seat, Cycle(false)).unwrap();
    host.apply(Gun, Select(4)).unwrap();
    guest.apply(Special, Cycle(true)).unwrap();
    assert_eq!(host.update().unwrap().index, 3);
    exchange(&mut host, &mut guest);
    agree(&host, &guest, [false; 2]);
    let view = host.snapshot();
    assert_eq!(view.pilot, 1);
    assert_eq!(view.stock, [true, false]);
    assert_eq!(view.settings.kits[0].weapons, [0, 16, 36]);
    assert_eq!(view.settings.kits.map(|kit| kit.difficulty), [NORMAL; 2]);
    assert_eq!(view.settings.kits[1].weapons, [5, 16, 32]);
    assert_eq!(host.ready(), Err(Failure::Invalid));
    assert_eq!(guest.ready(), Err(Failure::Invalid));
    let forced = Item::new(Kind::Vote, VISIT, 2, &[3]).unwrap();
    assert_eq!(host.receive(forced), Err(Failure::Invalid));

    host.apply(Map, Cycle(false)).unwrap();
    guest.receive(host.update().unwrap()).unwrap();
    assert_eq!(host.snapshot().stock, [true; 2]);
    guest.receive(host.ready().unwrap()).unwrap();
    agree(&host, &guest, [false, true]);
    host.receive(guest.ready().unwrap()).unwrap();
    agree(&host, &guest, [true; 2]);
}

#[test]
fn partner_ready_keeps_the_same_offer_but_reversing_an_edit_replaces_it() {
    let (mut host, mut guest) = joined();
    let initial = host.snapshot();
    host.receive(guest.ready().unwrap()).unwrap();
    assert_eq!(host.snapshot().revisions, initial.revisions);
    for reverse in [false, true] {
        host.apply(Map, Cycle(reverse)).unwrap();
        guest.receive(host.update().unwrap()).unwrap();
    }
    let next = guest.snapshot();
    assert_eq!(next.settings, initial.settings);
    assert_ne!(next.revisions, initial.revisions);
    agree(&host, &guest, [false; 2]);
}

#[test]
fn edits_and_votes_cross_without_confirming_an_unseen_loadout() {
    for swap in [false, true] {
        let (mut host, mut guest) = joined();
        host.apply(if swap { Seat } else { Gun }, Cycle(false))
            .unwrap();
        guest.apply(Heavy, Cycle(true)).unwrap();
        let a = host.update().unwrap();
        let b = guest.update().unwrap();
        let earlier_a = host.ready().unwrap();
        let earlier_b = guest.ready().unwrap();
        for room in [&mut host, &mut guest] {
            assert_eq!(room.apply(Special, Cycle(true)), Err(Failure::Invalid));
            assert_eq!(room.ready(), Err(Failure::Invalid));
            assert_eq!(room.update(), Err(Failure::Invalid));
        }
        host.receive(b).unwrap();
        guest.receive(a).unwrap();
        host.receive(earlier_b).unwrap();
        guest.receive(earlier_a).unwrap();
        agree(&host, &guest, [false; 2]);
        let a = host.ready().unwrap();
        let b = guest.ready().unwrap();
        host.receive(b).unwrap();
        guest.receive(a).unwrap();
        host.receive(earlier_b).unwrap();
        guest.receive(a).unwrap();
        agree(&host, &guest, [true; 2]);
        assert_eq!(host.snapshot().pilot, u32::from(swap));
    }
}

#[test]
fn an_edit_unlocks_the_other_pilot_even_after_receiving_their_vote() {
    let (mut host, mut guest) = joined();
    let vote = guest.ready().unwrap();
    host.receive(vote).unwrap();
    agree(&host, &guest, [false, true]);
    host.apply(Map, Cycle(true)).unwrap();
    guest.receive(host.update().unwrap()).unwrap();
    host.receive(vote).unwrap();
    agree(&host, &guest, [false; 2]);
    guest.apply(Special, Cycle(false)).unwrap();
    host.receive(guest.update().unwrap()).unwrap();
    agree(&host, &guest, [false; 2]);
}

#[test]
fn both_directions_wrap_through_every_weapon_in_menu_order() {
    let (mut host, mut guest) = joined();
    for (group, choice, ids) in [
        (0, Gun, &[2, 1, 3, 5, 0][..]),
        (1, Heavy, &[18, 19, 20, 21, 16][..]),
        (2, Special, &[34, 33, 35, 36, 32][..]),
    ] {
        let mut expected = guest.snapshot();
        for &id in ids {
            guest.apply(choice, Cycle(false)).unwrap();
            assert_eq!(guest.snapshot().settings.kits[1].weapons[group], id);
        }
        expected.revisions[1] += ids.len() as u32;
        assert_eq!(guest.snapshot(), expected);
        for &id in ids[..ids.len() - 1].iter().rev() {
            guest.apply(choice, Cycle(true)).unwrap();
            assert_eq!(guest.snapshot().settings.kits[1].weapons[group], id);
        }
        guest.apply(choice, Cycle(true)).unwrap();
        expected.revisions[1] += ids.len() as u32;
        assert_eq!(guest.snapshot(), expected);
    }
    for map in [0, 5, 4, 3, 2, 1] {
        host.apply(Map, Cycle(true)).unwrap();
        assert_eq!(host.snapshot().settings.map, map);
    }
}

#[test]
fn reject_bad_authority_lengths_revisions_and_numbers_without_mutation() {
    assert!(Room::new(true, Kit::default(), 64).is_err());
    assert!(Room::new(false, Kit::default(), 0).is_ok());
    let mut host = Room::new(true, Kit::default(), ALL).unwrap();
    let mut guest = Room::new(false, Kit::default(), ALL).unwrap();
    let vote = Item::new(Kind::Vote, VISIT, 1, &[1]).unwrap();
    assert!(host.receive(vote).is_err());
    let a = host.update().unwrap();
    let b = guest.update().unwrap();
    assert!(host.receive(a).is_err());
    assert!(guest.receive(b).is_err());
    exchange(&mut host, &mut guest);
    let initial = host.snapshot();
    let kit = u32::from_le_bytes([0, 16, 32, 1]);
    for item in [
        b,
        Item::new(Kind::Offer, VISIT, 0, &[kit, 63]).unwrap(),
        Item::new(Kind::Offer, VISIT, 2, &[kit, 63]).unwrap(),
        Item::new(Kind::Offer, VISIT, 3, &[kit, 1]).unwrap(),
        Item::new(Kind::Offer, VISIT, 2, &[kit, 256]).unwrap(),
        Item::new(Kind::Offer, VISIT, 2, &[kit, 63, 2, 1]).unwrap(),
        Item::new(Kind::Offer, 1, 2, &[kit, 1]).unwrap(),
        Item::new(Kind::Vote, VISIT, 0, &[1]).unwrap(),
        Item::new(Kind::Vote, VISIT, 1, &[0]).unwrap(),
        Item::new(Kind::Vote, VISIT, 1, &[2]).unwrap(),
        Item::new(Kind::Vote, VISIT, 2, &[1]).unwrap(),
        Item::new(Kind::Vote, VISIT, 1, &[1, 1]).unwrap(),
        Item::new(Kind::Vote, 1, 1, &[1]).unwrap(),
        Item::new(Kind::Ready, VISIT, 1, &[1]).unwrap(),
    ] {
        assert!(host.receive(item).is_err());
        assert_eq!(host.snapshot(), initial);
    }
    for bytes in [
        [4, 16, 32, 1],
        [0, 17, 32, 1],
        [0, 16, 32, 0],
        [0, 16, 32, 2],
        [0, 16, 37, 1],
        [1, 16, 32, 3],
        [16, 0, 32, 1],
    ] {
        let item = Item::new(Kind::Offer, VISIT, 2, &[u32::from_le_bytes(bytes), 63]).unwrap();
        assert!(host.receive(item).is_err());
        assert_eq!(host.snapshot(), initial);
    }
    for (map, seat) in [(6, 0), (1, 2), (256, 1), (2, u32::MAX)] {
        let item = Item::new(Kind::Offer, VISIT, 2, &[kit, 63, map, seat]).unwrap();
        assert!(guest.receive(item).is_err());
    }
    host.receive(vote).unwrap();
    guest.apply(Gun, Cycle(false)).unwrap();
    assert!(host.receive(guest.update().unwrap()).is_err());
    assert_eq!(host.snapshot().ready, [false, true]);
}

#[test]
fn the_lan_never_imports_a_saved_handicap() {
    for difficulty in [0, 2, 3] {
        let kit = Kit {
            difficulty,
            ..Kit::default()
        };
        for host in [false, true] {
            assert!(Room::new(host, kit, ALL).is_err());
        }
    }
}

#[test]
fn selecting_is_atomic_and_the_current_row_preserves_the_other_vote() {
    let (mut host, mut guest) = joined();
    guest.receive(host.ready().unwrap()).unwrap();
    let before = guest.snapshot();
    assert_eq!(guest.apply(Map, Select(2)), Err(Failure::Invalid));
    assert_eq!(guest.apply(Seat, Select(0)), Err(Failure::Invalid));
    assert_eq!(guest.apply(Special, Select(5)), Err(Failure::Invalid));
    assert_eq!(guest.apply(Gun, Select(5)), Err(Failure::Invalid));
    assert_eq!(guest.apply(Gun, Select(0)), Ok(false));
    assert_eq!(guest.snapshot(), before);
    assert_eq!(guest.apply(Heavy, Select(3)), Ok(true));
    assert_eq!(guest.snapshot().revisions, [1, 2]);
    host.receive(guest.update().unwrap()).unwrap();
    agree(&host, &guest, [false; 2]);
    assert_eq!(host.snapshot().settings.kits[1].weapons, [0, 20, 32]);
    assert_eq!(host.apply(Map, Select(6)), Err(Failure::Invalid));
    assert_eq!(host.apply(Map, Select(5)), Ok(true));
    guest.receive(host.update().unwrap()).unwrap();
    assert_eq!(guest.snapshot().settings.map, 5);
    agree(&host, &guest, [false; 2]);
}

#[test]
fn withdraw_overtakes_neither_a_crossing_vote_nor_a_launch() {
    for cancel_by_host in [false, true] {
        let (mut host, mut guest) = joined();
        let (a, b) = if cancel_by_host {
            (&mut host, &mut guest)
        } else {
            (&mut guest, &mut host)
        };
        assert!(a.withdraw().is_err());
        b.receive(a.ready().unwrap()).unwrap();
        let crossing = b.ready().unwrap();
        let lock = b.confirm().unwrap().unwrap();
        assert!(!b.committed());
        assert!(b.withdraw().is_err());
        let cancel = a.withdraw().unwrap();
        let again = a.ready().unwrap();
        a.receive(crossing).unwrap();
        a.receive(lock).unwrap();
        assert_eq!(a.confirm(), Ok(None));
        b.receive(cancel).unwrap();
        b.receive(again).unwrap();
        assert!(!b.committed());
        assert_eq!(b.confirm(), Ok(None));
        a.receive(b.ready().unwrap()).unwrap();
        let launch = a.confirm().unwrap().unwrap();
        assert!(!a.committed());
        b.receive(launch).unwrap();
        assert!(!b.committed());
        a.receive(b.confirm().unwrap().unwrap()).unwrap();
        assert!(a.committed() && b.committed());
        assert!(a.confirm().unwrap().is_none());
        let prior = a.snapshot();
        a.reset_votes();
        b.reset_votes();
        agree(a, b, [false; 2]);
        assert!(!a.committed() && !b.committed());
        assert_eq!(a.snapshot().settings, prior.settings);
    }
}

#[test]
fn rapid_changes_and_simultaneous_withdrawals_never_confirm_stale_choices() {
    let (mut a, mut b) = joined();
    for _ in 0..32 {
        let v = a.ready().unwrap();
        let w = b.ready().unwrap();
        let x = a.withdraw().unwrap();
        let y = b.withdraw().unwrap();
        a.apply(Seat, Cycle(false)).unwrap();
        b.apply(Gun, Cycle(true)).unwrap();
        for msg in [v, x, a.update().unwrap()] {
            b.receive(msg).unwrap();
        }
        for msg in [w, y, b.update().unwrap()] {
            a.receive(msg).unwrap();
        }
        agree(&a, &b, [false; 2]);
    }
    let before = a.snapshot();
    for msg in [
        Item::new(Kind::Launch, VISIT, 65, &[65]).unwrap(),
        Item::new(Kind::Withdraw, VISIT, 67, &[]).unwrap(),
        Item::new(Kind::Withdraw, VISIT, 66, &[65]).unwrap(),
    ] {
        assert!(a.receive(msg).is_err());
        assert_eq!(before, a.snapshot());
    }
}

fn digest(last: u8) -> Digest {
    let mut key = [b'a'; 65];
    key[63] = last;
    key[64] = 0;
    Digest(key)
}

#[test]
fn only_host_changes_custom_map_and_each_change_clears_the_guest_vote() {
    let (mut host, mut guest) = joined();
    assert_eq!(guest.custom(digest(b'0')), Err(Failure::Invalid));
    for last in b"012" {
        let old_vote = guest.ready().unwrap();
        host.receive(old_vote).unwrap();
        let before = host.snapshot();
        let key = digest(*last);
        assert_eq!(host.custom(key), Ok(true));
        guest.receive(host.update().unwrap()).unwrap();
        host.receive(old_vote).unwrap();
        agree(&host, &guest, [false; 2]);
        assert_eq!(guest.snapshot().settings.custom, Some(key));
        assert_eq!(host.snapshot().revisions[0], before.revisions[0] + 1);
        let reply = guest.check_custom(|k| k == key).unwrap().unwrap();
        host.receive(reply).unwrap();
    }
    guest.receive(host.ready().unwrap()).unwrap();
    assert_eq!(host.custom(digest(b'0')), Err(Failure::Invalid));
    agree(&host, &guest, [true, false]);
}

#[test]
fn custom_uses_both_local_copies_even_without_stock_mp_and_keeps_host_choices_on_rejoin() {
    let key = digest(b'0');
    let mut host = Room::new(true, Kit::default(), 0).unwrap();
    let mut guest = Room::new(false, Kit::default(), 0).unwrap();
    host.custom(key).unwrap();
    host.apply(Seat, Select(1)).unwrap();
    let waiting = host.snapshot();
    exchange(&mut host, &mut guest);
    assert_eq!(host.snapshot().stock, [false, true]);
    assert_eq!(guest.check_custom(|k| k == digest(b'1')), Ok(None));
    assert!(host.ready().is_err() && guest.ready().is_err());
    let reply = guest.check_custom(|k| k == key).unwrap().unwrap();
    assert_eq!(guest.check_custom(|_| true), Ok(None));
    host.receive(reply).unwrap();
    assert_eq!(host.snapshot().stock, [true; 2]);
    assert_eq!(guest.snapshot().settings.custom, Some(key));
    assert_eq!(host.snapshot().settings.map, CUSTOM as u8);
    host.receive(guest.ready().unwrap()).unwrap();
    assert_eq!(host.custom(key), Ok(false));
    agree(&host, &guest, [true, false]);
    guest.receive(host.ready().unwrap()).unwrap();
    guest.receive(host.confirm().unwrap().unwrap()).unwrap();
    host.receive(guest.confirm().unwrap().unwrap()).unwrap();
    assert!(host.committed() && guest.committed());

    host.reset_votes();
    guest.reset_votes();
    agree(&host, &guest, [false; 2]);
    assert_eq!(host.snapshot().settings, waiting.settings);
    host.release_guest().unwrap();
    assert_eq!(host.snapshot(), waiting);
    let mut replacement = Room::new(false, Kit::default(), ALL).unwrap();
    exchange(&mut host, &mut replacement);
    assert!(host.ready().is_err() && replacement.ready().is_err());
    assert_eq!(replacement.snapshot().settings.custom, Some(key));
}

#[test]
fn automatic_map_acknowledgement_preserves_the_reason_for_a_lost_vote() {
    for seat in [0, 1] {
        let (mut host, mut guest) = joined();
        host.receive(guest.ready().unwrap()).unwrap();
        let before = guest.snapshot();
        if host.apply(Seat, Select(seat)).unwrap() {
            guest.receive(host.update().unwrap()).unwrap();
            assert!(guest.snapshot().peer_cleared_vote(&before));
        }
        host.custom(digest(b'f')).unwrap();
        guest.receive(host.update().unwrap()).unwrap();
        let reply = guest.check_custom(|_| true).unwrap().unwrap();
        host.receive(reply).unwrap();
        assert!(guest.snapshot().peer_cleared_vote(&before));

        host.receive(guest.ready().unwrap()).unwrap();
        let before = guest.snapshot();
        guest.withdraw().unwrap();
        assert!(!guest.snapshot().peer_cleared_vote(&before));
    }
}

#[test]
fn delayed_custom_acknowledgement_cannot_authorize_another_map() {
    let (mut host, mut guest) = joined();
    let (a, b) = (digest(b'0'), digest(b'1'));
    host.custom(a).unwrap();
    guest.receive(host.update().unwrap()).unwrap();
    let reply = guest.check_custom(|_| true).unwrap().unwrap();
    let stale = guest.ready().unwrap();
    host.custom(b).unwrap();
    host.receive(reply).unwrap();
    host.receive(stale).unwrap();
    assert_eq!(host.snapshot().stock, [true, false]);
    assert_eq!(host.snapshot().ready, [false; 2]);
    assert!(host.ready().is_err());
    guest.receive(host.update().unwrap()).unwrap();
    assert_eq!(guest.snapshot().stock, [true, false]);
    let reply = guest.check_custom(|k| k == b).unwrap().unwrap();
    host.receive(reply).unwrap();
    agree(&host, &guest, [false; 2]);
    assert_eq!(host.snapshot().stock, [true; 2]);
    assert_eq!(host.snapshot().settings.custom, Some(b));
    host.receive(guest.ready().unwrap()).unwrap();
    assert_eq!(host.snapshot().ready, [false, true]);

    // Explicitly choosing stock La Cantina is a real edit even though both
    // archive names are Mp. A host may immediately ready on the stock mask.
    assert_eq!(host.apply(Map, Select(CUSTOM as u8)), Ok(true));
    let change = host.update().unwrap();
    let vote = host.ready().unwrap();
    guest.receive(change).unwrap();
    assert_eq!(guest.check_custom(|_| unreachable!()), Ok(None));
    guest.receive(vote).unwrap();
    agree(&host, &guest, [true, false]);
    assert_eq!(guest.snapshot().settings.custom, None);
}

#[test]
fn reject_bad_custom_slot_digest_or_extra_words_without_touching_the_room() {
    let (mut host, mut guest) = joined();
    let prior = guest.snapshot();
    assert_eq!(host.custom(digest(b'g')), Err(Failure::Invalid));
    host.custom(digest(b'9')).unwrap();
    let offer = host.update().unwrap();
    let words = offer.read::<20>(Kind::Offer, VISIT, 2).unwrap();
    for (i, value) in [
        (2, 1),
        (4, u32::from_le_bytes(*b"ABC0")),
        (19, u32::from_le_bytes(*b"aaa\0")),
    ] {
        let mut bad = words;
        bad[i] = value;
        let item = Item::new(Kind::Offer, VISIT, 2, &bad).unwrap();
        assert_eq!(guest.receive(item), Err(Failure::Invalid));
        assert_eq!(guest.snapshot(), prior);
    }
    let mut padded = [0; 21];
    padded[..20].copy_from_slice(&words);
    let stock = [words[0], words[1], words[2], words[3], 0];
    for body in [&stock[..], &padded[..19], &padded[..]] {
        let bad = Item::new(Kind::Offer, VISIT, 2, body).unwrap();
        assert_eq!(guest.receive(bad), Err(Failure::Invalid));
        assert_eq!(guest.snapshot(), prior);
    }
    assert_eq!(host.receive(offer), Err(Failure::Invalid));
    assert_eq!(guest.snapshot(), prior);
    guest.receive(offer).unwrap();
    let reply = guest.check_custom(|_| true).unwrap().unwrap();
    assert_eq!(guest.receive(reply), Err(Failure::Invalid));
    host.receive(reply).unwrap();
    agree(&host, &guest, [false; 2]);
}

#[test]
fn custom_offers_and_guest_replies_cross_a_full_packet_boundary_in_order() {
    use crate::lan::{
        PROTOCOL,
        queue::{MAX_PACKET, Queue},
    };

    let (mut host, mut guest) = joined();
    let mut red = Queue::new(73, 0).unwrap();
    let mut blue = Queue::new(73, 1).unwrap();
    for last in b"0123456789abcdef" {
        host.custom(digest(*last)).unwrap();
        red.push(host.update().unwrap()).unwrap();
    }

    let mut bytes = [0; MAX_PACKET];
    for now in [1, 2] {
        let n = red.packet(now, &mut bytes);
        assert!(n > 0 && n <= MAX_PACKET);
        red.mark_sent(now);
        assert_eq!(bytes[4], PROTOCOL);
        bytes[4] = 3;
        assert!(!blue.receive(&bytes[..n]).unwrap());
        bytes[4] = PROTOCOL;
        assert!(blue.receive(&bytes[..n]).unwrap());
        while let Some(offer) = blue.pop() {
            guest.receive(offer).unwrap();
            let reply = guest.check_custom(|_| true).unwrap().unwrap();
            blue.push(reply).unwrap();
        }
        let n = blue.packet(now, &mut bytes);
        blue.mark_sent(now);
        assert!(red.receive(&bytes[..n]).unwrap());
        while let Some(reply) = red.pop() {
            host.receive(reply).unwrap();
        }
        assert_eq!(red.flushed(), now == 2);
        assert_eq!(host.snapshot().stock, [true, now == 2]);
    }
    agree(&host, &guest, [false; 2]);
    assert_eq!(host.snapshot().settings.custom, Some(digest(b'f')));
}

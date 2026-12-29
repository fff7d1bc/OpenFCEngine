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

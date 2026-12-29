use super::*;

fn ledger() -> Ledger {
    let mut d = Ledger {
        magic: [0; 8],
        directory: 0,
        id: 0,
        ticket: 0,
        volume: 0,
        limit: 0,
        count: 0,
        checksum: 0,
        queue: [Owned::EMPTY; CAPACITY],
    };
    d.initialize(103, 21, 76);
    d
}
fn owned(n: u64) -> Owned {
    let path = format!("OpenFCEngine-replays/match-20261220-111111-001-123-{n}.fcr");
    let mut m = Owned::candidate(path.as_bytes(), 8192).unwrap();
    m.id = n;
    m.digest.fill(n as u8);
    m
}
fn entry(m: &Owned) -> Entry {
    let mut e = Entry {
        file: [0; 256],
        date: [0; 20],
        archive: [0; 16],
        sha: [0; 65],
        exe: [0; 65],
        size: m.bytes,
        modified: m.modified,
        file_id: m.id,
        directory_id: 103,
        volume: 21,
        legacy: 0,
        saved: 0,
        status: READY,
        mode: 0,
        slot: 0,
        players: 1,
        level: 0,
        custom: 0,
        assisted: 0,
        has_carry: 0,
        ticks: 0,
    };
    for (out, &code) in e.file.iter_mut().zip(&m.file) {
        *out = code as _;
    }
    e
}
#[test]
fn exact_writer_name_and_size() {
    let path = b"OpenFCEngine-replays/match-20261227-000030-888-1-0000000000.fcr";
    assert!(Owned::candidate(path, MAX_FILE as u32).is_some());
    assert!(Owned::candidate(path, MAX_FILE as u32 + 1).is_none());
    assert!(Owned::candidate(path, 0).is_none());
    for name in [
        "match-2026122-111111-001-123-4.fcr",
        "match-20261220-11111-001-123-4.fcr",
        "match-20261220-111111-01-123-4.fcr",
        "match-20261220-111111-001--4.fcr",
        "match-20261220-111111-001-123-0-4.fcr",
        "match-20261220-111111-001-123-00000000001.fcr",
        "match-20261220-111111-001-123-4.FCR",
        "match-20261220-111111-001-123-4.fcr:extra",
        "saved-20261220-111111-001-123-4.fcr",
        "subdir/match-20261220-111111-001-123-4.fcr",
    ] {
        assert!(!generated(name.as_bytes()), "{name}");
    }
    assert!(Owned::candidate(b"OpenFC-replays/match-20261227-000030-888-1-2.fcr", 1).is_none());
    let mut e = entry(&owned(1));
    assert!(from_writer(&e));
    e.file[1] = 0x100;
    assert!(!from_writer(&e));
    e.file.fill(65);
    assert!(!from_writer(&e));
}
#[test]
fn policy_is_bound_to_both_ledger_and_directory() {
    let mut d = ledger();
    assert!(d.valid(103, 21, 76));
    assert!(!d.valid(103, 21, 77));
    assert!(!d.valid(104, 21, 76));
    assert!(!d.valid(103, 20, 76));
    for n in [0, 1, 49, 50, 51, 99, 100, 101, UNKNOWN] {
        d.reset(n, 222);
        assert_eq!(d.valid(103, 21, 76), n == 50 || n == 100);
    }
    d.reset(50, 0);
    assert!(!d.valid(103, 21, 76));
    d.reset(50, 1234);
    d.count = 51;
    assert!(!d.valid(103, 21, 76));
    d.count = 50;
    d.magic[7] = b'2';
    assert!(!d.valid(103, 21, 76));
}

#[test]
fn exact_snapshot_and_keep_order() {
    let mut d = ledger();
    d.reset(50, 999);
    for id in 1..=4 {
        d.enroll(owned(id), |_| true);
    }
    let e = entry(&owned(2));
    assert!(trackable(&e));
    for other in [
        Entry { legacy: 1, ..e },
        Entry { saved: 1, ..e },
        Entry { status: 1, ..e },
    ] {
        assert!(!trackable(&other));
    }
    let mut renamed = e;
    renamed.file[0] = 77;
    for other in [
        renamed,
        Entry {
            size: e.size - 1,
            ..e
        },
        Entry { file_id: 999, ..e },
        Entry { modified: 1, ..e },
        Entry { volume: 8, ..e },
        Entry {
            directory_id: 1,
            ..e
        },
    ] {
        assert!(d.index(&other).is_none());
    }
    assert_eq!(d.index(&e), Some(1));
    assert_eq!(d.digest(1), &[2; 65]);
    d.forget(1);
    assert_eq!(d.items(), &[owned(1), owned(3), owned(4)]);
    assert_eq!(d.queue[3], Owned::EMPTY);
    d.reset(100, 77);
    assert_eq!(d.count, 0);
    assert!(d.queue.iter().all(|x| *x == Owned::EMPTY));
}

#[test]
fn overflow_must_be_saved_before_removal() {
    for limit in [50, 100] {
        let mut d = ledger();
        d.reset(limit, 250);
        for id in 1..=limit {
            assert!(
                d.enroll(owned(id.into()), |s| {
                    assert_eq!(s.count, id);
                    true
                })
                .is_none()
            );
        }
        let same_name = Owned {
            id: 555,
            ..owned(4)
        };
        let same_id = Owned {
            id: 3,
            ..owned(777)
        };
        for item in [same_name, same_id] {
            d.enroll(item, |_| panic!("duplicate enrollment"));
        }
        assert!(
            d.enroll(owned(222), |s| {
                assert_eq!(s.queue[0], owned(2));
                false
            })
            .is_none()
        );
        let (retired, digest) = d.enroll(owned(223), |_| true).unwrap();
        assert_eq!((retired.directory_id, retired.volume), (103, 21));
        assert_eq!(retired.folder(), Some(c"OpenFCEngine-replays"));
        assert!(owned(2).matches(&retired));
        assert_eq!(digest, owned(2).digest);
        d.queue[0].file[0] = 0;
        assert!(d.enroll(owned(224), |_| true).is_none());
        d.queue[0].bytes = 0;
        assert!(d.enroll(owned(225), |_| true).is_none());
    }
}

#[test]
fn a_saved_copy_in_the_queue_is_never_an_automatic_removal_target() {
    let mut d = ledger();
    d.reset(50, 250);
    for id in 1..=50 {
        assert!(d.enroll(owned(id), |_| true).is_none());
    }
    // A readable ledger can still contain a bad row. Keep the identity
    // and digest intact so the name alone must exclude a saved copy.
    let mut name = [0; 64];
    for (out, code) in name
        .iter_mut()
        .zip("saved-20261220-111111-001-123-1.fcr".encode_utf16())
    {
        *out = code;
    }
    d.queue[0].file = name;
    assert!(d.enroll(owned(51), |_| true).is_none());
    assert_eq!(d.queue[0], owned(2));
    assert_eq!(d.queue[49], owned(51));
}

#[test]
fn complete_stock_visit_only_and_never_the_airport() {
    for (campaign, slot, count) in [(0, PA, 6), (1, MISSION, 8)] {
        for n in 0..count {
            let mut r = Recording::empty();
            r.progress[MODE] = campaign;
            r.progress[slot] = n;
            let name = stock::archive(campaign != 0, n, false).unwrap();
            let digest = stock::digest(name.to_bytes()).unwrap();
            r.archive[..name.to_bytes_with_nul().len()].copy_from_slice(name.to_bytes_with_nul());
            r.sha.copy_from_slice(digest.to_bytes_with_nul());
            assert!(!eligible(&r));
            r.complete = 1;
            assert_eq!(eligible(&r), campaign == 0 || n != 6);
            r.custom = 1;
            assert!(!eligible(&r));
            r.custom = 0;
            r.sha[1] ^= 1;
            assert!(!eligible(&r));
            r.sha[1] ^= 1;
            r.archive[0] ^= 1;
            assert!(!eligible(&r));
        }
    }
}

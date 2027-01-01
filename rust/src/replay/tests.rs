use super::*;
use crate::{file_crc::crc32, profile::progress};
use std::fmt::Write;

fn tape(rows: &[&str]) -> String {
    tape_for(1, rows)
}

fn tape_for(players: u8, rows: &[&str]) -> String {
    tape_with(players, 0, "", rows)
}

fn tape_with(players: u8, mode: u8, extension: &str, rows: &[&str]) -> String {
    tape_on(players, mode, "Slim", 0, extension, rows)
}

fn tape_on(
    players: u8,
    mode: u8,
    archive: &str,
    slot: u8,
    extension: &str,
    rows: &[&str],
) -> String {
    let mut progress = [0u8; progress::BYTES];
    progress[progress::PA] = slot;
    progress[progress::PLAYERS] = players;
    progress[progress::MODE] = mode;
    progress[24..26].fill(16);
    progress[26..28].fill(32);
    let hex = progress.iter().fold(String::new(), |mut s, b| {
        write!(&mut s, "{b:02x}").unwrap();
        s
    });
    let head = format!(
        "H version=1 exe={:064x} archive={archive} sha={:064x} progress={hex}{extension}",
        1, 2
    );
    let mut text = String::new();
    for (i, s) in std::iter::once(head.as_str())
        .chain(rows.iter().copied())
        .enumerate()
    {
        let body = format!("{} n={i} {}", &s[..1], &s[2..]);
        writeln!(&mut text, "{:08x} {body}", crc32(body.as_bytes())).unwrap();
    }
    text
}

fn read(text: &str) -> Option<Recording> {
    indexed(text, None)
}

fn indexed(text: &str, shortcuts: Option<&mut v1::Shortcuts>) -> Option<Recording> {
    v1::scan(lines(text)?, false, None, None, shortcuts)
}

fn lines(text: &str) -> Option<v1::Lines<impl FnMut(&mut [u8]) -> bool + '_>> {
    let mut input = text.as_bytes();
    let len = input.len();
    v1::Lines::new(
        move |buf| {
            buf.copy_from_slice(&input[..buf.len()]);
            input = &input[buf.len()..];
            true
        },
        len,
    )
}

const SEED: &str = "S seed=7";
const INPUT: &str = "T tick=1 clock=8 delta=8 a=22 b=44 other=9";
const END: &str = "Z tick=1 reason=leave";
const JUMP: &str = "K tick=1 player=0 code=003fd863";
const HEAL: &str = "K tick=1 player=1 code=0000004e";

#[test]
fn v1_allows_padded_values_but_requires_exact_row_numbers() {
    // CRCs computed independently with zlib over the body, excluding LF.
    let seed = "7f3b89a7 S n=0 seed=007\n";
    let mut buffer = [0; LINE];
    let row = lines(seed).unwrap().read(&mut buffer).unwrap();
    assert_eq!((row.kind, v1::seed(row.fields)), (b'S', Some(7)));
    for bad in [
        "b7a3b3b2 S n=00 seed=007\n",
        "90f9e299 S n=1 seed=007\n",
        "7f3b89a7 S n=0 seed=008\n",
    ] {
        assert!(lines(bad).unwrap().read(&mut buffer).is_none());
    }

    let sample = "T tick=01 clock=002 delta=3 a=04 b=5 other=06";
    let recording = tape(&[SEED, sample, END]);
    assert!(read(&recording).is_some());
    assert!(read(&tape(&[SEED, sample, "Z tick=01 reason=leave"])).is_none());
}

#[test]
fn a_header_probe_can_identify_a_tape_that_fails_the_full_scan() {
    let missing_footer = tape(&[SEED, INPUT]);
    let probe = v1::scan(lines(&missing_footer).unwrap(), true, None, None, None).unwrap();
    assert_eq!(&probe.archive[..4], b"Slim");
    assert_eq!(probe.ticks, 0);
    assert!(read(&missing_footer).is_none());
}

#[test]
fn shared_results_are_opt_in_and_only_for_two_player_assault() {
    let rows = [SEED, INPUT, END];
    let plan = |players, mode, ext| read(&tape_with(players, mode, ext, &rows));
    assert_eq!(plan(2, 0, "").unwrap().ballot, 0);
    assert_eq!(plan(2, 0, " ballot=1").unwrap().ballot, 1);
    for bad in [" ballot=1 ballot=1", " ballot=0", " ballot=2"] {
        assert!(plan(2, 0, bad).is_none());
    }
    assert!(plan(1, 0, " ballot=1").is_none());
    assert!(plan(2, 1, " ballot=1").is_none());
}

#[test]
fn custom_records_both_pilots_locally_and_over_lan() {
    let rows = [SEED, INPUT, "P tick=1", JUMP, HEAL, END];
    for (ext, ballot) in [(" custom=1", 0), (" custom=1 ballot=1", 1)] {
        let r = read(&tape_on(2, 0, "Mp", 4, ext, &rows)).unwrap();
        let mut entry = catalogue::Entry::from(catalogue::ReplayFile::identity(1, 2));
        entry.identify(&r);
        assert_eq!((entry.players, entry.slot, entry.custom), (2, 4, 1));
        assert_eq!(r.ballot, ballot);
    }
    let plan = |n, mode, name, slot| {
        read(&tape_on(
            n,
            mode,
            name,
            slot,
            " custom=1",
            &[SEED, INPUT, END],
        ))
    };
    assert!(plan(1, 0, "Mp", 4).is_some());
    for n in [0, 3] {
        assert!(plan(n, 0, "Mp", 4).is_none());
    }
    assert!(plan(2, 1, "Mp", 4).is_none());
    assert!(plan(2, 0, "Mp", 0).is_none());
    assert!(plan(2, 0, "Slim", 4).is_none());
}

#[test]
fn unknown_header_options_cannot_silently_change_a_recording() {
    let rows = [SEED, INPUT, END];
    assert!(read(&tape_with(1, 0, " unknown=1.5", &rows)).is_none());
    assert!(read(&tape_on(2, 0, "Mp", 4, " custom=1 unknown=1.5", &rows)).is_none());
}

#[test]
fn opening_point_requests_are_distinct_from_legacy_grants() {
    for id in [5, 6, 11, 12] {
        let fields = format!("tick=1 action={id}");
        assert_eq!(v1::assist(&fields, 1), Some(id));
        assert!(
            read(&tape(&[
                SEED,
                INPUT,
                &format!("A {fields}"),
                "D tick=1 action=resume",
                END
            ]))
            .is_some()
        );
    }
    assert_eq!(v1::assist("tick=1 action=13", 1), None);
    assert_eq!(v1::assist("tick=1 action=011", 1), None);
}

#[test]
fn original_shortcuts_are_ordered_per_listener_and_independent_of_pause_actions() {
    let rows = [
        SEED,
        INPUT,
        "P tick=1",
        JUMP,
        HEAL,
        "A tick=1 action=2",
        "D tick=1 action=resume",
        "E tick=1 kind=menu-clock clock=17",
        "T tick=2 clock=16 delta=8 a=0 b=0 other=17",
        "T tick=3 clock=24 delta=8 a=0 b=0 other=25",
        "T tick=4 clock=32 delta=8 a=0 b=0 other=33",
        "E tick=4 kind=map-clock clock=20",
        "K tick=4 player=1 code=0000004e",
        "Z tick=4 reason=leave",
    ];
    let mut keys = v1::Shortcuts::default();
    let plan = indexed(&tape_for(2, &rows), Some(&mut keys)).unwrap();
    assert_eq!(
        (plan.ticks, plan.states, plan.map_clocks, plan.assisted),
        (4, 1, 1, 0)
    );
    for tick in 0..=5 {
        for player in 0..2 {
            assert_eq!(
                keys.due(tick, player),
                tick == 1 || (tick == 4 && player == 1)
            );
        }
    }
    // Linked visits start with an empty schedule, even if an index is reused.
    indexed(&tape(&[SEED, INPUT, END]), Some(&mut keys)).unwrap();
    assert!(!keys.due(1, 0) && !keys.due(4, 1));
}

#[test]
fn misplaced_unrecognized_or_ambiguous_shortcuts_reject_the_visit() {
    assert!(read(&tape(&[SEED, INPUT, HEAL, END])).is_none());
    assert!(
        read(&tape(&[
            SEED,
            "K tick=0 player=0 code=0000004e",
            INPUT,
            END
        ]))
        .is_none()
    );
    for invalid in [
        vec![HEAL, JUMP],
        vec![JUMP, JUMP],
        vec![HEAL, HEAL],
        vec!["K tick=1 player=2 code=0000004e"],
        vec!["K tick=1 player=00 code=0000004e"],
        vec!["K tick=1 player=0 code=00000000"],
        vec!["K tick=1 player=0 code=0000004E"],
        vec!["K tick=1 player=0 code=4e"],
        vec!["K tick=1 player=0 code=0000004e extra=0"],
        vec!["K tick=2 player=0 code=0000004e"],
        vec!["D tick=1 action=leave", JUMP],
        vec!["D tick=1 action=resume", JUMP],
        vec!["A tick=1 action=2", JUMP],
        vec![JUMP, "P tick=1"],
        vec![JUMP, "E tick=1 kind=map-clock clock=8"],
    ] {
        let mut rows = vec![SEED, INPUT];
        rows.extend(invalid);
        rows.push(END);
        assert!(read(&tape_for(2, &rows)).is_none(), "{rows:?}");
    }
}

#[test]
fn command_sequence_crosses_io_blocks_without_retaining_the_visit() {
    let mut rows = vec!["B blocks=4", SEED, INPUT];
    rows.extend(["E tick=1 kind=spawn id=401"; 1024]);
    rows.push(END);
    let mut text = tape(&rows);
    let r = read(&text).unwrap();
    assert_eq!((r.ticks, r.batch_count, r.batches[0]), (1, 1, 4));
    assert_eq!(r.cameras, [crate::profile::settings::Camera::ORIGINAL; 2]);
    text.pop();
    assert!(read(&text).is_none());
    text.push('\n');
    assert!(read(&text.replace("401", "402")).is_none());
}

#[test]
fn observations_are_neither_commands_nor_ticks() {
    let row = "E tick=1 kind=map-clock clock=9";
    assert!(read(&tape(&[SEED, INPUT, row, END])).is_some());
    assert!(read(&tape(&[SEED, INPUT, row, row, END])).is_none());
    assert!(read(&tape(&[SEED, INPUT, "P tick=2", END])).is_none());
    assert!(
        read(&tape(&[
            SEED,
            INPUT,
            "D tick=01 action=leave",
            "A tick=1 action=6",
            END
        ]))
        .is_none()
    );
    assert!(read(&tape(&[INPUT, END])).is_none());
    assert!(read(&tape(&[SEED, INPUT, END, SEED])).is_none());
}

#[test]
fn menu_clocks_follow_one_dialog_on_the_same_sample() {
    let resume = "D tick=1 action=resume cameras=007f010007110004";
    let leave = "D tick=1 action=leave";
    let clock = "E tick=1 kind=menu-clock clock=4294967295";
    let map = "E tick=1 kind=map-clock clock=40";
    for action in [resume, leave] {
        let r = read(&tape(&[SEED, INPUT, map, action, clock, END])).unwrap();
        assert_eq!((r.ticks, r.map_clocks), (1, 1));
        assert!(read(&tape(&[SEED, INPUT, action, END])).is_some());
    }
    let next = "T tick=2 clock=20 delta=8 a=1 b=2 other=30";
    assert!(
        read(&tape(&[
            SEED,
            INPUT,
            resume,
            clock,
            next,
            "D tick=2 action=leave",
            "E tick=2 kind=menu-clock clock=0",
            "Z tick=2 reason=leave",
        ]))
        .is_some()
    );
    for invalid in [
        vec![clock],
        vec![resume, map, clock],
        vec![resume, clock, map],
        vec![resume, clock, clock],
        vec![resume, clock, leave, clock],
        vec![resume, "E tick=2 kind=menu-clock clock=1"],
        vec![resume, "E tick=1 kind=menu-clock clock=01"],
        vec![resume, "E tick=1 kind=menu-clock clock=4294967296"],
        vec![resume, "E tick=1 kind=menu-clock clock=0 extra=0"],
        vec![resume, "E tick=1 clock=0 kind=menu-clock"],
        vec![resume, "E kind=menu-clock tick=1 clock=0"],
    ] {
        let mut rows = vec![SEED, INPUT];
        rows.extend(invalid);
        rows.push(END);
        assert!(read(&tape(&rows)).is_none(), "{rows:?}");
    }
}

#[test]
fn camera_edits_and_malformed_legacy_endings() {
    let resume = "D tick=01 action=resume cameras=007f010007110004";
    let Some(v1::Dialog::Resume(Some(pair))) = v1::dialog(&resume[2..], 1) else {
        panic!("missing camera pair")
    };
    assert_eq!(pair[1].cycle, 17);
    let p = "P tick=1";
    let pause = "Z tick=1 reason=window-close pause=1";
    assert!(read(&tape(&[SEED, INPUT, p, resume, END])).is_some());
    assert!(read(&tape(&[SEED, INPUT, p, resume, pause])).is_none());
    let r = read(&tape(&[SEED, INPUT, p, pause])).unwrap();
    assert_eq!((r.close_tick, r.close_in_pause), (1, 1));
    assert!(read(&tape(&[SEED, INPUT, p, "Z tick=1 reason=exit pause=1"])).is_none());
    assert!(
        read(&tape(&[
            SEED,
            INPUT,
            "D tick=1 action=resume cameras=007f010007000004",
            END
        ]))
        .is_none()
    );
}

#[test]
fn inspect_the_last_note_even_when_the_list_is_full() {
    let mut rows = vec![SEED, INPUT];
    rows.extend(["E tick=1 kind=mark"; MARKS]);
    rows.extend(["E tick=1 kind=bookmark text=415a", END]);
    let good = tape(&rows);
    assert!(read(&good).is_some());
    rows[MARKS + 2] = "E tick=1 kind=bookmark text=4100";
    assert!(read(&tape(&rows)).is_none());
}
#[test]
fn annotation_preserves_equal_tick_order_and_every_existing_row() {
    let source = tape(&[SEED, INPUT, "P tick=1", JUMP, "E tick=1 kind=mark", END]);
    let lines = lines(&source).unwrap();
    let note = |tick, c| {
        let mut text = [0; NOTE + 1];
        text[0] = c;
        Mark {
            tick,
            elapsed: 0,
            text,
        }
    };
    let mut copy = Vec::new();
    let out = output::annotate(lines, &[note(1, b'Z'), note(0, b'X'), note(1, b'A')], |s| {
        copy.extend_from_slice(s);
        true
    })
    .unwrap();
    assert_eq!(out.rows, 10);
    assert_eq!(out.bytes, copy.len());
    let saved = std::str::from_utf8(&copy).unwrap();
    assert_eq!(
        saved,
        tape(&[
            SEED,
            "E tick=0 kind=bookmark text=58",
            INPUT,
            "P tick=1",
            JUMP,
            "E tick=1 kind=mark",
            "E tick=1 kind=bookmark text=5a",
            "E tick=1 kind=bookmark text=41",
            END
        ])
    );
    assert_eq!(read(saved).unwrap().complete, 0);
    assert_eq!(catalogue::tail(&copy, copy.len() as u64), Ok(1));
    copy.pop();
    assert_eq!(
        catalogue::tail(&copy, copy.len() as u64),
        Err(catalogue::INCOMPLETE)
    );
    assert_eq!(
        catalogue::tail(b"\n00000000 Z n=7 tick=1 reason=exit\n", 230),
        Err(catalogue::DAMAGED)
    );
}

#[test]
fn rejected_load_is_identifiable_but_never_playable() {
    let load = tape(&[SEED, "B blocks=4", "Z tick=0 reason=load-failed"]);
    let status = |bytes: &[u8]| catalogue::tail(bytes, bytes.len() as u64);
    assert_eq!(status(load.as_bytes()), Err(catalogue::LOAD_FAILED));
    assert!(read(&load).is_none());
    // Neither an unrelated empty ending nor a damaged checksum is a load failure.
    let empty = tape(&[SEED, "Z tick=0 reason=leave"]);
    assert_eq!(status(empty.as_bytes()), Err(catalogue::DAMAGED));
    let broken = empty.replace("reason=leave", "reason=load-failed");
    assert_eq!(status(broken.as_bytes()), Err(catalogue::DAMAGED));
}

#[test]
fn automatic_retention_requires_a_complete_unmarked_match() {
    let p = "P tick=1";
    assert_eq!(read(&tape(&[SEED, INPUT, p, END])).unwrap().complete, 1);
    for rows in [
        vec![SEED, INPUT, END],
        vec![SEED, INPUT, p, "Z tick=1 reason=exit"],
        vec![SEED, INPUT, p, "E tick=1 kind=mark-v2", END],
        vec![SEED, INPUT, p, "E tick=1 kind=bookmark", END],
        vec![SEED, INPUT, p, "Z tick=1 reason=retry"],
    ] {
        assert_eq!(read(&tape(&rows)).unwrap().complete, 0);
    }
}

#[test]
fn catalog_orders_ties_and_preserves_a_file_identity() {
    use catalogue::{Catalog, Entry, ReplayFile};
    let mut catalog = Catalog::try_new().unwrap();
    let mut source = ReplayFile {
        modified: 1,
        directory_id: 12,
        ..ReplayFile::identity(0, 44)
    };
    source.file[0] = b'b'.into();
    let mut first = Entry::from(source);
    first.identify(&read(&tape(&[SEED, INPUT, END])).unwrap());
    assert_eq!(
        (first.level, first.players, first.source.file_id),
        (1, 1, 44)
    );
    let old = ReplayFile {
        legacy: 1,
        ..source
    };
    assert_eq!(source.folder(), Some(c"OpenFCEngine-replays"));
    assert_eq!(old.folder(), Some(c"OpenFC-replays"));
    let unknown = ReplayFile { legacy: 2, ..old };
    assert_eq!(unknown.folder(), None);
    catalog.insert(unknown.into());
    catalog.insert(old.into());
    catalog.insert(first);
    catalog.insert(
        ReplayFile {
            modified: 2,
            file_id: 33,
            ..old
        }
        .into(),
    );
    source.file[0] = b'a'.into();
    source.file_id = 55;
    catalog.insert(source.into());
    let entries = catalog.entries();
    assert_eq!(entries.len(), 4);
    assert_eq!(entries[0].source.file_id, 33);
    assert_eq!(entries[1].source.file_id, 55);
    assert_eq!(entries[2].source.legacy, 0);
    assert_eq!(entries[2].level, 1);
    assert_eq!(entries[3].source.legacy, 1);
}

#[test]
fn catalog_counts_oversized_files_from_both_folders_before_probing() {
    use catalogue::{Catalog, ReplayFile};
    let mut catalog = Catalog::try_new().unwrap();
    let limit = 256 * 1024 * 1024;
    for (legacy, size) in [(0, limit + 1), (1, 1_u64 << 32)] {
        catalog.insert(
            ReplayFile {
                size,
                legacy,
                ..ReplayFile::identity(1, size)
            }
            .into(),
        );
    }
    catalog.inspect(|_| panic!("oversized file reached the probe"));
    assert_eq!(
        (catalog.oversized, catalog.omitted, catalog.errors),
        (2, 0, 0)
    );

    for size in [0, limit] {
        catalog.insert(
            ReplayFile {
                size,
                modified: size,
                ..ReplayFile::identity(1, size)
            }
            .into(),
        );
    }
    let mut probed = Vec::new();
    catalog.inspect(|entry| {
        probed.push(entry.source.size);
        true
    });
    assert_eq!(probed, [limit, 0]);
    catalog.clear();
    assert_eq!(catalog.oversized, 0);
}

#[test]
fn catalog_limits_probes_and_reuses_space_across_refreshes() {
    use catalogue::{Catalog, MAX_ENTRIES, ReplayFile};
    assert_eq!(MAX_ENTRIES, 512);
    let mut catalog = Catalog::try_new().unwrap();
    let storage = catalog.entries().as_ptr();
    for modified in 0..MAX_ENTRIES as u64 + 10 {
        catalog.insert(
            ReplayFile {
                modified,
                ..ReplayFile::identity(1, modified)
            }
            .into(),
        );
    }
    // Even the newest file cannot displace a survivor if it exceeds the limit.
    catalog.insert(
        ReplayFile {
            modified: u64::MAX,
            size: MAX_FILE as u64 + 1,
            ..ReplayFile::identity(1, 999)
        }
        .into(),
    );
    assert_eq!(catalog.oversized, 1);
    // A late older file is omitted without replacing the oldest survivor.
    catalog.insert(ReplayFile::identity(1, 99).into());
    assert_eq!(catalog.entries().len(), MAX_ENTRIES);
    assert_eq!(catalog.omitted, 11);
    assert_eq!(catalog.entries().last().unwrap().source.modified, 10);
    let mut probes = 0;
    catalog.inspect(|e| {
        probes += 1;
        e.source.modified % 2 == 0
    });
    assert_eq!(probes, MAX_ENTRIES);
    assert_eq!(catalog.errors as usize, MAX_ENTRIES / 2);
    assert_eq!(catalog.entries().len(), MAX_ENTRIES / 2);
    for (index, entry) in catalog.entries().iter().rev().enumerate() {
        assert_eq!(entry.source.modified, 10 + 2 * index as u64);
    }
    catalog.clear();
    assert!(catalog.entries().is_empty());
    assert_eq!((catalog.omitted, catalog.errors), (0, 0));
    assert_eq!(catalog.entries().as_ptr(), storage);
}

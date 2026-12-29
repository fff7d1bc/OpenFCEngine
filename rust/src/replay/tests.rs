use super::*;
use crate::{file_crc::crc32, profile::progress};
use std::fmt::Write;

fn tape(rows: &[&str]) -> String {
    let mut progress = [0u8; progress::BYTES];
    progress[19] = 1;
    progress[24..26].fill(16);
    progress[26..28].fill(32);
    let hex = progress.iter().fold(String::new(), |mut s, b| {
        write!(&mut s, "{b:02x}").unwrap();
        s
    });
    let head = format!(
        "H version=1 exe={:064x} archive=Slim sha={:064x} progress={hex}",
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
    let mut input = text.as_bytes();
    let len = input.len();
    let lines = v1::Lines::new(
        |buf| {
            buf.copy_from_slice(&input[..buf.len()]);
            input = &input[buf.len()..];
            true
        },
        len,
    )?;
    v1::scan(lines, false, None, None)
}

const SEED: &str = "S seed=7";
const INPUT: &str = "T tick=1 clock=8 delta=8 a=22 b=44 other=9";
const END: &str = "Z tick=1 reason=leave";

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
    let source = tape(&[SEED, INPUT, "P tick=1", "E tick=1 kind=mark", END]);
    let mut data = source.as_bytes();
    let lines = v1::Lines::new(
        |buf| {
            buf.copy_from_slice(&data[..buf.len()]);
            data = &data[buf.len()..];
            true
        },
        source.len(),
    )
    .unwrap();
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
    assert_eq!(out.rows, 9);
    assert_eq!(out.bytes, copy.len());
    let saved = std::str::from_utf8(&copy).unwrap();
    assert_eq!(
        saved,
        tape(&[
            SEED,
            "E tick=0 kind=bookmark text=58",
            INPUT,
            "P tick=1",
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
    use catalogue::{Entry, MAX_ENTRIES, READY};
    assert_eq!(MAX_ENTRIES, 512);
    let sample = Entry {
        file: [0; 256],
        date: [0; 20],
        archive: [0; 16],
        exe: [0; 65],
        sha: [0; 65],
        size: 0,
        modified: 1,
        file_id: 44,
        directory_id: 12,
        volume: 0,
        legacy: 0,
        saved: 0,
        status: READY,
        mode: 0,
        slot: 0,
        players: 0,
        level: 0,
        custom: 0,
        assisted: 0,
        has_carry: 0,
        ticks: 0,
    };
    let mut first = sample;
    first.identify(&read(&tape(&[SEED, INPUT, END])).unwrap());
    assert_eq!((first.level, first.players, first.file_id), (1, 1, 44));
    let mut entries = [first, first];
    let mut old = sample;
    old.legacy = 1;
    assert_eq!(first.folder(), Some(c"OpenFCEngine-replays"));
    assert_eq!(old.folder(), Some(c"OpenFC-replays"));
    assert_eq!(Entry { legacy: 2, ..old }.folder(), None);
    let recent = Entry {
        modified: 2,
        file_id: 33,
        ..old
    };
    catalogue::insert(&mut entries, 0, old);
    catalogue::insert(&mut entries, 1, first);
    catalogue::insert(&mut entries, 2, recent);
    assert_eq!(entries[0].file_id, 33);
    assert_eq!(entries[1].legacy, 0);
    assert_eq!(entries[1].level, 1);
}

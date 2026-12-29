use super::*;

fn live() -> Live {
    Live::new(Visit::new(7, c"Lax1", c"mission"))
}

#[test]
fn requests_are_latched_until_a_submission_not_a_repeat_or_pause() {
    let mut l = Live::new(Visit::new(0, c"", c""));
    assert!(!l.key(true, true));
    l = live();
    assert_eq!(
        l.status(false, false, true),
        c"IN PLAY   F9   SAVE FRAME REPORT"
    );
    assert_eq!(
        l.status(false, true, false),
        c"IN PLAY   F8 OR BOTH STICKS   SAVE FRAME REPORT"
    );
    assert!(!l.key(true, false));
    assert!(l.key(true, true));
    assert!(l.key(false, false));
    assert!(!l.key(false, true));
    assert_eq!(l.submit(Sample::default(), false), Request::Save(1));
    assert!(l.key(true, true));
    l.cancel();
    assert_eq!(l.submit(Sample::default(), false), Request::None);
    assert!(l.key(true, true));
    assert_eq!(l.submit(Sample::default(), true), Request::Busy);
    assert!(l.key(true, true));
    assert_eq!(l.submit(Sample::default(), true), Request::None);
    l.completed(true);
    assert_eq!(
        l.status(false, false, true),
        c"ONE SAVED. BUSY DURING NEXT REQUEST. TRY AGAIN."
    );
    assert!(l.key(false, true));
    assert!(l.key(true, true));
    assert_eq!(l.submit(Sample::default(), false), Request::Save(2));
    l.start_failed();
    assert_eq!(
        l.status(false, false, false),
        c"REPORT FAILED. CHECK LOG FOLDER AND VIDEO."
    );
    l.completed(false);
    assert_eq!(
        l.status(false, true, true),
        c"REPORT FAILED. CHECK DISK SPACE AND PERMISSIONS."
    );
    l.completed(true);
    assert_eq!(
        l.status(true, false, false),
        c"SAVING REPORT IN OPENFCENGINE-LOGS..."
    );
    assert_eq!(
        l.status(false, false, false),
        c"REPORT SAVED IN OPENFCENGINE-LOGS."
    );
}

#[test]
fn snapshots_order_the_last_96_submissions_and_own_their_data() {
    let mut l = live();
    for tick in 1..=203 {
        l.submit(
            Sample {
                tick,
                ..Sample::default()
            },
            false,
        );
    }
    let snapshot = l.snapshot(c"engine", None, 0, 2);
    for tick in 204..=310 {
        l.submit(
            Sample {
                tick,
                ..Sample::default()
            },
            false,
        );
    }
    assert!(snapshot.samples.ordered().map(|s| s.tick).eq(108..=203));
    assert!(l.samples.ordered().map(|s| s.tick).eq(215..=310));
}

#[test]
fn version_two_keeps_line_breaks_and_ascii_escapes() {
    let mut l = live();
    l.key(true, true);
    l.submit(
        Sample {
            tick: 42,
            update: 84,
            ..Sample::default()
        },
        false,
    );
    let s = l.snapshot(c"engine", Some(c"a\\b\"c"), 45, 4);
    let mut display = Display::default();
    display.label("device\né");
    let mut report = String::new();
    s.write(&mut report, Pixels { w: 2, h: 3 }, &display, c"frame")
        .unwrap();
    assert_eq!(
        report,
        r#"{"version":2,"visit":7,"serial":1,"engine":"engine","archive":"Lax1","mission_sha256":"mission","recording":"a\\b\"c","frame_sha256":"frame","width":2,"height":3,"window":[0,0],"output":[0,0],"appearance":45,"texture":4,"hd":0,"wide":0,"msaa":0,"device":"device???","submissions":[
{"tick":42,"update":84,"clock":0,"delta":0,"gap_us":0,"update_draw_us":0,"draw_submit_us":0,"media_id":0,"media_origin":0,"media_flags":0}
]}
"#
    );
}

#[test]
fn version_two_fits_with_all_fields_at_their_largest() {
    let label = std::ffi::CString::new(vec![b'"'; 300]).unwrap();
    let mut l = Live::new(Visit::new(u32::MAX, &label, &label));
    l.serial = u32::MAX;
    let n = u32::MAX;
    let sample = Sample {
        tick: n,
        update: n,
        clock: n,
        delta: n,
        gap_us: n,
        update_draw_us: n,
        draw_submit_us: n,
        media_id: n,
        media_origin: n,
        media_flags: n,
    };
    for _ in 0..HISTORY {
        l.submit(sample, false);
    }
    let s = l.snapshot(&label, Some(&label), n, 4);
    let frame = Pixels {
        w: i32::MAX,
        h: i32::MAX,
    };
    let mut d = Display {
        hd: 1,
        wide: 1,
        msaa: 16,
        window: frame,
        output: frame,
        ..Display::default()
    };
    d.label(label.to_str().unwrap());
    let mut out = String::new();
    s.write(&mut out, frame, &d, &label).unwrap();
    assert!(out.len() < MAX_JSON);
    assert_eq!(out.lines().count(), 2 + HISTORY);
}

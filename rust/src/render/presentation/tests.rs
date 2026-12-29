use super::*;
use crate::render::classic::{brightness, midtone};

fn hd() -> Timeline {
    let mut time = Timeline::default();
    time.set_target(mode::target(2, 1), 1);
    time
}
fn view(wide: bool, map: bool) -> View {
    View {
        wide,
        map,
        stats: Stats {
            packets: 7,
            triangles: 11,
            uploads: 2,
            art_uploads: 3,
            msaa: 4,
            ..Stats::default()
        },
    }
}

#[test]
fn original_can_capture_without_becoming_hd() {
    let mut t = Timeline::default();
    assert!(!t.capturing(true));
    t.comparison.arm(true);
    assert!(!t.active(true));
    assert!(t.capturing(true));
    assert_eq!(t.dimensions(), mode::COMPARISON);
    assert_eq!(Timeline::camera_margin(t.margin(true), || 2), 214);
    t.comparison.wait_for_pixels(51, 4);
    assert!(!t.comparison.hold(3, true));
    assert!(!t.comparison.hold(4, true));
    assert_eq!(t.pause(true, true), None);
    t.comparison.wait_for_pixels(51, 4);
    assert!(t.comparison.hold(4, true));
    assert_eq!(t.pause(true, true), Some(Pause::Original));
    assert_eq!(t.pause(true, false), None);
    t.discard();
    assert_eq!(t.generation, 1);
    assert!(t.play_ready(true, 51));
    assert!(!t.comparison.armed);
    assert_eq!(Timeline::camera_margin(t.margin(true), || panic!()), 0);
}

#[test]
fn losing_a_right_camera_consumes_the_half_and_cancels_the_pair() {
    let mut t = hd();
    t.step(22, false);
    t.first = Some(view(true, false));
    assert!(!t.play_ready(true, 22));
    let lost = t.begin();
    assert!(t.can_pair(lost, true));
    assert!(t.begin().is_none());
    assert_eq!(t.pause(true, true), None);
    assert!(!t.can_pair(Some(view(false, false)), true));
    assert!(!t.can_pair(Some(view(true, true)), true));
    t.map = true;
    assert!(!t.can_pair(lost, true));
}

#[test]
fn a_buffered_view_requires_a_complete_draw_before_publication() {
    let mut t = hd();
    let camera = view(true, false);
    for (tick, failure) in [(1, FrameResult::Refused), (2, FrameResult::Failed)] {
        assert!(t.frame(FrameResult::Buffered, tick, None, camera).is_none());
        assert!(t.first.is_some() && t.image.is_none());
        assert_eq!(t.counts.skipped, tick - 1);
        let left = t.begin();
        assert!(t.frame(failure, tick, left, camera).is_none());
        assert!(t.first.is_none() && t.image.is_none());
        assert_eq!((t.counts.submitted, t.counts.skipped), (0, tick));
    }
    t.frame(FrameResult::Buffered, 3, None, camera);
    let left = t.begin();
    let (image, stats) = t.frame(FrameResult::Complete, 3, left, camera).unwrap();
    assert_eq!((image.tick, stats.packets, t.visit.pairs), (3, 14, 1));
    assert_eq!((t.counts.submitted, t.counts.skipped), (1, 2));
}

#[test]
fn only_shown_replaces_the_pause_image_even_when_the_serial_wraps() {
    let mut t = hd();
    t.counts.submitted = u32::MAX;
    t.present(PresentResult::Shown, 43);
    t.submit(6, None, view(true, false));
    assert_eq!(t.present(PresentResult::Hidden, 0), Swap::Held);
    assert_eq!(t.present(PresentResult::Retry, 0), Swap::Software);
    assert_eq!((t.counts.shown, t.counts.skipped), (1, 2));
    assert_eq!(t.pause(true, true), Some(Pause::Displayed(43)));
    assert_eq!(t.present(PresentResult::Shown, 17), Swap::Shown(0));
    assert_eq!(t.pause(true, true), Some(Pause::Displayed(17)));
    assert_eq!(t.present(PresentResult::Failed, 0), Swap::Software);
    assert_eq!((t.counts.shown, t.counts.skipped), (2, 2));
    t.release();
    assert_eq!(t.pause(true, true), None);
}

#[test]
fn tactical_ribbons_block_replay_and_statistics_count_the_pair_once() {
    let mut t = hd();
    let (image, s) = t.submit(5, Some(view(false, true)), view(true, false));
    assert_eq!(
        (image.tick, image.maps, image.wide, image.msaa),
        (5, 1, true, 4)
    );
    assert_eq!((s.packets, s.triangles, s.uploads), (14, 22, 2));
    assert_eq!(
        (
            t.visit.pairs,
            t.visit.left_wide,
            t.visit.right_wide,
            t.visit.expanded
        ),
        (1, 0, 1, 1)
    );
    assert_eq!((t.visit.uploads, t.counts.submitted), (3, 1));
    assert!(!t.replayable(5));
    let (image, _) = t.submit(6, Some(view(true, false)), view(false, true));
    assert_eq!(image.maps, 2);
    assert!(!t.play_ready(true, 6));
    t.submit(7, None, view(true, false));
    assert!(t.play_ready(true, 7));
    assert!(!t.play_ready(true, 6));
}

#[test]
fn viewer_omit_holds_the_front_and_never_reoffers_a_previous_tick() {
    let mut t = hd();
    t.step(4, false);
    t.submit(4, None, view(true, false));
    t.present(PresentResult::Shown, 17);
    t.comparison.wait_for_pixels(4, 8);
    assert!(t.comparison.hold(8, true));
    assert_eq!(t.pause(true, true), Some(Pause::Current));
    t.step(5, true);
    assert!(!t.compare_ready(true, 4));
    assert_eq!(t.pause(true, true), None);
    assert!(!t.play_ready(true, 5));
    t.omit_view(true);
    assert!(t.begin().is_some());
    t.omit_view(false);
    assert_eq!(t.omitted, 1);
    assert_eq!(Timeline::camera_margin(t.margin(true), || panic!()), 0);
}

#[test]
fn pause_only_borrows_a_slot_for_one_further_submission_across_wrap() {
    let mut t = hd();
    t.counts.submitted = u32::MAX;
    t.present(PresentResult::Shown, 43);
    let before = t.counts;
    t.submit(6, None, view(true, false));
    assert_eq!(t.pause(true, true), Some(Pause::Displayed(43)));
    t.submit(7, None, view(true, false));
    assert_eq!(t.pause(true, true), None);
    assert_eq!(t.skip(), 0);
    let diff = t.counts.since(before);
    assert_eq!((diff.submitted, diff.shown, diff.skipped), (2, 0, 1));
}

#[test]
fn original_preview_keeps_black_and_white_and_neutral_is_identity() {
    for code in 0..9 {
        let level = brightness(code << 20);
        assert_eq!(level, [0, 1, 2, 3, 4, -1, -2, -3, -4][code as usize]);
        assert_eq!(midtone(0, level), 0);
        assert_eq!(midtone(0xffff, level), 0xffff);
    }
    for value in 0..=u16::MAX {
        assert_eq!(midtone(value, 0), value)
    }
}

#[test]
fn closing_a_visit_resets_seen_lamps_and_the_counter_baseline() {
    let mut t = hd();
    t.visit.seen_lamps = 0b101;
    t.submit(1, None, view(true, false));
    let finished = t.finish_visit();
    assert_eq!(finished.visit.seen_lamps, 5);
    assert_eq!(finished.counts.since(finished.previous).submitted, 1);
    assert_eq!(t.visit.seen_lamps, 0);
    assert_eq!(t.counts.since(t.previous).submitted, 0);
    assert!(t.image.is_some());
}

#[test]
fn closing_or_partial_split_cannot_reuse_a_second_view() {
    use crate::mission::phase::{PAUSE, PLAY};
    assert_eq!(super::camera_count(PLAY, false, 1), 1);
    assert_eq!(super::camera_count(PLAY, false, 2), 1);
    assert_eq!(super::camera_count(PLAY, true, 1), 0);
    assert_eq!(super::camera_count(PLAY, true, 2), 2);
    assert_eq!(super::camera_count(PAUSE, true, 2), 0);
    assert_eq!(super::camera_count(PAUSE, false, 1), 0);
}

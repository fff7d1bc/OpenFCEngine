//! A speech clip can play in the HUD or on an actor in the world.
//! Picture routing must not change the actor's activation or expiry.
use super::*;
use crate::{
    actors::{Actor, class, fields, interactions::screen},
    stream::portrait::{RADIO_FRAME, RADIO_STREAM},
};

fn with_screen(check: impl FnOnce(Records<'_>, &Session, &Audio<'_>, Actor)) {
    visit(|r, s, host| {
        let body = Actor::at(OWNER).unwrap();
        r.set_u8(OWNER + fields::CLASS, class::VIDEO);
        r.set_u32(OWNER + fields::ID, 17);
        r.set_u32(TABLE + 16, 100);
        check(r, s, host, body);
    });
}

fn deliver(r: Records<'_>, s: &Session, host: &Audio<'_>) {
    s.with(|s| s.media(6));
    s.with(|s| s.media(VOICE));
    s.finish_media(r, host, PORTRAIT_BUFFER, 6);
    s.finish_media(r, host, VOICE_BUFFER, VOICE);
}

#[test]
fn two_requests_for_one_video_screen_leave_no_hud_suppression() {
    with_screen(|r, s, host, body| {
        assert!(s.request(r, host, 2, OWNER, false));
        assert_eq!(r.u32(SCREENS), 1);
        assert!(s.request(r, host, 2, OWNER, true));
        assert!(screen::visible(r, body));

        // Both requests play. The second uses the resident portrait and voice.
        for turn in 0..2 {
            s.service(r, host);
            if turn == 0 {
                deliver(r, s, host);
            }
            r.set_u32(RADIO_STREAM, s.with(|s| s.key()));
            r.set_u32(RADIO_FRAME, s.radio_frame(r, host));
            assert_ne!(r.u32(RADIO_FRAME), 0);
            // A repeated clip plays on the HUD if its screen has closed.
            assert_eq!(s.with(|s| s.published_destination()).on_hud(r), turn == 1);
            screen::tick_video(r, body);
            s.with(Stream::release_speech);
            r.set_u32(CLOCK, 1060);
            r.set_u32(RADIO_FRAME, s.radio_frame(r, host));
            assert_eq!(r.u32(RADIO_FRAME), 0);
            screen::tick_video(r, body);
        }
        assert_eq!(host.starts.get(), 2);
        assert!(!screen::visible(r, body));
        assert_eq!(
            r.u32(SCREENS),
            0,
            "inactive screen still hides HUD portraits"
        );
    });
}

#[test]
fn an_interrupted_screen_cannot_capture_the_next_radio_line() {
    with_screen(|r, s, host, body| {
        let tick = |clock| {
            // The actor sees the previous publication. Then the HUD updates.
            r.set_u32(CLOCK, clock);
            screen::tick_video(r, body);
            r.set_u32(RADIO_STREAM, s.with(|s| s.key()));
            let frame = s.radio_frame(r, host);
            r.set_u32(RADIO_FRAME, frame);
            frame
        };
        assert!(s.request(r, host, 1, OWNER, false));
        s.service(r, host);
        assert_eq!(tick(950), 0);
        let flags = body.flags(r);
        s.interrupt(host);
        deliver(r, s, host);
        assert_eq!(tick(970), 0);
        assert_eq!(host.starts.get(), 0);

        s.append(r, host, 2);
        s.service(r, host);
        assert_eq!(tick(990), 0);
        deliver(r, s, host);
        for clock in [1000, 1010] {
            assert_ne!(tick(clock), 0);
            let picture = s.with(|s| s.published_destination());
            assert!(picture.on_hud(r));
            assert!(!picture.on_screen(r, body));
            // Simulation still waits for the previous frame and stream ID.
            assert!(screen::visible(r, body));
            assert_eq!((r.u32(SCREENS), body.flags(r)), (1, flags));
        }
        assert_ne!(tick(1030), 0);
        assert!(!screen::visible(r, body));
        assert_eq!(r.u32(SCREENS), 0);
        assert_eq!(host.starts.get(), 1);
    });
}

#[test]
fn clearing_audio_does_not_send_a_positional_line_to_the_old_screen() {
    with_screen(|r, s, host, body| {
        assert!(s.request(r, host, 1, OWNER, false));
        s.service(r, host);
        // The tactical map stops the sound directly, outside pause.
        s.with(Stream::release_speech);
        deliver(r, s, host);
        assert_eq!(s.radio_frame(r, host), 0);
        let speaker = OWNER + screen::VIDEO_BYTES;
        assert!(s.request(r, host, 2, speaker, false));
        s.service(r, host);
        assert_eq!(host.last_binding.get(), Some((2, speaker)));
        deliver(r, s, host);
        assert_ne!(s.radio_frame(r, host), 0);
        let picture = s.with(|s| s.published_destination());
        assert!(screen::visible(r, body));
        assert!(!picture.on_screen(r, body));
        assert!(picture.on_hud(r));
    });
}

#[test]
fn a_new_binding_does_not_redirect_the_previous_picture() {
    with_screen(|r, s, host, body| {
        assert!(s.request(r, host, 2, OWNER, false));
        s.service(r, host);
        assert_eq!(s.radio_frame(r, host), 0);
        assert!(screen::visible(r, body));
        deliver(r, s, host);
        let frame = s.radio_frame(r, host);
        assert_ne!(frame, 0);
        let picture = s.with(|s| s.published_destination());
        assert!(!picture.on_hud(r));
        assert!(picture.on_screen(r, body));
        let other = Actor::at(OWNER + screen::VIDEO_BYTES).unwrap();
        r.set_u32(other.key() + fields::ID, body.id(r));
        assert!(!picture.on_screen(r, other));

        // A priority request reuses the loaded bytes with no archive read.
        s.first(r, host, 2);
        s.service(r, host);
        assert_eq!(host.last_binding.get(), Some((u32::MAX, 0)));
        assert_eq!(s.with(|s| s.published_destination()), picture);
        r.set_u32(OWNER + fields::ID, 0x10011);
        assert!(!picture.on_screen(r, body));

        assert_eq!(s.radio_frame(r, host), frame);
        let next = s.with(|s| s.published_destination());
        assert!(next.on_hud(r));
        assert!(!next.on_screen(r, body));
        assert_eq!(host.starts.get(), 2);
    });
}

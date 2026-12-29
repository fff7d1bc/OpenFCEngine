use super::*;
use crate::records::fixture;

struct Scene {
    draws: u32,
    rays: u32,
}
impl Host for Scene {
    fn create(&mut self) -> u32 {
        u32::MAX
    }
    fn options(&mut self, index: u8) -> Options {
        assert!(index < 2);
        if index == 1 {
            return Options {
                cycle: 0,
                ..Options::ORIGINAL
            };
        }
        Options {
            start: 7,
            cycle: (1 << 2) | (1 << 5),
            mission: 1,
            last: 5,
        }
    }
    fn remember(&mut self, _: u8, _: u8) {
        panic!("no manual input")
    }
    fn random(&mut self) -> u32 {
        self.draws += 1;
        self.draws
    }
    fn ray(&mut self, start: Vec3, end: Vec3, hit: Option<&mut Vec3>) -> u32 {
        self.rays += 1;
        if let Some(point) = hit {
            // The camera is well above the ceiling. Test the shortened
            // line before trying to look back through the boundary.
            assert_eq!(start, [0, 46592, 0]);
            assert_eq!(end, [0; 3]);
            *point = [1, 2, 3];
        } else {
            assert_eq!(start, [0; 3]);
            assert_eq!(end, [1, 2, 3]);
        }
        0x8000
    }
}

#[test]
fn guide_and_follow_restore_the_selected_view_after_reverse_probe() {
    const BODY: u32 = 0x4b0000;
    const PILOT: u32 = 0x4b1000;
    const CAMERA: u32 = 0x4b2000;
    const CENTER: u32 = 0x4b3000;
    const CHOICES: u32 = 0x4b4000;
    fixture(0x480000, 0xa0000, |r| {
        let body = Actor::at(BODY).unwrap();
        r.set_u32(BODY + PLAYER, PILOT);
        r.set_player(0, BODY);
        r.set_u32(0x4a1d44, CAMERA);
        r.set_u32(CAMERA + 136, u32::MAX);
        r.set_u32(profile(0), CHOICES);
        r.set_u32(profile(0) + 4, PROBE);
        r.set_u16(preset(0) + 2, 930);
        r.set_u32(preset(0) + 4, u32::MAX);
        r.set_u16(0x48b8c8 + 2048, 32768);
        let mut scene = Scene { draws: 0, rays: 0 };
        // An invalid option or a missing seat uses defaults.
        for index in [1, 2, u8::MAX] {
            assert_eq!(opening(r, &mut scene, PILOT, index), 0);
            assert_eq!(r.u8(PILOT + 164), 0);
        }
        assert_eq!(opening(r, &mut scene, PILOT, 0), 2);
        assert_eq!(r.u8(PILOT + 164), 5);
        request(r, &mut scene, PILOT, 0);
        assert_eq!(r.u8(PILOT + 164), 0);
        assert_eq!(r.u16(PILOT + HOLD), 900);
        prepare(r);
        start(r, &mut scene, body, 0);
        assert_eq!(r.u32(VIEW), CAMERA);
        assert_eq!(r.u32(CAMERA + 4), 186368);
        r.set_u32(GUIDE, CENTER);
        r.set_u8(CENTER + GUIDE_PRESET, 1);
        r.set_u16(CENTER + GUIDE_HEADING, (-204i16) as u16);
        frame_players(r);
        assert_eq!(r.u32(CAMERA + 32) as i32, -204);
        r.set_u32(GUIDE, 0);
        r.set_u32(VIEW, 0);
        shake(r, body, 512);
        update(r, &mut scene, body, 16, 2);
        assert_eq!((scene.rays, scene.draws), (2, 2));
        assert_eq!(r.u16(PILOT + SHAKE), 112);
        assert_eq!(r.u32(VIEW), 0);
    });
}

#[test]
fn stalled_turns_keep_the_old_direction_at_the_seam() {
    assert_eq!(math::blend(2047, -2048, 1), -2048);
    assert_eq!(math::blend(-2048, 2047, 1), 2047);
    assert_eq!(math::blend(2047, -2048, -1), -2048);
    assert_eq!(math::eye_height(330), 55296);
    assert_eq!(math::eye_height(930), 186368);
    assert_eq!(math::eye_height(330 + 65536), 55296);
}

#[test]
fn solo_fallback_reuses_the_existing_camera_and_local_opening() {
    const BODY: u32 = 0x4b0000;
    const PILOT: u32 = 0x4b1000;
    const CAMERA: u32 = 0x4b2000;
    const CHOICES: u32 = 0x4b3000;
    fixture(0x480000, 0xa0000, |r| {
        r.set_u32(BODY + PLAYER, PILOT);
        r.set_u8(PILOT + ID, 3);
        r.set_u32(0x4a1d44, CAMERA);
        r.set_u32(CAMERA + 136, 3);
        // Scene's local first pilot remembers mode 5, initially shown as 2.
        r.set_u32(profile(2), CHOICES);
        r.set_u32(preset(0) + 4, 12345);
        let mut scene = Scene { draws: 0, rays: 0 };
        restore_opening(r, &mut scene, Actor::at(BODY).unwrap());
        assert_eq!(r.u8(PILOT + ID), 3);
        assert_eq!(r.u32(VIEW), CAMERA);
        assert_eq!(notice(r, PILOT), Some(5));
        assert_eq!(r.u32(CAMERA + 4), 12345);
        assert_eq!((scene.rays, scene.draws), (0, 0));
    })
}

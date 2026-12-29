//! One input sample owns both cameras and the final request to present.
//! A completed play frame can bypass the ordinary surface write throttle.
//! A pause or tactical map must never present the previous right camera.
#![forbid(unsafe_code)]

#[derive(Default)]
enum Cameras {
    #[default]
    Empty,
    Left,
    Complete,
}

#[derive(Default)]
pub struct Refresh {
    cameras: Cameras,
    pub tactical: bool,
    pub requested: bool,
}

impl Refresh {
    pub fn unlock(&mut self, split: bool, view: u32) {
        self.cameras = match (split, view) {
            (false, _) => Cameras::Complete,
            (true, 0) => Cameras::Left,
            (true, 1) if !matches!(self.cameras, Cameras::Empty) => Cameras::Complete,
            _ => Cameras::Empty,
        };
    }

    pub fn due(&self, unchanged: bool) -> bool {
        !unchanged && self.requested && !self.tactical && matches!(self.cameras, Cameras::Complete)
    }
}

#[test]
fn refresh_requires_a_completed_picture_and_an_explicit_request() {
    let mut r = Refresh::default();
    r.unlock(false, 0);
    assert!(!r.due(false));
    r.requested = true;
    assert!(r.due(false));
    assert!(!r.due(true));
    assert!(r.due(false));
    let mut pair = Refresh {
        requested: true,
        ..Default::default()
    };
    for (camera, complete) in [
        (1, false),
        (0, false),
        (1, true),
        (1, true),
        (2, false),
        (0, false),
        (1, true),
    ] {
        pair.unlock(true, camera);
        assert_eq!(pair.due(false), complete);
    }
    pair.tactical = true;
    assert!(!pair.due(false));
}

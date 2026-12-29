//! Two saved IDs choose a render target. Original keeps the aspect setting
//! for the next HD switch, while its 640 by 480 game image stays at 4:3.
pub use super::output::{ORIGINAL, Pixels, target, valid};
pub const COMPARISON: Pixels = Pixels { w: 1920, h: 1080 };

impl Pixels {
    pub fn widescreen(self) -> bool {
        self.h > 0 && i64::from(self.w) * 9 == i64::from(self.h) * 16
    }
    pub fn ids(self, expanded: bool) -> (i32, i32) {
        let height = match self.h {
            0 => 0,
            2160 => 3,
            1080 => 2,
            _ => 1,
        };
        let aspect = if !expanded {
            0
        } else if self.widescreen() {
            1
        } else {
            2
        };
        (height, aspect)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn original_preserves_the_saved_ratio_but_uses_4_by_3() {
        for h in 0..4 {
            for a in 0..3 {
                let t = target(h, a);
                assert_eq!(t.ids(h != 0 && a != 0), (h, if h == 0 { 0 } else { a }));
            }
        }
        assert_eq!(target(2, 1), COMPARISON);
        assert_eq!(target(3, 2), Pixels { w: 3456, h: 2160 });
        for (h, a) in [(-1, 1), (4, 2), (1, -1), (0, 3)] {
            assert!(!valid(h, a));
            assert_eq!(target(h, a), Pixels::default());
        }
    }
    #[test]
    fn fitting_retains_the_full_image_at_each_aspect() {
        assert_eq!(ORIGINAL.fit(1279, 960), Pixels { w: 1279, h: 959 });
        assert_eq!(ORIGINAL.fit(400, 200), Pixels { w: 266, h: 200 });
        assert_eq!(ORIGINAL.fit(1280, 961), Pixels { w: 1280, h: 960 });
        assert_eq!(COMPARISON.fit(800, 600), Pixels { w: 800, h: 450 });
        let large = COMPARISON.fit(i32::MAX, i32::MAX);
        assert_eq!(
            large,
            Pixels {
                w: i32::MAX,
                h: 1207959551
            }
        );
    }
}

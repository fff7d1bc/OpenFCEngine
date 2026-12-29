//! The presentation and Pause use the same integer edge rounding.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
#[repr(C)]
pub struct Pixels {
    pub w: i32,
    pub h: i32,
}

pub const ORIGINAL: Pixels = Pixels { w: 640, h: 480 };

const HEIGHTS: [i32; 4] = [0, 720, 1080, 2160];
const ASPECTS: [(i32, i32); 3] = [(4, 3), (16, 9), (16, 10)];

pub fn valid(height: i32, aspect: i32) -> bool {
    HEIGHTS.get(height as usize).is_some() && ASPECTS.get(aspect as usize).is_some()
}

pub fn target(height: i32, aspect: i32) -> Pixels {
    if !valid(height, aspect) {
        return Pixels::default();
    }
    let h = HEIGHTS[height as usize];
    let (a, b) = ASPECTS[aspect as usize];
    Pixels { w: h * a / b, h }
}

impl Pixels {
    /// Keep the full image and truncate the shorter edge once. Do all
    /// products at 64 bits, including the final size after rescaling.
    pub fn fit(self, width: i32, height: i32) -> Pixels {
        if width <= 0 || height <= 0 || self.w <= 0 || self.h <= 0 {
            return Pixels::default();
        }
        let across = i64::from(width) * i64::from(self.h);
        let down = i64::from(height) * i64::from(self.w);
        if across > down {
            Pixels {
                w: (down / i64::from(self.h)) as i32,
                h: height,
            }
        } else {
            Pixels {
                w: width,
                h: (across / i64::from(self.w)) as i32,
            }
        }
    }
}
pub fn classic_fit(w: i32, h: i32, integer: bool) -> Pixels {
    let factor = (w / ORIGINAL.w).min(h / ORIGINAL.h);
    if integer && factor >= 1 {
        Pixels {
            w: ORIGINAL.w * factor,
            h: ORIGINAL.h * factor,
        }
    } else {
        ORIGINAL.fit(w, h)
    }
}

/// Round each shared edge just once when scaling from the original setup surface.
pub fn menu_edge(value: i32, span: i32, pixels: i32) -> i32 {
    ((i64::from(value) * i64::from(pixels) + i64::from(span / 2)) / i64::from(span)) as i32
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn integer_fit_uses_full_frames_but_never_crops_a_small_window() {
        assert_eq!(classic_fit(1279, 960, true), ORIGINAL);
        assert_eq!(classic_fit(400, 200, true), Pixels { w: 266, h: 200 });
        assert_eq!(classic_fit(1280, 961, false), Pixels { w: 1280, h: 960 });
        assert_eq!(classic_fit(1920, 1080, true), Pixels { w: 1280, h: 960 });
        assert_eq!(classic_fit(1920, 1080, false), Pixels { w: 1440, h: 1080 });
    }
}

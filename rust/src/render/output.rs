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

/// Aim at the center of the requested cell's first painted pixel.
/// Rounding to a whole window point can cross a button edge on HiDPI.
#[cfg(any(test, not(feature = "module-tests")))]
pub(crate) fn probe_pointer(window: Pixels, output: Pixels, x: i32, y: i32) -> (f32, f32) {
    let fit = ORIGINAL.fit(output.w, output.h);
    let point = |edge: i32, extent: i32, points: i32, pixels: i32| {
        let pixel = ((pixels - extent) / 2).saturating_add(edge);
        ((f64::from(pixel) + 0.5) * f64::from(points) / f64::from(pixels)) as f32
    };
    (
        point(menu_edge(x, ORIGINAL.w, fit.w), fit.w, window.w, output.w),
        point(menu_edge(y, ORIGINAL.h, fit.h), fit.h, window.h, output.h),
    )
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn window_probe_round_trips_menu_axes_at_high_and_fractional_density() {
        use crate::render::screen::{Layout, Scale};

        for (window, output) in [
            (Pixels { w: 640, h: 360 }, Pixels { w: 1280, h: 720 }),
            (Pixels { w: 853, h: 479 }, Pixels { w: 1066, h: 599 }),
            (Pixels { w: 801, h: 641 }, Pixels { w: 1202, h: 962 }),
        ] {
            let view = Layout::fit(ORIGINAL, output, Scale::Sharp);
            // The axes are independent. Visit every column and row once or more.
            for x in 0..ORIGINAL.w {
                let y = x % ORIGINAL.h;
                let (px, py) = probe_pointer(window, output, x, y);
                assert_eq!(view.pointer(window, output, px, py, false), (x, y));
            }
        }
    }

    #[test]
    fn integer_fit_uses_full_frames_but_never_crops_a_small_window() {
        assert_eq!(classic_fit(1279, 960, true), ORIGINAL);
        assert_eq!(classic_fit(400, 200, true), Pixels { w: 266, h: 200 });
        assert_eq!(classic_fit(1280, 961, false), Pixels { w: 1280, h: 960 });
        assert_eq!(classic_fit(1920, 1080, true), Pixels { w: 1280, h: 960 });
        assert_eq!(classic_fit(1920, 1080, false), Pixels { w: 1440, h: 1080 });
    }
}

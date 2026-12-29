//! Window coordinates are signed desktop points. Keep the requested
//! physical size separately, so a restored manual resize survives F11.
use super::output::{ORIGINAL, Pixels, target};
use crate::profile::settings::Window;

pub fn requested(height: i32, aspect: i32) -> Pixels {
    let hd = target(height, aspect);
    if hd.h == 0 {
        Pixels {
            w: 2 * ORIGINAL.w,
            h: 2 * ORIGINAL.h,
        }
    } else {
        hd
    }
}

impl Pixels {
    /// A pending monitor move still reports the old renderer's density.
    /// Use the target desktop's backing scale if SDL has supplied it.
    pub fn client(self, scale: f32, points: Pixels, output: Pixels) -> Self {
        if scale > 0. {
            return Self {
                w: (self.w as f32 / scale + 0.5) as i32,
                h: (self.h as f32 / scale + 0.5) as i32,
            };
        }
        if points.w <= 0 || points.h <= 0 || output.w <= 0 || output.h <= 0 {
            return self;
        }
        let edge = |n: i32, p: i32, o: i32| {
            let px = i64::from(o);
            ((i64::from(n) * i64::from(p) + px / 2) / px).min(i64::from(i32::MAX)) as i32
        };
        Self {
            w: edge(self.w, points.w, output.w),
            h: edge(self.h, points.h, output.h),
        }
    }
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Area {
    pub x: i32,
    pub y: i32,
    pub size: Pixels,
}

impl Area {
    pub fn overlap(self, saved: Window) -> i64 {
        let span = |a: i32, n: i32, b: i32, m: i32| {
            let end = (i64::from(a) + i64::from(n)).min(i64::from(b) + i64::from(m));
            (end - i64::from(a.max(b))).max(0)
        };
        span(self.x, self.size.w, saved.x, saved.width)
            * span(self.y, self.size.h, saved.y, saved.height)
    }

    pub fn inset(self, top: i32, left: i32, bottom: i32, right: i32) -> Option<Self> {
        let w = self.size.w.checked_sub(left)?.checked_sub(right)?;
        let h = self.size.h.checked_sub(top)?.checked_sub(bottom)?;
        (w > 0 && h > 0).then_some(Self {
            x: self.x.checked_add(left)?,
            y: self.y.checked_add(top)?,
            size: Pixels { w, h },
        })
    }

    /// Keep a manual size only for a matching request. A new request on
    /// the saved display can reuse the position without reusing the size.
    pub fn place(
        self,
        request: Pixels,
        restore: Option<Window>,
        measure: impl FnOnce() -> Pixels,
    ) -> Window {
        let mut size = match restore {
            Some(w) if request.w == w.requested_w && request.h == w.requested_h => Pixels {
                w: w.width,
                h: w.height,
            },
            _ => measure(),
        };
        if size.w > self.size.w || size.h > self.size.h {
            size = size.fit(self.size.w, self.size.h);
        }
        let width = size.w.max(1);
        let height = size.h.max(1);
        let edge = |start: i32, space: i32, manual: Option<i32>| {
            start.saturating_add(
                manual.map_or(space / 2, |p| p.saturating_sub(start).clamp(0, space)),
            )
        };
        Window {
            x: edge(self.x, self.size.w - width, restore.map(|r| r.x)),
            y: edge(self.y, self.size.h - height, restore.map(|r| r.y)),
            width,
            height,
            requested_w: request.w,
            requested_h: request.h,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    const DESKTOP: Area = Area {
        x: -2000,
        y: -250,
        size: Pixels { w: 2000, h: 1200 },
    };
    const SAVED: Window = Window {
        x: -1800,
        y: -230,
        width: 1150,
        height: 800,
        requested_w: 1920,
        requested_h: 1080,
    };

    #[test]
    fn signed_monitor_intersection_and_borders() {
        assert_eq!(DESKTOP.overlap(SAVED), 1150 * 800);
        assert_eq!(
            DESKTOP.overlap(Window {
                x: -30,
                y: 940,
                ..SAVED
            }),
            300
        );
        assert_eq!(
            DESKTOP.overlap(Window {
                x: i32::MAX,
                ..SAVED
            }),
            0
        );
        assert!(DESKTOP.inset(300, 0, 900, 0).is_none());
        let client = DESKTOP.inset(35, 10, 5, 10).unwrap();
        assert_eq!(
            client,
            Area {
                x: -1990,
                y: -215,
                size: Pixels { w: 1980, h: 1160 }
            }
        );
        let w = client.place(requested(2, 1), Some(SAVED), || panic!("manual size lost"));
        assert_eq!(w, Window { y: -215, ..SAVED });
        let q = requested(3, 1);
        let scaled = client.place(q, Some(SAVED), || q);
        assert_eq!(
            (scaled.x, scaled.y, scaled.width, scaled.height),
            (-1990, -215, 1980, 1113)
        );
    }

    #[test]
    fn original_uses_double_size_and_retains_manual_density() {
        let req = requested(0, 2);
        assert_eq!(req, Pixels { w: 1280, h: 960 });
        let points = Pixels { w: 800, h: 500 };
        let output = Pixels { w: 1200, h: 1000 };
        assert_eq!(req.client(0., points, output), Pixels { w: 853, h: 480 });
        assert_eq!(req.client(2., points, output), ORIGINAL);
        assert_eq!(req.client(0., points, Pixels::default()), req);
        let w = DESKTOP.place(req, None, || req);
        assert_eq!((w.x, w.y), (-1640, -130));
    }
}

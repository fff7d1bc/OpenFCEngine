//! Geometry and refresh choice for the software window. All picture
//! rectangles count renderer pixels, even on a scaled desktop.
use super::{
    output::{ORIGINAL, Pixels, classic_fit},
    placement::Area,
};
use core::ffi::CStr;
mod cadence;
pub use cadence::Clock;

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Scale {
    #[default]
    Sharp,
    Smooth,
    Crt,
    Nearest,
    Integer,
}

impl Scale {
    pub const ALL: [Self; 5] = [
        Self::Sharp,
        Self::Smooth,
        Self::Crt,
        Self::Nearest,
        Self::Integer,
    ];
    pub fn name(self) -> &'static CStr {
        match self {
            Self::Sharp => c"sharp",
            Self::Smooth => c"smooth",
            Self::Crt => c"crt",
            Self::Nearest => c"nearest",
            Self::Integer => c"integer",
        }
    }
    pub fn named(name: &CStr) -> Option<Self> {
        Self::ALL.into_iter().find(|f| f.name() == name)
    }
    pub fn next(self) -> Self {
        Self::ALL[(self as usize + 1) % Self::ALL.len()]
    }
}

#[derive(Clone, Copy, Debug, Default)]
pub struct Layout {
    pub source: Pixels,
    pub destination: Area,
    pub prescale: i32,
}

impl Layout {
    pub fn fit(source: Pixels, output: Pixels, scale: Scale) -> Self {
        if source.w <= 0 || source.h <= 0 || output.w <= 0 || output.h <= 0 {
            return Self {
                source,
                ..Self::default()
            };
        }
        let whole = (output.w / source.w).min(output.h / source.h);
        let integer = Pixels {
            w: source.w * whole,
            h: source.h * whole,
        };
        let size = if source == ORIGINAL {
            classic_fit(output.w, output.h, scale == Scale::Integer)
        } else if scale == Scale::Integer && whole > 0 {
            integer
        } else {
            source.fit(output.w, output.h)
        };
        // Sharp and CRT duplicate pixels by a whole factor before the
        // final fractional stretch. An exact whole fit skips the extra pass.
        let prescale = if matches!(scale, Scale::Sharp | Scale::Crt) && size != integer {
            whole
        } else {
            0
        };
        Self {
            source,
            destination: Area {
                x: (output.w - size.w) / 2,
                y: (output.h - size.h) / 2,
                size,
            },
            prescale,
        }
    }

    /// The menu follows the latest window size. Gameplay uses the last
    /// presented viewport, which may have changed since that resize.
    pub fn pointer(
        self,
        window: Pixels,
        output: Pixels,
        x: f32,
        y: f32,
        gameplay: bool,
    ) -> (i32, i32) {
        let window = if window.w <= 0 || window.h <= 0 {
            Pixels::default()
        } else {
            window
        };
        let src = self.source;
        if !gameplay && src == ORIGINAL && window.w > 0 && output.w > 1 && output.h > 1 {
            let size = classic_fit(output.w, output.h, false);
            return (
                menu_cell(x, window.w, output.w, size.w, src.w),
                menu_cell(y, window.h, output.h, size.h, src.h),
            );
        }
        let mut v = self.destination;
        if v.size.w <= 0 || v.size.h <= 0 {
            v = Area::default()
        }
        (
            coordinate(x, window.w, output.w, v.x, v.size.w, src.w),
            coordinate(y, window.h, output.h, v.y, v.size.h, src.h),
        )
    }

    /// Darken the bottom third of each source row, covering at least
    /// one output pixel. Round each boundary independently.
    pub fn stripe(self, line: i32) -> Area {
        let v = self.destination;
        let h = i64::from(self.source.h);
        let height = i64::from(v.size.h);
        let end = (i64::from(line) + 1) * height;
        let top = (end - (height + 2) / 3) / h;
        let bottom = end / h;
        Area {
            x: v.x,
            y: v.y + top as i32,
            size: Pixels {
                w: v.size.w,
                h: (bottom - top).max(1) as i32,
            },
        }
    }
}

fn menu_cell(point: f32, window: i32, output: i32, extent: i32, units: i32) -> i32 {
    if point < 0. || extent <= 0 {
        return 0;
    }
    let offset = (output - extent) / 2;
    let pixel =
        (f64::from(point) * f64::from(output) / f64::from(window)) as i64 - i64::from(offset);
    if pixel < 0 {
        return 0;
    }
    if pixel >= i64::from(extent) {
        return units - 1;
    }
    // Rounded button edges give the preceding cell the half-pixel tie.
    (((2 * pixel + 1) * i64::from(units) - 1) / (2 * i64::from(extent))) as i32
}

fn coordinate(point: f32, window: i32, output: i32, offset: i32, extent: i32, units: i32) -> i32 {
    let point = point as i32;
    let pixel = if window > 0 {
        (i64::from(point) * i64::from(output) / i64::from(window)) as i32
    } else {
        point
    };
    if extent <= 0 {
        return pixel;
    }
    if window > 0 && output > 0 {
        let edge = (i64::from(offset) + i64::from(extent)) * i64::from(window) / i64::from(output);
        if i64::from(point) >= edge - 1 {
            return units - 1;
        }
    }
    let cell = (i64::from(pixel) - i64::from(offset)) * i64::from(units) / i64::from(extent);
    cell.max(0).min(i64::from(units) - 1) as i32
}

#[cfg(test)]
mod tests;

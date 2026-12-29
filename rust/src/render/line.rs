//! Line endpoints live in quarter-pixel space. Even a rejected line
//! keeps the coordinates written on the first clipping pass.

const RIGHT: i16 = 2559;
const BOTTOM: i16 = 1919;
type Point = [i16; 2];

#[derive(Debug, PartialEq, Eq)]
enum Admission {
    Accept,
    Reject,
    Partial,
}

fn classify(a: Point, b: Point, right: i16) -> Admission {
    let (xmin, xmax) = (a[0].min(b[0]), a[0].max(b[0]));
    let (ymin, ymax) = (a[1].min(b[1]), a[1].max(b[1]));
    if ymax < 0 || ymin > BOTTOM || xmax < 0 || xmin > right {
        Admission::Reject
    } else if ymin >= 0 && ymax <= BOTTOM && xmin >= 0 && xmax <= right {
        Admission::Accept
    } else {
        Admission::Partial
    }
}

#[repr(C)]
pub(crate) struct Crossings {
    left: f64,
    slope: f32,
    right: f32,
    top: f32,
    bottom: f32,
}

// Store the slope and the last three crossings at single precision.
// The intercept keeps the intermediate precision used by the PC. Only
// the independent arithmetic fixture also tries the short precision.
pub(crate) fn crossings<const SINGLE: bool>(x: i32, y: i32, dx: i32, dy: i32) -> Crossings {
    let round = |n: f64| if SINGLE { f64::from(n as f32) } else { n };
    let slope = (f64::from(dy) / f64::from(dx)) as f32;
    let m = f64::from(slope);
    let left = round(f64::from(y) - round(f64::from(x) * m));
    let right = (left + round(f64::from(RIGHT) * m)) as f32;
    let top = (-left / m) as f32;
    let bottom = (round(f64::from(BOTTOM) - left) / m) as f32;
    Crossings {
        left,
        slope,
        right,
        top,
        bottom,
    }
}

impl Crossings {
    fn clip_x(&self, p: &mut Point, right: i16) {
        if p[0] < 0 {
            *p = [0, self.left as i64 as i16];
        } else if p[0] > right {
            *p = [right, self.right as i64 as i16];
        }
    }
    fn clip_y(&self, p: &mut Point) {
        if p[1] < 0 {
            *p = [self.top as i64 as i16, 0];
        } else if p[1] > BOTTOM {
            *p = [self.bottom as i64 as i16, BOTTOM];
        }
    }
}

pub fn clip(a: &mut Point, b: &mut Point, split: bool) -> bool {
    let right = if split { RIGHT / 2 } else { RIGHT };
    let mut previous: Option<Crossings> = None;
    loop {
        match classify(*a, *b, right) {
            Admission::Accept => return true,
            Admission::Reject => return false,
            Admission::Partial => {}
        }
        if a[0] == b[0] {
            a[1] = a[1].clamp(0, BOTTOM);
            b[1] = b[1].clamp(0, BOTTOM);
            return true;
        }
        if a[1] == b[1] {
            a[0] = a[0].clamp(0, right);
            b[0] = b[0].clamp(0, right);
            return true;
        }
        if let Some(v) = previous {
            v.clip_y(a);
            v.clip_y(b);
            return true;
        }
        // Split views still use a full-width crossing. Truncation can
        // change the slope or put both endpoints outside the viewport.
        let [x, y] = a.map(i32::from);
        let v = crossings::<false>(x, y, x - i32::from(b[0]), y - i32::from(b[1]));
        v.clip_x(a, right);
        v.clip_x(b, right);
        previous = Some(v);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn both_cameras_classify_all_four_edges_before_and_after_the_first_pass() {
        let limits = [
            i16::MIN,
            -1,
            0,
            1,
            1279,
            1280,
            1919,
            1920,
            2559,
            2560,
            i16::MAX,
        ];
        for right in [1279, 2559] {
            let code = |x: i16, y: i16| {
                u8::from(x < 0)
                    | (u8::from(x > right) << 1)
                    | (u8::from(y < 0) << 2)
                    | (u8::from(y > 1919) << 3)
            };
            for x1 in limits {
                for y1 in limits {
                    for x2 in limits {
                        for y2 in limits {
                            let a = code(x1, y1);
                            let b = code(x2, y2);
                            let expected = if a & b != 0 {
                                Admission::Reject
                            } else if a | b != 0 {
                                Admission::Partial
                            } else {
                                Admission::Accept
                            };
                            assert_eq!(classify([x1, y1], [x2, y2], right), expected);
                        }
                    }
                }
            }
        }
    }

    #[test]
    fn rejected_second_pass_still_publishes_the_first_crossing() {
        let mut a = [-100, 50];
        let mut b = [100, -100];
        assert!(!clip(&mut a, &mut b, false));
        assert_eq!((a, b), ([0, -25], [100, -100]));
    }
}

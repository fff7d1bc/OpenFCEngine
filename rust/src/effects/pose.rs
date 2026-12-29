//! Effect poses can be inherited, placed relative to a model socket or
//! drawn from a supplied position. Some outputs overlap their inputs.
use super::{
    ATTACHMENT, CUE, DELAY, DURATION, FLAGS, LIMIT, METHOD, MODE, POLICY, POSE, POSE_ORIGIN,
    REPEAT_TIMER, REPEATS, SELECTOR, SUCCESSOR, WIDTH, duration, links, period, request::overrides,
};
use crate::{
    contacts::{BASIS, CENTER, ORIGIN, Shape, basis, store_vector, vector},
    geometry::{rotate, world_axes},
    random,
    records::Records,
};

pub(super) use crate::contacts::IDENTITY;
const ANCHOR: u32 = 0x4a1390;
const ROTATE: u32 = 4;
const RELATIVE: u32 = 0x100;

pub fn source_pose(r: Records<'_>, owner: u32) -> u32 {
    let link = r.u32(owner + ATTACHMENT);
    if link == 0 {
        return owner + POSE;
    }
    let source = links::model(r, link);
    (if source == 0 { link } else { source }) + BASIS
}

pub fn initialize(r: Records<'_>, owner: u32, def: u32) {
    r.set_u8(owner + SUCCESSOR, r.u8(def + 21));
    r.set_u8(owner + CUE, r.u8(def + 22));
    for i in 0..9 {
        r.set_u32(owner + POSE + 4 * i, r.u32(IDENTITY + 4 * i));
    }
    r.clear(owner + 40, 12);
    r.clear(owner + POSE_ORIGIN, 12);
    r.set_u16(owner + DURATION, duration(r.u32(def + 32)) as u16);
    r.set_u16(owner + DELAY, duration(r.u32(def + 36)) as u16);
    r.set_u8(owner + REPEATS, r.u8(def + 40));
    r.set_u32(owner + METHOD, 0);
    r.set_u8(owner + FLAGS, 0);
    r.set_u16(owner + POLICY, r.u16(def + 50));
    r.set_u8(owner + MODE, 0);
    r.set_u16(owner + LIMIT, r.u16(def + 44));
    r.set_u8(owner + SELECTOR, r.u8(def + 30));
    r.set_u32(owner, 0);
    r.set_u32(owner + ATTACHMENT, 0);
    if r.u8(owner + SUCCESSOR) != 0 && (r.u16(owner + DELAY) as i16) < 0 {
        r.set_u16(owner + DELAY, 0);
    }
    r.set_u16(owner + REPEAT_TIMER, period(r.u16(def + 42) as i16));
}

/// A position-only query retains the orientation of the last full anchor.
pub fn origin(
    r: Records<'_>,
    source: u32,
    policy: u32,
    link: u32,
    component: impl Fn(usize) -> u32,
) -> Option<u32> {
    let source = if source == 0 { link } else { source };
    if policy & RELATIVE == 0 || source == 0 {
        return None;
    }
    for i in 0..3 {
        let start = r.u32(source + ORIGIN + 4 * i);
        r.set_u32(
            ANCHOR + 36 + 4 * i,
            start.wrapping_add(component(i as usize)),
        );
    }
    Some(ANCHOR + 36)
}

pub fn anchor(
    r: Records<'_>,
    source: u32,
    policy: u32,
    rotate_axes: bool,
    link: u32,
    pose: u32,
) -> u32 {
    if origin(r, source, policy, link, |i| r.u32(pose + 36 + 4 * i as u32)).is_none() {
        return pose;
    }
    if rotate_axes {
        // Snapshot the parent basis once, then read one local axis per write.
        let model = if source == 0 { link } else { source };
        let axes = basis(r, model + BASIS);
        for i in 0..3 {
            store_vector(r, ANCHOR + 12 * i, rotate(&axes, vector(r, pose + 12 * i)));
        }
    }
    ANCHOR
}

fn local_vertex(
    r: Records<'_>,
    shape: Shape,
    asset: u32,
    selector: u8,
    alternate: bool,
) -> Option<u32> {
    let frame = shape.frame(r);
    let joint = r.u32(asset + 12) & 0x0200_0000 != 0;
    let vertices = || r.u32((r.u32(asset + 28) + 4).wrapping_add_signed(4 * frame));
    if alternate && !joint {
        let list = vertices();
        let index = (random::secondary() & 4095).wrapping_mul(r.u32(list)) >> 12;
        return Some(list + 4 + 8 * index);
    }
    if selector >= 4 {
        return Some(shape.frame_box(r, r.u32(asset + 52)));
    }
    if joint {
        let table = r.u32(asset + 56);
        if table == 0 {
            return None;
        }
        let count = r.u32(table);
        // Here the selector only admits a frame. Every admitted selector
        // reads that frame's first record, unlike the world-space query.
        return (count as i32 > i32::from(selector))
            .then(|| (table + 4).wrapping_add(((8 * frame) as u32).wrapping_mul(count)));
    }
    let index = r.u8(asset + 48 + u32::from(selector));
    (index != 255).then(|| vertices() + 4 + 8 * u32::from(index))
}

pub fn socket(
    r: Records<'_>,
    model: u32,
    selector: u8,
    alternate: bool,
    mut put: impl FnMut(usize, i32),
) {
    let asset = r.u32(model);
    if asset == 0 {
        for i in 0..3 {
            put(i, r.u32(model + CENTER + 4 * i as u32) as i32);
        }
        return;
    }
    let vertex = local_vertex(r, Shape::at(model), asset, selector, alternate);
    for i in 0..3 {
        let coordinate = vertex.map_or(0, |p| i32::from(r.u16(p + 2 * i as u32) as i16) << 4);
        put(i, coordinate);
    }
}

fn angle(r: Records<'_>, key: u32) -> i32 {
    let value = i32::from(r.u16(key) as i16);
    if value < 0 {
        (random::primary() % (-value as u32)) as i32
    } else {
        value
    }
}

/// Pose words, width and selector can live on the caller's stack or
/// within a live owner. Sample overrides only when each option is used.
pub trait Placement {
    fn word(&self, index: usize) -> i32;
    fn put(&mut self, index: usize, word: i32);
    fn width(&self) -> u16;
    fn set_width(&mut self, value: u16);
    fn selector(&self) -> u8;
    fn set_selector(&mut self, value: u8);
    fn option(&self, offset: usize) -> Option<u8>;

    fn has_override(&self, field: u8) -> bool {
        self.option(overrides::FLAGS)
            .is_some_and(|flags| flags & field != 0)
    }

    fn override_word(&self, offset: usize) -> i32 {
        i32::from_le_bytes(core::array::from_fn(|i| {
            self.option(offset + i).expect("placement override")
        }))
    }
}

fn axes(r: Records<'_>, def: u32, parent: u32, out: &mut impl Placement) {
    let kind = r.u8(def + 4);
    if matches!(kind, 0x5c | 0x5e) {
        let angles = def + if kind == 0x5c { 60 } else { 72 };
        let yaw = angle(r, angles);
        let pitch = angle(r, angles + 2);
        if yaw != 0 || pitch != 1024 {
            let local = world_axes(r, yaw, 1024 - pitch, 0);
            let parent = (parent != 0).then(|| basis(r, parent + BASIS));
            for (i, column) in local.into_iter().enumerate() {
                let axis = parent.as_ref().map_or(column, |p| rotate(p, column));
                for (j, word) in axis.into_iter().enumerate() {
                    out.put(i * 3 + j, word);
                }
            }
            return;
        }
    }
    let source = if parent == 0 {
        IDENTITY
    } else {
        parent + BASIS
    };
    for i in 0..9 {
        out.put(i, r.u32(source + 4 * i as u32) as i32);
    }
}

fn radial(r: Records<'_>, def: u32, origin: u32, add: bool, out: &mut impl Placement) {
    if r.u16(def + 28) == 0 {
        for i in 0..3 {
            if origin != 0 {
                out.put(9 + i, r.u32(origin + 4 * i as u32) as i32);
            } else if !add {
                out.put(9 + i, 0);
            }
        }
        return;
    }
    let yaw = angle(r, def + 24);
    let pitch = angle(r, def + 26);
    for (i, word) in world_axes(r, yaw, -pitch, 0)[2].into_iter().enumerate() {
        let start = if origin != 0 {
            r.u32(origin + 4 * i as u32) as i32
        } else if add {
            out.word(9 + i)
        } else {
            0
        };
        let distance = i32::from(r.u16(def + 28) as i16);
        let shift = (word >> 4).wrapping_mul(distance) >> 8;
        out.put(9 + i, start.wrapping_add(shift));
    }
}

fn place(r: Records<'_>, def: u32, link: u32, out: &mut impl Placement) {
    if link == 0 {
        if out.has_override(overrides::POSITION) {
            for i in 0..3 {
                out.put(9 + i, out.override_word(overrides::POSITION_OFFSET + 4 * i));
            }
        } else {
            radial(r, def, 0, false, out);
        }
        axes(r, def, 0, out);
        return;
    }
    let model = links::model(r, link);
    let flags = u32::from(r.u16(def + 50));
    let relative = flags & RELATIVE != 0;
    if model != 0 {
        socket(r, model, out.selector(), flags & 128 != 0, |i, v| {
            out.put(9 + i, v)
        });
        radial(r, def, 0, true, out);
        let rotated = !relative && flags & ROTATE != 0;
        if rotated {
            let local = core::array::from_fn(|i| out.word(9 + i));
            for (i, v) in rotate(&basis(r, model + BASIS), local)
                .into_iter()
                .enumerate()
            {
                out.put(9 + i, v);
            }
        }
        if !relative {
            for i in 0..3 {
                let origin = r.u32(model + ORIGIN + 4 * i as u32) as i32;
                out.put(9 + i, out.word(9 + i).wrapping_add(origin));
            }
        }
        axes(r, def, if rotated { model } else { 0 }, out);
    } else {
        if flags & 1 != 0 {
            for i in 0..3 {
                out.put(9 + i, r.u32(link + ORIGIN + 4 * i as u32) as i32);
            }
        } else {
            radial(r, def, if relative { 0 } else { link + ORIGIN }, false, out);
        }
        axes(
            r,
            def,
            if flags & (RELATIVE | ROTATE) != 0 {
                link
            } else {
                0
            },
            out,
        );
    }
}

fn width(r: Records<'_>, def: u32, out: &impl Placement) -> u16 {
    if out.has_override(overrides::SCALE) {
        return (out.override_word(0) >> 4) as u16;
    }
    match r.u8(def + 4) {
        0x57..=0x59 => r.u16(def + 52),
        0x5c => r.u16(def + 76),
        0x5d => r.u16(def + 54),
        0x5e => r.u8(def + 80) as i8 as u16,
        _ => 0,
    }
}

pub fn refresh(r: Records<'_>, def: u32, parent: u32, link: u32, out: &mut impl Placement) {
    if parent != 0 && r.u8(def + 50) & 8 != 0 {
        for i in 0..12 {
            out.put(i, r.u32(parent + POSE + 4 * i as u32) as i32);
        }
        out.set_width(r.u16(parent + WIDTH));
        return;
    }
    out.set_width(width(r, def, out));
    let flags = out.option(overrides::FLAGS);
    let selector = if flags.is_some_and(|v| v & overrides::SOCKET != 0) {
        out.option(72).expect("socket override")
    } else {
        let socket = r.u8(def + 30);
        if flags.is_some() && socket == 255 && parent != 0 {
            r.u8(parent + SELECTOR)
        } else {
            socket
        }
    };
    out.set_selector(selector);
    let width = i32::from(out.width() as i16);
    if width == 0 {
        out.set_width(if link == 0 {
            0
        } else {
            r.u16(link + links::SCALE)
        });
    } else if width < 0 {
        let scaled = if link == 0 {
            256
        } else {
            (-i32::from(r.u16(link + links::SCALE) as i16) * width) >> 12
        };
        out.set_width(scaled as u16);
    }
    place(r, def, link, out);
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    const A: u32 = 0x490000;
    const DEF: u32 = A + 128;
    const LINK: u32 = DEF + 128;

    #[derive(Default)]
    struct Result {
        pose: [i32; 12],
        width: u16,
        selector: u8,
        options: Option<[u8; 74]>,
    }
    impl Placement for Result {
        fn word(&self, i: usize) -> i32 {
            self.pose[i]
        }
        fn put(&mut self, i: usize, word: i32) {
            self.pose[i] = word
        }
        fn width(&self) -> u16 {
            self.width
        }
        fn set_width(&mut self, value: u16) {
            self.width = value;
        }
        fn selector(&self) -> u8 {
            self.selector
        }
        fn set_selector(&mut self, value: u8) {
            self.selector = value;
        }
        fn option(&self, i: usize) -> Option<u8> {
            self.options.as_ref().map(|v| v[i])
        }
    }

    #[test]
    fn inheriting_uses_the_previous_selector_but_a_fresh_width() {
        fixture(0x480000, 0x30000, |r| {
            initialize(r, A, DEF);
            assert_eq!(source_pose(r, A), A + POSE);
            r.set_u32(A + ATTACHMENT, LINK);
            assert_eq!(source_pose(r, A), LINK + 4);
            r.set_u32(A + POSE + 36, 123);
            r.set_u32(LINK + 40, 321);
            assert_eq!(anchor(r, 0, 256, false, LINK, A + POSE), ANCHOR);
            assert_eq!(r.u32(ANCHOR + 36), 444);
            r.set_u16(A + WIDTH, 67);
            r.set_u8(DEF + 50, 8);
            let mut out = Result {
                selector: 23,
                ..Result::default()
            };
            refresh(r, DEF, A, 0, &mut out);
            assert_eq!((out.pose[9], out.width, out.selector), (123, 67, 23));
        });
    }

    #[test]
    fn every_family_selects_its_own_width_including_signed_clouds() {
        fixture(0x480000, 0x30000, |r| {
            let mut out = Result::default();
            r.set_u16(DEF + 52, 1);
            r.set_u16(DEF + 54, 2);
            r.set_u16(DEF + 76, 3);
            r.set_u8(DEF + 80, 0x80);
            r.set_u16(LINK + 60, 0x4000);
            for kind in 0..=u8::MAX {
                r.set_u8(DEF + 4, kind);
                refresh(r, DEF, 0, LINK, &mut out);
                let expected = match kind {
                    0x57..=0x59 => 1,
                    0x5c => 3,
                    0x5d => 2,
                    0x5e => 512,
                    _ => 0x4000,
                };
                assert_eq!(out.width, expected);
            }
        });
    }
}

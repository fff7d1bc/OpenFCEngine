//! A live ribbon prepends a synthetic tip. A draining ribbon starts
//! at its first leaf, and marked leaves end the visible prefix.
use super::{Lighting, Vec3, in_range, trail};
use crate::{
    contacts::vector,
    effects::{
        ATTACHMENT, DEFER, FLAGS, MODE, POLICY, POSE, WIDTH, pose,
        ribbon::{BEHAVIOR, NO_EMISSION, SPLIT, TEXTURE, Trail, leaf},
    },
    records::Records,
    render::packet::{BLEND, COMMAND, CURSOR, Packet, SLOT},
};

const TIP: u32 = 0x4a2c08;
const MATERIALS: u32 = 0x48c568;
const FULL: [(u32, i32); 4] = [(0, 1), (0, -1), (1, -1), (1, 1)];
const POSITIVE: [(u32, i32); 4] = [(0, 1), (0, 0), (1, 0), (1, 1)];
const NEGATIVE: [(u32, i32); 4] = [(0, 0), (0, -1), (1, -1), (1, 0)];

fn widths(r: Records<'_>, mut sample: u32, count: u32) {
    for i in 0..count {
        let previous = i.saturating_sub(1);
        let next = (i + 1).min(count - 1);
        let mask = trail::mask(r, i) | trail::mask(r, previous) | trail::mask(r, next);
        if mask == 0xc0 {
            let radius = i32::from(r.u16(sample + leaf::RADIUS) as i16) << 4;
            trail::joint(r, i, previous, next, radius);
        }
        sample = r.u32(sample);
    }
}

#[derive(Debug, PartialEq, Eq)]
enum Material {
    Split,
    Animated,
    Fixed(i8),
}
fn material(flags: u16, key: i8) -> Material {
    if flags & SPLIT != 0 {
        Material::Split
    } else if key < 0 {
        Material::Animated
    } else {
        Material::Fixed(i8::from(key == 1))
    }
}

fn texture(r: Records<'_>, packet: Packet, frame: i8) {
    let material = MATERIALS.wrapping_add_signed(20 * i32::from(frame));
    let id = r.u32(material);
    packet.sheet(r, id);
    r.set_u8(packet.0 + SLOT, id as u8);
    packet.crop(
        r,
        [r.u8(material + 4), r.u8(material + 8)],
        [r.u8(material + 12), r.u8(material + 16)],
    );
}

fn paint(r: Records<'_>, packet: Packet, samples: [u32; 4], frame: Option<i8>) {
    r.set_u8(
        packet.0 + COMMAND,
        if frame.is_some() { 0xdc } else { 0x5c },
    );
    r.set_u8(packet.0 + BLEND, 2);
    if let Some(frame) = frame {
        texture(r, packet, frame);
    }
    for (i, key) in samples.into_iter().enumerate() {
        trail::colour(r, packet, i as u32, (key != 0).then_some(key + leaf::COLOR));
    }
}

fn split(r: Records<'_>, i: u32, sample: u32, next: u32, depth: u32) {
    let Some(first) = trail::vertices(r, i, POSITIVE) else {
        return;
    };
    paint(r, first, [0, sample, next, 0], None);
    r.set_u32(first.0, depth);
    // Keep the first packet's leading colour byte if the other half
    // falls outside the positive screen edges.
    let Some(second) = trail::vertices(r, i, NEGATIVE) else {
        return;
    };
    paint(r, second, [sample, 0, 0, next], None);
    r.set_u8(second.colour(0), 0);
    r.set_u32(second.0, depth);
    r.set_u8(first.colour(0), 0);
}

fn segments(
    r: Records<'_>,
    display: &impl Lighting,
    owner: u32,
    mut sample: u32,
    count: u32,
    tip: Vec3,
) {
    let style = material(r.u16(owner + BEHAVIOR), r.u8(owner + TEXTURE) as i8);
    for i in 0..count - 1 {
        if trail::mask(r, i) | trail::mask(r, i + 1) == 0xc0 {
            let next = r.u32(sample);
            let start = r.u32(CURSOR);
            let depth = trail::midpoint(r, i);
            if style == Material::Split {
                split(r, i, sample, next, depth);
            } else {
                let frame = match style {
                    Material::Fixed(n) => n,
                    _ => r.u8((if next == 0 { sample } else { next }) + leaf::FRAME) as i8,
                };
                if let Some(packet) = trail::vertices(r, i, FULL) {
                    paint(r, packet, [sample, sample, next, next], Some(frame));
                    r.set_u32(packet.0, depth);
                    r.set_u8(packet.colour(0), 0);
                }
            }
            if sample == TIP && r.u32(CURSOR) > start {
                display.trail(
                    r,
                    owner,
                    tip,
                    r.u32(Packet(start).colour(1)) & 0xffffff00,
                    start,
                );
            }
        }
        sample = r.u32(sample);
    }
}

fn draw(r: Records<'_>, display: &impl Lighting, owner: u32, eye: Vec3) {
    let ribbon = Trail::at(r, owner);
    let mut leaf = ribbon.head();
    if leaf == 0 {
        return;
    }
    let link = r.u32(owner + ATTACHMENT);
    let source = if link == 0 { 0 } else { r.u32(link + 52) };
    let policy = r.u16(owner + POLICY);
    let anchor = pose::anchor(r, source, policy.into(), true, link, owner + POSE);
    let pose = pose::source_pose(r, owner);
    let origin = if pose == 0 { anchor } else { pose };
    if r.u8(owner + MODE) & 1 == 0 && !in_range(vector(r, origin + 36), eye, 0) {
        return;
    }
    let local = policy & crate::effects::ribbon::LOCAL != 0;
    let mut first = leaf;
    let mut tip = [0; 3];
    let mut count = 0;
    if r.u16(owner + BEHAVIOR) & NO_EMISSION == 0 {
        first = TIP;
        r.set_u16(first + leaf::RADIUS, r.u16(owner + WIDTH));
        for c in 0..3 {
            r.set_u8(first + leaf::COLOR + c, r.u8(ribbon.color(0, c)));
        }
        r.set_u32(first, leaf);
        tip = ribbon.tip(ribbon.pose(pose));
        trail::pack(r, count, local, |axis| tip[axis as usize]);
        count += 1;
    }
    while leaf != 0 && r.u8(leaf + leaf::STATUS) & 1 == 0 {
        trail::pack(r, count, local, |axis| {
            r.u32(leaf + leaf::POSITION + 4 * axis) as i32
        });
        count += 1;
        leaf = r.u32(leaf);
    }
    if count < 2 {
        return;
    }
    trail::project(r, display, local.then_some(pose), count);
    widths(r, first, count);
    segments(r, display, owner, first, count, tip);
}

pub fn ribbons(r: Records<'_>, display: &impl Lighting, mut first: u32, eye: Vec3) {
    while first != 0 {
        if r.u8(first + FLAGS) & DEFER == 0 {
            draw(r, display, first, eye);
        }
        first = r.u32(first);
    }
}

#[cfg(test)]
#[test]
fn split_overrides_animation_and_only_one_selects_the_second_texture() {
    for flags in 0..=u16::MAX {
        let split = flags & 4 != 0;
        assert_eq!(
            material(flags, -1),
            if split {
                Material::Split
            } else {
                Material::Animated
            }
        );
        assert_eq!(
            material(flags, 1),
            if split {
                Material::Split
            } else {
                Material::Fixed(1)
            }
        );
    }
    for key in i8::MIN..=i8::MAX {
        let expected = match key {
            ..=-1 => Material::Animated,
            1 => Material::Fixed(1),
            _ => Material::Fixed(0),
        };
        assert_eq!(material(0x2000, key), expected);
        assert_eq!(material(0x2004, key), Material::Split);
    }
}

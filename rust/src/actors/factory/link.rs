//! A linked model can share the descriptor of a larger component.
//! Select its layout before effects run and read the actual pose afterward.
use super::*;
use crate::geometry::{coarse_cross, normalize, sincos};

struct Placement {
    height: i32,
    yaw: u16,
    layer: i8,
    follow_ground: bool,
}

impl Placement {
    fn apply(self, r: Records<'_>, host: &impl Services, body: Actor) {
        let position = body.key() + POSITION;
        let rank = crate::terrain::layer_rank(self.layer);
        let floor = host.ranked(r, vector(r, position), rank);
        r.set_u32(position + 4, self.height.wrapping_add(floor) as u32);
        let basis = if self.follow_ground {
            // The adjusted height may put us above a different face.
            let (height, normal) = host.ground(r, vector(r, position));
            r.set_u32(position + 4, self.height.wrapping_add(height) as u32);
            let (sin, cos) = sincos(r, self.yaw);
            let lateral = normalize(r, coarse_cross(normal, [cos, 0, sin]));
            [lateral, normal, coarse_cross(lateral, normal)]
        } else {
            let (sin, cos) = sincos(r, self.yaw);
            [[cos, 0, -sin], [0, 65536, 0], [sin, 0, cos]]
        };
        body.shape().set_basis(r, basis);
    }
}

pub fn linked(r: Records<'_>, host: &impl Services, body: Actor, source: Source) {
    const TRACK: u32 = 160;
    const PARENT: u32 = 180;
    let definition = source.definition(r);
    if r.u8(definition + 4) == 24 {
        r.set_u8(definition + 4, class::LINKED_MODEL);
    }
    let compound = crate::actors::component::linked(r.u8(definition + 4));
    initialize(r, host, body, source);
    let placement = if compound {
        body.set_flags(r, (body.flags(r) & 0xffef_def7) | 17);
        Placement {
            height: i32::from(r.u16(definition + 58) as i16) << 4,
            yaw: r.u16(definition + 70),
            layer: r.u8(definition + 52) as i8,
            follow_ground: r.u8(definition + 68) & 1 != 0,
        }
    } else {
        Placement {
            height: r.u32(definition + 40) as i32,
            yaw: r.u16(definition + 38),
            layer: r.u8(definition + 36) as i8,
            follow_ground: r.u8(definition + 37) & 1 != 0,
        }
    };
    placement.apply(r, host, body);
    clip_if_present(r, host, body, body.key() + TRACK);
    center(r, body);
    r.set_u32(body.key() + PARENT, 0);
}

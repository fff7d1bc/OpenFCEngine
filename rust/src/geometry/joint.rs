//! A hierarchy row selects six constants or sample offsets. The player
//! weapon rig and breaking pieces sign-extend offsets. Rendering uses the full unsigned
//! index. Both read signed values and use the same local transform.
use super::{Pose, attachment_axes};
use crate::records::Records;
use core::{array::from_fn, ops::Range};

#[derive(Clone, Copy)]
pub struct Joint(pub u32);

#[derive(Clone, Copy)]
pub enum Rig {
    Signed,
    Model,
}

impl Joint {
    pub const BYTES: u32 = 20;

    pub fn slot(self, r: Records<'_>) -> u32 {
        u32::from(r.u8(self.0))
    }

    pub fn last(self, r: Records<'_>) -> bool {
        r.u8(self.0 + 7) & 128 != 0
    }

    fn range(self, r: Records<'_>, offset: u32) -> Range<u32> {
        let start = u32::from(r.u8(self.0 + offset));
        start..start + u32::from(r.u8(self.0 + offset + 1))
    }

    pub fn normals(self, r: Records<'_>) -> Range<u32> {
        self.range(r, 1)
    }

    pub fn points(self, r: Records<'_>) -> Range<u32> {
        self.range(r, 3)
    }

    pub fn indexed(self, r: Records<'_>, component: u32) -> bool {
        r.u8(self.0 + 7) & (32 >> component) == 0
    }

    pub fn field(self, r: Records<'_>, component: u32) -> u16 {
        r.u16(self.0 + 8 + 2 * component)
    }

    fn sample(self, r: Records<'_>, channels: u32, frame: i32, rig: Rig, component: u32) -> i32 {
        let field = self.field(r, component);
        if !self.indexed(r, component) {
            return i32::from(field as i16);
        }
        let first = match rig {
            Rig::Signed => i32::from(field as i16),
            Rig::Model => i32::from(field),
        };
        let key = channels.wrapping_add_signed(2 * (frame + first));
        i32::from(r.u16(key) as i16)
    }

    pub fn local(self, r: Records<'_>, channels: u32, frame: i32, rig: Rig) -> Pose {
        let component = |i| self.sample(r, channels, frame, rig, i);
        Pose {
            basis: attachment_axes(r, component(3), component(4), component(5)),
            origin: from_fn(|i| component(i as u32) << 4),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn only_the_signed_rig_extends_negative_indices() {
        fixture(0x10000, 0x50000, |r| {
            let joint = Joint(0x10400);
            let channels = 0x30004;
            for flags in 0..=u8::MAX {
                r.set_u8(joint.0 + 7, flags);
                assert_eq!(joint.last(r), flags >= 128);
                for i in 0..6 {
                    for field in [0u16, 1, 32767, 32768, 65535] {
                        r.set_u16(joint.0 + 8 + 2 * i, field);
                        let signed = i32::from(field as i16);
                        let model = channels + u32::from(field) * 2 - 4;
                        let player = channels.wrapping_add_signed(2 * signed - 4);
                        r.set_u16(model, 321);
                        r.set_u16(player, (-123i16) as u16);
                        let literal = flags & (32 >> i) != 0;
                        assert_eq!(
                            joint.sample(r, channels, -2, Rig::Signed, i),
                            if literal { signed } else { -123 }
                        );
                        assert_eq!(
                            joint.sample(r, channels, -2, Rig::Model, i),
                            if literal {
                                signed
                            } else if player == model {
                                -123
                            } else {
                                321
                            }
                        );
                    }
                }
            }
        });
    }
}

//! A camera publishes both the eye in world coordinates and the inverse
//! pose consumed by rendering and audio. Paired openings place the eye
//! before turning. Ordinary follow views turn before placing the eye.
use super::{GUIDE, Host, RISE, Records, VIEW, half, math};
use crate::actors::pilots::{BLEND, SHAKE};
use crate::contacts::{basis, store_basis, store_vector, vector};
use crate::geometry::{Pose, Vec3, product, rotate, sincos, world_axes};

const HEAD: u32 = 0x4a1d44;
const SERIAL: u32 = 0x4a1d48;
const PREVIOUS: u32 = 144;
const VIEW_BYTES: u32 = 148;
const MATRIX_BYTES: usize = 48;
const ID: u32 = 136;
const NEXT: u32 = 140;
const ROLL: u32 = 24;
const PITCH: u32 = 28;
const YAW: u32 = 32;
const MATRIX: u32 = 40;
const BASIS: u32 = 88;
const EYE: u32 = 124;

pub struct View(u32);

impl View {
    /// Render transforms read the active camera while updating the
    /// model translation one component at a time.
    pub fn eye_component(r: Records<'_>, axis: u32) -> u32 {
        r.u32(r.u32(VIEW) + EYE + 4 * axis)
    }

    pub fn relative(r: Records<'_>, point: Vec3) -> Vec3 {
        core::array::from_fn(|i| point[i].wrapping_sub(Self::eye_component(r, i as u32) as i32))
    }

    pub fn rotation(r: Records<'_>) -> crate::geometry::Basis {
        basis(r, r.u32(VIEW) + MATRIX)
    }

    pub fn reset(r: Records<'_>) {
        r.set_u32(VIEW, 0);
        r.set_u32(HEAD, 0);
        r.set_u32(SERIAL, 0);
    }

    pub fn create(r: Records<'_>, allocate: impl FnOnce(u32) -> u32) -> u32 {
        let view = allocate(VIEW_BYTES);
        for offset in [MATRIX, BASIS] {
            r.copy(crate::contacts::IDENTITY, view + offset, MATRIX_BYTES);
        }
        let id = r.u32(SERIAL);
        r.set_u32(view + ID, id);
        r.set_u32(SERIAL, id.wrapping_add(1));
        r.set_u32(view + NEXT, 0);
        let mut link = HEAD;
        let mut previous = 0;
        while r.u32(link) != 0 {
            previous = r.u32(link);
            link = previous + NEXT;
        }
        r.set_u32(link, view);
        r.set_u32(view + PREVIOUS, previous);
        id
    }

    pub fn release(r: Records<'_>, free: impl Fn(u32)) {
        let mut view = r.u32(HEAD);
        while view != 0 {
            let next = r.u32(view + NEXT);
            free(view);
            view = next;
        }
        r.set_u32(HEAD, 0);
    }

    pub fn select(r: Records<'_>, slot: u32) -> Self {
        let mut view = r.u32(HEAD);
        while view != 0 && r.u32(view + ID) != slot {
            view = r.u32(view + NEXT);
        }
        r.set_u32(VIEW, view);
        Self(view)
    }
    pub(super) fn current(r: Records<'_>) -> Self {
        Self(r.u32(VIEW))
    }
    pub(crate) fn yaw(&self, r: Records<'_>) -> u32 {
        r.u32(self.0 + YAW)
    }
    pub(super) fn angles(&self, r: Records<'_>) -> (i32, i32) {
        (self.yaw(r) as i32, r.u32(self.0 + PITCH) as i32)
    }
    pub(super) fn orient(&self, r: Records<'_>, yaw: i32, pitch: i32) {
        let pose = Pose {
            basis: world_axes(r, yaw, pitch, 0),
            origin: vector(r, self.0 + EYE),
        };
        let inverse = pose.inverse();
        store_basis(r, self.0 + BASIS, pose.basis);
        store_basis(r, self.0 + MATRIX, inverse.basis);
        store_vector(r, self.0 + MATRIX + 36, inverse.origin);
        r.set_u32(self.0 + ROLL, 0);
        r.set_u32(self.0 + PITCH, pitch as u32);
        r.set_u32(self.0 + YAW, yaw as u32);
    }
    pub(super) fn place(&self, r: Records<'_>, point: Vec3) {
        store_vector(r, self.0, point);
        store_vector(r, self.0 + EYE, point);
        let matrix = self.0 + MATRIX;
        let origin = rotate(&basis(r, matrix), point).map(i32::wrapping_neg);
        store_vector(r, matrix + 36, origin);
    }

    pub(super) fn adjust(
        &self,
        r: Records<'_>,
        host: &mut impl Host,
        pilot: u32,
        elapsed: i32,
        point: Vec3,
    ) -> Vec3 {
        let mut position = math::step(
            point,
            vector(r, self.0 + BASIS + 24),
            half(r, pilot + RISE) << 7,
        );
        let kick = half(r, pilot + SHAKE);
        if kick != 0 {
            // A negative counter still consumes both draws, in up then
            // side order. Only positive counters count down.
            let span = 1u32 << (kick.min(255) as u32).ilog2();
            let midpoint = span as i32 / 2;
            for offset in [12, 0] {
                let draw = (host.random() & (span - 1)) as i32;
                let noise = draw.wrapping_sub(midpoint) << 3;
                position = math::step(position, vector(r, self.0 + BASIS + offset), noise);
            }
            if kick > 0 {
                let next = if kick > elapsed {
                    kick.wrapping_sub(elapsed)
                } else {
                    0
                };
                r.set_u16(pilot + SHAKE, next as u16);
            }
        }
        position
    }
}

pub(super) struct Orbit {
    pub yaw: i32,
    pub pitch: i32,
    pub height: i32,
    pub offset: Vec3,
}

impl Orbit {
    pub fn preset(r: Records<'_>, heading: i32, entry: u32) -> Self {
        Self {
            yaw: heading + half(r, entry),
            pitch: half(r, entry + 2),
            height: r.u32(entry + 4) as i32,
            offset: vector(r, entry + 8),
        }
    }

    pub fn position(&self, r: Records<'_>, pilot: u32, anchor: Vec3, heading: i32) -> Vec3 {
        let height = self.height.wrapping_add(anchor[1] / 2);
        let [x, y, z] = if r.u32(GUIDE) != 0 {
            [0; 3]
        } else {
            let weight = 256 - half(r, pilot + RISE) / 2;
            let [x, y, z] = self.offset.map(|v| v.wrapping_mul(weight) / 256);
            let lift = ((r.u32(pilot + BLEND).wrapping_mul(21) << 8) as i32) >> 16;
            [x, anchor[1].wrapping_add(y).wrapping_sub(lift), z]
        };
        let radius = math::radius(height.wrapping_sub(y), sincos(r, self.pitch as u16));
        // The offset turns with the actor. The orbit radius turns with
        // the camera, which can still be catching up with that actor.
        let (forward, side) = sincos(r, heading as u16);
        let (sin, cos) = sincos(r, self.yaw as u16);
        [
            anchor[0]
                .wrapping_add(product(x, side))
                .wrapping_add(product(z, forward))
                .wrapping_sub(product(sin, radius)),
            height,
            anchor[2]
                .wrapping_add(product(z, side))
                .wrapping_sub(product(x, forward))
                .wrapping_sub(product(cos, radius)),
        ]
    }
}

//! An intact mesh selects commands by group. Detached pieces also
//! select individual faces, counting backwards from the end of the list.
use super::{
    material::{self, DEPTH_BIAS},
    model::{NORMALS, frame_data},
    packet::Packet,
};
use crate::{
    catalogue::models::{ARTICULATED, COMMAND_BYTES, FEATURES, LINKS, MATERIALS, RADII},
    contacts::{DRAW_FLAGS, Shape},
    fragments::components::command_bit,
    records::Records,
};

mod geometry;
pub(super) mod reflection;
#[cfg(test)]
mod tests;

pub trait Output {
    fn room(&mut self, r: Records<'_>) -> bool;
    fn face(&mut self, packet: Packet, depths: [i32; 4], bias: i32);
    fn fan_room(&mut self, cap: u32) -> bool;
}

pub fn submit(
    r: Records<'_>,
    output: &mut impl Output,
    instance: Shape,
    groups: u32,
    tinted: bool,
    selection: Option<u32>,
) {
    let model = r.u32(instance.key());
    let normals = r.u32(NORMALS);
    let materials = r.u32(model + MATERIALS);
    let mut command = r.u32(model + LINKS) + 4;
    let frame = if r.u32(model + FEATURES) & ARTICULATED != 0 {
        0
    } else {
        instance.frame(r)
    };
    let parameters = frame_data(r, model + RADII, frame);
    let flags = r.u8(instance.key() + DRAW_FLAGS);
    let bias = if flags & 8 != 0 { 0 } else { DEPTH_BIAS };
    let reflection = reflection::View::new(r, instance, model, normals, flags);
    let count = r.u32(r.u32(model + LINKS)) as i32;
    for remaining in (1..=count).rev() {
        let current = command;
        command += COMMAND_BYTES;
        let group = (r.u32(current) >> 12) & 7;
        if groups & (1 << group) == 0 {
            continue;
        }
        if let Some(mask) = selection {
            let Some((field, bit)) = command_bit(mask, remaining as u32) else {
                continue;
            };
            if r.u32(field) & bit == 0 {
                continue;
            }
        }
        let Some(mut packet) = geometry::emit(r, output, current, parameters, bias) else {
            continue;
        };
        // Emitting a primitive can update the command. A reflection
        // takes the first slot and puts the ordinary surface after it.
        if r.u32(current) & 0x8000 != 0 {
            packet = reflection.overlay(r, current, packet);
        }
        material::surface(r, current, packet, materials, normals, tinted);
    }
}

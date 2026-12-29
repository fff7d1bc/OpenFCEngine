//! Loose pieces draw only into the original arena. The fragment
//! observer tags their depths separately from intact model surfaces.
#[cfg(feature = "module-tests")]
use crate::records::enter;
use crate::{
    contacts::Shape,
    records::Records,
    render::{model, packet::Packet, packets},
};

struct Pieces;
impl model::Display for Pieces {
    fn horizontal(&self, _: Records<'_>, side: i32) -> i32 {
        side
    }
    fn project(&self, r: Records<'_>, points: u32, masks: u32, count: u32) {
        super::project_records(r, points, masks, count);
    }
}
impl packets::Output for Pieces {
    fn room(&mut self, _: Records<'_>) -> bool {
        true
    }
    fn fan_room(&mut self, _: u32) -> bool {
        true
    }
    fn face(&mut self, _: Packet, _: [i32; 4], _: i32) {}
}

pub(crate) fn pieces(r: Records<'_>, instance: u32, groups: u32, motion: u32, selection: u32) {
    let shape = Shape::at(instance);
    model::pieces(r, &Pieces, shape, motion);
    packets::submit(r, &mut Pieces, shape, groups, false, Some(selection));
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn real_draw_model_pieces(instance: u32, groups: u32, motion: u32, selection: u32) {
    // SAFETY: same ownership as the live breakup method.
    unsafe { enter(|r| pieces(r, instance, groups, motion, selection)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn real_set_model_uv(u: u32, v: u32) {
    // SAFETY: synchronous C effect rendering owns the live directory.
    unsafe { enter(|r| model::set_uv(r, u, v)) }
}

#[cfg(feature = "module-tests")]
pub(crate) fn set_uv(_: Records<'_>, u: u32, v: u32) {
    unsafe extern "C" {
        fn fc_set_model_uv(u: u32, v: u32);
    }
    // SAFETY: an actor fixture receives only copies of the selectors.
    unsafe { fc_set_model_uv(u, v) }
}

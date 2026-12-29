//! The linked grid fixture supplies a complete copy of each sprite request.
use crate::geometry::Vec3;
use crate::sprites::{owner::Owner, trail};
use crate::{
    records::{Records, enter},
    sprites::{self, Spawn, Template},
};
const _: () = assert!(size_of::<Template>() == 32 && size_of::<Spawn>() == 8);

fn access<T>(operation: impl for<'a> FnOnce(Records<'a>) -> T) -> T {
    // SAFETY: all entries are synchronous on the mission thread with live pages.
    unsafe { enter(operation) }
}

#[unsafe(no_mangle)]
extern "C" fn fc_insert_permanent_sprite(definition: u32) {
    access(|r| sprites::insert_permanent(r, definition))
}
#[unsafe(no_mangle)]
extern "C" fn fc_load_pyramid(item: u32) {
    use crate::pool_ffi::storage;
    access(|r| sprites::palette::load(r, item, storage::allocate, storage::release))
}
#[unsafe(no_mangle)]
extern "C" fn fc_collect_sprites() {
    access(sprites::collect)
}
#[unsafe(no_mangle)]
extern "C" fn fc_remove_sprite(node: u32) {
    access(|r| sprites::remove(r, node))
}
#[unsafe(no_mangle)]
extern "C" fn fc_spawn_sprite(id: i32, template: Template) -> Spawn {
    access(|r| template.spawn(r, id))
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_place_sprite(
    node: u32,
    origin: *const Vec3,
    width: i32,
    height: i32,
    yaw: i32,
    pitch: i32,
    roll: i32,
) {
    // SAFETY: the owner supplies three contiguous words. Snapshot before relinking.
    let point = unsafe { origin.read_unaligned() };
    access(|r| sprites::place(r, node, point, [width, height], [yaw, pitch, roll]));
}
#[unsafe(no_mangle)]
extern "C" fn fc_spawn_ribbon_sprite(leaf: u32) {
    access(|r| trail::start(r, leaf))
}
#[unsafe(no_mangle)]
extern "C" fn fc_update_ribbon_sprite(leaf: u32) {
    access(|r| trail::update(r, leaf))
}
#[unsafe(no_mangle)]
extern "C" fn fc_release_ribbon_sprite(leaf: u32) {
    access(|r| trail::release(r, leaf))
}

#[unsafe(no_mangle)]
extern "C" fn fc_update_sprites(first: u32, ticks: u32) {
    access(|r| Owner::update(r, first, ticks));
}

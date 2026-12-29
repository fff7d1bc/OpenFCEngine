//! Actor rendering retains the exact address of each model's flags.
//! Projection, light submission and UV changes use the same services
//! as the rest of the scene.
use super::effects::Display;
use crate::{
    actors::Actor,
    actors_ffi::drawing,
    contacts::Shape,
    geometry::Vec3,
    records::Records,
    render::player::{self, Scene},
};

impl Scene for Display {
    fn uv(&self, r: Records<'_>, (u, v): (u8, u8)) {
        super::set_uv(r, u.into(), v.into());
    }
    fn present(&self, r: Records<'_>, shape: Shape, owner: Actor, groups: u8) {
        drawing::instance(r, shape, owner, groups);
    }

    #[cfg(not(feature = "module-tests"))]
    fn socket(&self, r: Records<'_>, shape: Shape, slot: u32) -> Vec3 {
        shape.socket(r, slot)
    }
    #[cfg(not(feature = "module-tests"))]
    fn random(&self) -> u32 {
        crate::random::primary()
    }

    #[cfg(feature = "module-tests")]
    fn socket(&self, _: Records<'_>, shape: Shape, slot: u32) -> Vec3 {
        unsafe extern "C" {
            fn fc_model_socket(instance: u32, slot: u32, point: *mut Vec3);
        }
        let mut point = [0; 3];
        // SAFETY: the isolated projection fixture writes three coordinates.
        unsafe {
            fc_model_socket(shape.key(), slot, &mut point);
        }
        point
    }

    #[cfg(feature = "module-tests")]
    fn random(&self) -> u32 {
        unsafe extern "C" {
            fn trap_random_primary() -> u32;
        }
        // SAFETY: the fixture supplies the flash column by value.
        unsafe { trap_random_primary() }
    }
}

pub(crate) fn draw(r: Records<'_>, proxy: Actor) {
    player::draw(r, &Display, proxy);
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_check_draw_player_proxy(proxy: u32) {
    // SAFETY: the fixture owns the player and its models for the call.
    unsafe { enter(|r| draw(r, Actor::at(proxy).expect("player proxy"))) }
}

#[cfg(feature = "module-tests")]
use crate::records::enter;

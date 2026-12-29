//! The original draw list also controls contacts. Expanding it can change
//! a match. Project missing models into the private packet arena instead.
//! Never send another Draw message: some handlers also advance effects.
use super::{Camera, Display, models::Attributes};
use crate::{
    actors::{
        Actor, deploy, fields, grid, handler, parts::Owner, patrol, pickups::pad, vehicle::animated,
    },
    contacts::Shape,
    mission::level::UV_SHIFT,
    records::Records,
    render::{model, player},
};

fn flags(actor: Actor) -> Attributes {
    Attributes::Live(actor.key() + fields::FLAGS)
}

fn shift(r: Records<'_>, (u, v): (u8, u8)) {
    model::set_uv(r, u.into(), v.into());
}

fn models(r: Records<'_>, actor: Actor, mut project: impl FnMut(Shape, Attributes, u8)) {
    use handler::*;
    let kind = actor.handler(r);
    match kind {
        PLAYER_PROXY => {
            player::models(
                r,
                actor,
                |uv| shift(r, uv),
                |shape, owner, groups| project(shape, flags(owner), groups),
            );
        }
        CARRIER | SQUAD => {
            let owner = if kind == CARRIER {
                Owner::Carrier
            } else {
                Owner::Squad
            };
            owner.models(r, actor.key(), |key| {
                if let Some(part) = Actor::at(key) {
                    shift(r, part.shifts(r));
                    project(part.shape(), flags(part), 1);
                }
            });
        }
        SUPPLY_PAD if actor.flags(r) & 32 == 0 => {
            shift(r, actor.shifts(r));
            project(actor.shape(), flags(actor), 1);
            if pad::visible(r, actor) {
                shift(r, (0, 0));
                project(
                    Shape::at(actor.key() + pad::ITEM),
                    Attributes::Local(pad::attributes(r, actor)),
                    1,
                );
            }
        }
        _ => {
            let shape = actor.shape();
            if r.u32(shape.key()) == 0 || actor.flags(r) & 32 != 0 {
                return;
            }
            let groups = match kind {
                ANIMATED => animated::draw_groups(r, actor).unwrap_or(1),
                RIG => patrol::draw_groups(r, actor),
                FIELD => deploy::draw_groups(r, actor),
                AIMING | FLIGHT | MOVING_SUPPORT | LINKED_MODEL | FIXED_SUPPORT | CLASS_13
                | PICKUP | PLATFORM | FORCE | STRATEGIST | SHOT | SPLIT | MINE | REMAINS => 1,
                // The pilot and attached parts are drawn by their owners.
                // Video surfaces and breakup fragments have no ordinary pose.
                _ => return,
            };
            shift(r, actor.shifts(r));
            project(shape, flags(actor), groups);
        }
    }
}

impl Camera {
    pub fn margins(&mut self, r: Records<'_>, display: &impl Display, slot: u32) {
        let Some(field) = self.field.take() else {
            return;
        };
        let uv = r.u16(UV_SHIFT);
        grid::missing_models(
            r,
            slot,
            |x, z, bit| field.contains(x, z, bit),
            |actor| {
                models(r, actor, |shape, attributes, groups| {
                    self.additional_model(r, display, shape, attributes, groups);
                });
            },
        );
        r.set_u16(UV_SHIFT, uv);
    }
}

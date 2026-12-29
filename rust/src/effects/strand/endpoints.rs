//! Endpoints may detach during a strand's lifetime. Resolve the tail
//! before the head so both still see the head model's transform.
use super::{ATTACHED, DAMAGE, Events, FLAGS, HEAD, Storage, World};
use crate::actors::fields;
use crate::{
    actors::Actor,
    contacts::{Shape, store_vector, vector},
    effects::pose,
    geometry::{Vec3, distance3, sincos},
    pool::Route,
    records::Records,
};

const ACTOR: u32 = 4;
const ID: u32 = 8;
const POINT: u32 = 12;
const OPTIONS: u32 = 24;
const WIDTH: u32 = 26;
pub(crate) const RADIUS: u32 = 28;
use crate::actors::PLAYER_COUNT;

pub(super) fn head_model(r: Records<'_>, key: u32) -> u32 {
    r.u32(r.u32(key + HEAD))
}

impl<H: Storage> World<'_, H> {
    fn endpoint(&self, width: u16, radius: u16, flags: u16) -> u32 {
        let end = self.host.allocate(32, Route::High);
        if end != 0 {
            self.r.set_u16(end + WIDTH, width);
            self.r.set_u16(end + RADIUS, radius);
            self.r.set_u16(end + OPTIONS, flags);
        }
        end
    }

    pub fn fixed_endpoint(
        &self,
        point: impl Fn(usize) -> i32,
        width: u16,
        radius: u16,
        flags: u16,
    ) -> u32 {
        let end = self.endpoint(width, radius, flags);
        if end != 0 {
            self.r.set_u32(end, 0);
            self.r.set_u32(end + ACTOR, 0);
            for i in 0..3 {
                self.r.set_u32(end + POINT + 4 * i as u32, point(i) as u32);
            }
        }
        end
    }

    pub fn actor_endpoint(
        &self,
        actor: u32,
        model: u32,
        selector: u8,
        width: u16,
        radius: u16,
        flags: u16,
    ) -> u32 {
        let end = self.endpoint(width, radius, flags);
        if end != 0 {
            let model = if actor != 0 && model == 0 {
                actor + 40
            } else {
                model
            };
            self.r.set_u32(end, model);
            self.r.set_u32(end + ACTOR, actor);
            self.r.set_u8(end + POINT, selector);
            if let Some(actor) = Actor::at(actor) {
                self.r.set_u32(end + ID, actor.id(self.r));
            }
        }
        end
    }
}

fn transform(r: Records<'_>, model: u32, point: u32) {
    let source = Shape::at(model).pose(r);
    store_vector(r, point, source.point(vector(r, point)));
}

fn socket(r: Records<'_>, model: u32, end: u32, options: u8, point: u32) {
    pose::socket(r, model, r.u8(end + POINT), options & 16 != 0, |i, v| {
        r.set_u32(point + 4 * i as u32, v as u32)
    });
}

pub(super) fn detach(r: Records<'_>, key: u32, slot: u32) {
    let end = r.u32(key + slot);
    if end == 0 {
        return;
    }
    let Some(actor) = Actor::at(r.u32(end + ACTOR)) else {
        return;
    };
    let model = r.u32(end);
    if model == 0 || actor.id(r) == r.u32(end + ID) {
        return;
    }
    socket(r, model, end, r.u8(end + OPTIONS), end + POINT);
    let flags = r.u16(key + FLAGS);
    if flags & ATTACHED != 0 {
        transform(r, head_model(r, key), end + POINT);
    }
    r.set_u32(end, 0);
    r.set_u32(end + ACTOR, 0);
    if slot == HEAD {
        r.set_u16(key + FLAGS, flags & !ATTACHED);
    }
}

fn shift(r: Records<'_>, point: u32, delta: Vec3) {
    for (i, d) in delta.into_iter().enumerate() {
        let at = point + 4 * i as u32;
        r.set_u32(at, r.u32(at).wrapping_add_signed(d));
    }
}

impl<H: Events> World<'_, H> {
    pub(super) fn end_contact(&self, key: u32, slot: u32, amount: u16) {
        let r = self.r;
        let end = r.u32(key + slot);
        if end == 0 || r.u8(end + OPTIONS) & 4 == 0 {
            return;
        }
        if let Some(actor) = Actor::at(r.u32(end + ACTOR)) {
            let damage = match actor.class(r) {
                2 | 7 | 15 => 1000,
                _ => amount,
            };
            self.host.contact(actor, damage);
        }
    }

    fn nearby_player(&self, key: u32, point: u32, width: i16) -> Option<Actor> {
        let r = self.r;
        let draw = self.host.primary();
        let count = r.u32(PLAYER_COUNT);
        let index = draw.checked_rem(count).unwrap_or(0);
        if self.host.primary() & 1 == 0 {
            return None;
        }
        let actor = Actor::at(r.player_key(index))?;
        let source = vector(r, point);
        let center = actor.shape().center(r);
        let delta = core::array::from_fn(|i| source[i].wrapping_sub(center[i]));
        let shift = if r.u8(key + FLAGS) & 32 != 0 { 4 } else { 5 };
        let radius = i32::from(r.u16(actor.key() + fields::RADIUS) as i16);
        (distance3(delta) >> shift < radius + i32::from(width)).then_some(actor)
    }

    fn wave(&self) -> (i32, i32) {
        sincos(self.r, (self.host.secondary() & 4095) as u16)
    }

    fn sphere(&self, point: u32, width: i16) {
        let (sine, cosine) = self.wave();
        let (other_sine, other_cosine) = self.wave();
        let scale = cosine >> 2;
        let components = [
            (other_sine >> 2).wrapping_mul(scale) >> 16,
            sine.wrapping_neg() >> 4,
            (other_cosine >> 2).wrapping_mul(scale) >> 16,
        ];
        shift(
            self.r,
            point,
            components.map(|v| v.wrapping_mul(width.into()) >> 8),
        );
    }

    fn floor_point(
        &self,
        key: u32,
        point: u32,
        width: i16,
        flags: u8,
        local: bool,
        previous: Option<u32>,
    ) {
        let r = self.r;
        // A reused endpoint consumes both draws before the rank choice.
        let radius = (((self.host.secondary() & 4095) as i32 * i32::from(width)) >> 12) as i16;
        let (sine, cosine) = self.wave();
        if let Some(old) = previous.filter(|_| flags & 8 != 0) {
            r.copy(old, point, 12);
        } else {
            let offset = |v: i32| (v >> 4).wrapping_mul(radius.into()) >> 8;
            shift(r, point, [offset(sine), 0, offset(cosine)]);
            if local {
                shift(r, point, vector(r, head_model(r, key) + 40));
            }
        }
        let rank = self.host.secondary() as i32 | -2;
        let height = self.host.ranked(vector(r, point), rank);
        r.set_u32(point + 4, height as u32);
        if local {
            shift(
                r,
                point,
                vector(r, head_model(r, key) + 40).map(i32::wrapping_neg),
            );
        }
    }

    pub(super) fn snap(&self, key: u32, end: u32, point: u32, previous: Option<u32>) {
        let r = self.r;
        if end == 0 {
            r.clear(point, 12);
            return;
        }
        let model = r.u32(end);
        let flags = r.u8(end + OPTIONS);
        let local = model != 0 && r.u8(key + FLAGS) & ATTACHED as u8 != 0;
        let mut width = r.u16(end + WIDTH) as i16;
        if model != 0 {
            socket(r, model, end, flags, point);
            if !local {
                transform(r, model, point);
            }
            if width < 0 {
                let scale = i32::from(r.u16(model + 70) as i16);
                width = ((-scale * i32::from(width)) >> 12) as i16;
            }
        } else {
            r.copy(end + POINT, point, 12);
            width = width.wrapping_abs();
        }
        if flags & 2 != 0
            && let Some(actor) = self.nearby_player(key, point, width)
        {
            r.copy(actor.key() + fields::CENTER, point, 12);
            self.host.contact(actor, r.u16(key + DAMAGE));
        } else if width != 0 {
            if flags & 9 != 0 {
                self.floor_point(key, point, width, flags, local, previous);
            } else {
                self.sphere(point, width);
            }
        }
    }
}

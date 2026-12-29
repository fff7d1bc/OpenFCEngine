//! A glow has independent core and outer ramps. Motion uses the updated
//! signed vertical velocity before changing its position and radius.
use super::{
    Emitter, METHOD, POLICY, Route, WIDTH, World, anchor, component, half, pose, tint, transform,
    visit, world_axes,
};
use crate::{effects::POSE_ORIGIN, records::Records};

const LOW: [u32; 6] = [108, 109, 110, 114, 115, 116];
const LIVE: [u32; 6] = [121, 122, 123, 125, 126, 127];
const RATE: u32 = 128;
const VELOCITY: u32 = 148;
const GRAVITY: u32 = 154;

fn start(r: Records<'_>, owner: u32) {
    if r.u16(owner + POLICY) & 4 != 0 {
        transform(r, anchor(r, owner, true), owner + VELOCITY);
    }
    for i in 0..6 {
        let low = owner + LOW[i];
        let value = r.u8(low);
        r.set_u8(owner + LIVE[i], value);
        let period = r.u16(owner + 104 + 2 * (i as u32 / 3));
        let difference = i32::from(r.u8(low + 3)) - i32::from(value);
        tint::set_rate(r, low, owner + RATE + 2 * i as u32, difference, period);
    }
}

fn advance(r: Records<'_>, owner: u32, ticks: u32) {
    let time = (ticks as i32).wrapping_mul(16);
    let step = |at| half(r, owner + at).wrapping_mul(time);
    if half(r, owner + GRAVITY) != 0 {
        let y = owner + VELOCITY + 2;
        r.set_u16(y, r.u16(y).wrapping_add((step(GRAVITY) >> 12) as u16));
    }
    for i in 0..3 {
        let point = owner + POSE_ORIGIN + 4 * i;
        r.set_u32(
            point,
            r.u32(point)
                .wrapping_add_signed(step(VELOCITY + 2 * i) >> 8),
        );
    }
    let radius = owner + WIDTH;
    r.set_u16(radius, r.u16(radius).wrapping_add((step(102) >> 12) as u16));
    for i in 0..6 {
        let field = owner + RATE + 2 * i as u32;
        let rate = r.u16(field);
        if tint::advance(
            r,
            owner + LOW[i],
            owner + LIVE[i],
            tint::delta(rate as i16, ticks),
        ) && r.u8(owner + 140) & 1 != 0
        {
            r.set_u16(field, rate.wrapping_neg());
        }
    }
}

pub fn update(r: Records<'_>, head: u32, ticks: u32) {
    visit(r, head, |owner| advance(r, owner, ticks));
}

impl<H: Emitter> World<'_, H> {
    pub fn create_glow(&self, def: u32) -> u32 {
        let r = self.r;
        let owner = self.host.allocate(156, Route::High);
        if owner == 0 {
            return 0;
        }
        pose::initialize(r, owner, def);
        r.set_u32(owner + METHOD, 5);
        r.set_u16(owner + WIDTH, r.u16(def + 52));
        for i in (0..6).step_by(2) {
            r.set_u16(owner + 102 + i, r.u16(def + 56 + i));
        }
        r.copy(def + 62, owner + 108, 12);
        r.set_u16(owner + 140, r.u16(def + 86));
        r.set_u8(owner + 142, r.u8(def + 54));
        let sample = |off| {
            let value = half(r, def + off);
            if value < 0 {
                (self.host.primary() % value.unsigned_abs()) as i32
            } else {
                value
            }
        };
        let yaw = sample(74);
        let pitch = sample(76);
        let speed = half(r, def + 78);
        for (i, d) in world_axes(r, yaw, -pitch, 0)[2].into_iter().enumerate() {
            r.set_u16(owner + VELOCITY + 2 * i as u32, component(d, speed));
        }
        r.set_u8(owner + 143, r.u8(def + 82));
        r.set_u16(owner + 144, sample(84) as u16);
        r.set_u16(owner + 8, r.u8(owner + 142).into());
        r.set_u16(owner + GRAVITY, r.u16(def + 80));
        r.set_u16(owner + 10, 0);
        owner
    }

    pub fn glow_method(&self, owner: u32, method: u32) -> Option<u32> {
        Some(match method {
            0 => {
                start(self.r, owner);
                1
            }
            1 => 0,
            6 => 1,
            10 => {
                self.host.free(owner);
                0
            }
            _ => return None,
        })
    }
}

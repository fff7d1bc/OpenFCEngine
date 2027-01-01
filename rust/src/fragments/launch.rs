//! Debris shares the gameplay random stream. Gravity takes one draw even
//! with a zero multiplier. A positive spin range takes two draws, before
//! gravity for loose faces and parts and after it for whole models.
use super::*;

const SPIN: u32 = 118;
const RADIAL: u32 = 102;
const DIRECTED: u32 = 106;
const DIRECTION: u32 = 112;
const GRAVITY_RATIO: u32 = 124;

pub(super) fn inherited(r: Records<'_>, owner: u32, impulse: Option<Impulse>) -> Vec3 {
    let Some(impulse) = impulse else {
        return [0; 3];
    };
    let policy = r.u16(owner + POLICY);
    if policy & 0x200 != 0 {
        return [0; 3];
    }
    let mut scale = (impulse.magnitude << 3) as i16;
    if policy & 0x400 != 0 {
        scale = scale.wrapping_neg();
    }
    impulse.direction.map(|v| rate(v >> 4, scale.into()))
}

fn fraction(draw: u32, span: i32) -> i32 {
    ((draw & 4095) as i32 * span) >> 12
}

pub(super) struct Motion {
    pub angles: [i32; 2],
    pub gravity: i32,
    pub velocity: Vec3,
}

impl<H: Events> World<'_, H> {
    fn spin(&self, owner: u32) -> [i32; 2] {
        let field = owner + SPIN;
        let span = signed(self.r, field + 2) - signed(self.r, field);
        from_fn(|_| {
            if span <= 0 {
                signed(self.r, field + 2)
            } else {
                fraction(self.host.draw(), span) + signed(self.r, field)
            }
        })
    }

    fn gravity(&self, owner: u32) -> i32 {
        let strength = 1280 + 8 * (self.host.draw() & 31) as i32;
        let ratio = i32::from(self.r.u8(owner + GRAVITY_RATIO) as i8);
        -(strength * ratio / 100) << 4
    }

    // Only positive spans take a draw. Radial motion starts at the
    // upper bound, directed motion at the lower.
    fn speed(&self, field: u32, radial: bool) -> i32 {
        let high = signed(self.r, field + 2);
        let span = high - signed(self.r, field);
        if span <= 0 {
            return high;
        }
        let extra = fraction(self.host.draw(), span);
        signed(self.r, field) + if radial { span + extra } else { extra }
    }

    fn directed(&self, owner: u32) -> Vec3 {
        let speed = self.speed(owner + DIRECTED, false);
        if speed == 0 {
            [0; 3]
        } else {
            packed(self.r, owner + DIRECTION).map(|axis| rate(axis, speed))
        }
    }

    pub(super) fn motion(&self, owner: u32, center: Vec3, base: Vec3) -> Motion {
        let angles = self.spin(owner);
        let gravity = self.gravity(owner);
        let normal = normalize(self.r, center);
        let speed = self.speed(owner + RADIAL, true);
        let mut velocity = normal.map(|axis| rate(axis >> 4, speed));
        velocity[1] = velocity[1].wrapping_abs();
        let directed = self.directed(owner);
        for i in 0..3 {
            velocity[i] = velocity[i].wrapping_add(directed[i]).wrapping_add(base[i]);
        }
        if self.r.u8(owner + PIECE_FLAGS) & 4 != 0 {
            velocity[1] = 0;
        }
        Motion {
            angles,
            gravity,
            velocity,
        }
    }

    fn whole(&self, owner: u32, impulse: Option<Impulse>) -> bool {
        let r = self.r;
        let model = links::model(r, r.u32(owner + ATTACHMENT));
        if model == 0 {
            finish(r, owner);
            return false;
        }
        let state = self.host.allocate(28, Route::High);
        r.set_u32(owner + MODEL_STATE, state);
        if state == 0 {
            return false;
        }
        r.set_u32(state, self.gravity(owner) as u32);
        r.set_u32(state + 4, 0);
        let [pitch, yaw] = self.spin(owner);
        r.set_u16(state + 8, pitch as u16);
        r.set_u16(state + 10, yaw as u16);
        let mut velocity = self.directed(owner);
        if r.u16(owner + POLICY) & 0x104 != 0 {
            velocity = rotate(&basis(r, model + 4), velocity);
        }
        let base = inherited(r, owner, impulse);
        store_vector(
            r,
            state + 12,
            from_fn(|i| velocity[i].wrapping_add(base[i])),
        );
        let timed = r.u32(r.u32(owner + DEFINITION) + 32) != 0;
        r.set_u16(state + 24, if timed { r.u16(owner + DURATION) } else { 0 });
        let child = r.u8(owner + CHILD);
        r.set_u16(owner + FINAL_TIMER, 0);
        r.set_u16(owner + DURATION, 0);
        r.set_u32(owner + HEAD, 0);
        if child != 0 {
            self.host.spawn(
                r.u32(owner + ATTACHMENT),
                child.into(),
                None,
                bank(r, owner),
            );
        }
        true
    }

    fn separate(&self, owner: u32, impulse: Option<Impulse>) -> bool {
        let r = self.r;
        let link = r.u32(owner + ATTACHMENT);
        let shape = links::model(r, link);
        if shape == 0
            || r.u32(r.u32(shape) + 12) & 0x0200_0000 == 0
            || r.u8(link + links::KIND) != links::BOUND
        {
            return false;
        }
        r.set_u32(owner + HEAD, 0);
        let actor = r.u32(link + links::ACTOR_KEY);
        // The basis write may change the attachment or its actor key.
        store_basis(r, actor + 44, basis(r, IDENTITY));
        let link = r.u32(owner + ATTACHMENT);
        self.host.split(components::Start {
            source: Actor::at(r.u32(link + links::ACTOR_KEY)).expect("breakup owner"),
            owner,
            impulse,
            selector: 255,
        });
        if r.u16(owner + DURATION) == 0 {
            r.set_u16(owner + FINAL_TIMER, 300);
            r.set_u16(owner + DURATION, 300);
        }
        true
    }

    pub fn start(&self, owner: u32, impulse: Option<Impulse>) -> bool {
        let flags = self.r.u8(owner + PIECE_FLAGS);
        if flags & WHOLE != 0 {
            return self.whole(owner, impulse);
        }
        if flags & BREAKUP != 0 {
            if self.separate(owner, impulse) {
                return true;
            }
            self.r
                .set_u8(owner + PIECE_FLAGS, flags & !(WHOLE | BREAKUP));
        }
        self.faces(owner, impulse)
    }
}

//! Geometry moves before any expired pieces are unlinked. A released
//! face retains its placement until the next allocation reuses it.
use super::*;

use crate::mission::flow::frame::SERIAL as FRAME;

fn spin(r: Records<'_>, angle: u32, speed: u32, elapsed: u32) {
    let step = rate(signed(r, speed), elapsed as i32);
    r.set_u16(angle, r.u16(angle).wrapping_add(step as u16));
}

fn coarse(axis: i32, step: i32) -> i32 {
    (axis >> 2).wrapping_mul(step >> 2) >> 12
}

fn translate(r: Records<'_>, point: u32, direction: u32, step: i32) {
    for i in [0, 4, 8] {
        let offset = coarse(r.u32(direction + i) as i32, step);
        r.set_u32(point + i, r.u32(point + i).wrapping_add_signed(offset));
    }
}

fn recycle(r: Records<'_>, owner: u32, previous: u32, part: u32) -> bool {
    r.set_u32(COUNT, r.u32(COUNT).wrapping_sub(1));
    let field = if previous == 0 {
        owner + HEAD
    } else {
        previous + NEXT
    };
    r.set_u32(field, r.u32(part + NEXT));
    r.set_u32(part + NEXT, r.u32(FREE));
    r.set_u32(FREE, part);
    if r.u8(part + KIND) & ATTACHED != 0 {
        let count = r.u32(part + POSITION) + 58;
        r.set_u16(count, r.u16(count).wrapping_sub(1));
        let flags = r.u32(part + POSITION) + 57;
        r.set_u8(flags, r.u8(flags) | 1);
    }
    r.u32(owner + HEAD) == 0
}

impl<H: Events> World<'_, H> {
    fn move_model(&self, owner: u32, elapsed: u32) {
        let r = self.r;
        let link = r.u32(owner + ATTACHMENT);
        let shape = if link != 0 && r.u8(link + links::FLAGS) & links::OWNS_MODEL != 0 {
            links::model(r, link)
        } else {
            0
        };
        if shape == 0 {
            finish(r, owner);
            return;
        }
        let state = r.u32(owner + MODEL_STATE);
        let rotation = world_axes(r, signed(r, state + 4), signed(r, state + 6), 0);
        let axes = basis(r, owner + POSE).map(|column| rotate(&rotation, column));
        store_basis(r, shape + 4, axes);
        let step = elapsed.wrapping_mul(218) as i32;
        let gravity = coarse(r.u32(state) as i32, step);
        r.set_u32(state + 16, r.u32(state + 16).wrapping_add_signed(gravity));
        translate(r, shape + 40, state + 12, step);
        spin(r, state + 4, state + 8, elapsed);
        spin(r, state + 6, state + 10, elapsed);
        let floor = self.host.floor(vector(r, shape + 40));
        let state = r.u32(owner + MODEL_STATE);
        if r.u32(shape + 44) as i32 <= floor {
            r.set_u16(state + 24, u16::MAX);
        } else {
            // Exact zero survives for an attached model.
            let left = r.u16(state + 24) as i16;
            if left > 0 {
                r.set_u16(state + 24, left.wrapping_sub(elapsed as i16) as u16);
            }
        }
    }

    fn move_faces(&self, owner: u32, elapsed: u32) {
        let r = self.r;
        let mut part = r.u32(owner + HEAD);
        if part == 0 {
            finish(r, owner);
            return;
        }
        let step = elapsed.wrapping_mul(218) as i32;
        let phase = r.u32(FRAME);
        let mut index = 0u32;
        while part != 0 {
            let gravity = coarse(r.u32(part + GRAVITY) as i32, step);
            let vertical = part + VELOCITY + 4;
            r.set_u32(vertical, r.u32(vertical).wrapping_add_signed(gravity));
            let point = position(r, part);
            translate(r, point, part + VELOCITY, step);
            spin(r, part + YAW, part + YAW_RATE, elapsed);
            spin(r, part + PITCH, part + PITCH_RATE, elapsed);
            if (phase ^ index) & 7 == 0 {
                let floor = self.host.floor(vector(r, point));
                if r.u32(point + 4) as i32 <= floor {
                    r.set_u16(part + LIFETIME, u16::MAX);
                }
            }
            let left = r.u16(part + LIFETIME) as i16;
            if left > 0 {
                let next = left.wrapping_sub(elapsed as i16);
                r.set_u16(
                    part + LIFETIME,
                    if next > 0 { next as u16 } else { u16::MAX },
                );
            }
            index += 1;
            part = r.u32(part + NEXT);
        }
    }

    pub fn update(&self, mut owner: u32, elapsed: u32) {
        while owner != 0 {
            if self.r.u8(owner + FLAGS) & DEFER == 0 {
                match self.r.u8(owner + PIECE_FLAGS) & (WHOLE | BREAKUP) {
                    0 => self.move_faces(owner, elapsed),
                    BREAKUP => {}
                    _ => self.move_model(owner, elapsed),
                }
            }
            owner = self.r.u32(owner);
        }
    }

    pub fn release(&self, owner: u32) {
        let r = self.r;
        if r.u8(owner + PIECE_FLAGS) & WHOLE != 0 {
            self.host.release(r.u32(owner + MODEL_STATE));
        }
        let mut part = r.u32(owner + HEAD);
        while part != 0 {
            let next = r.u32(part + NEXT);
            if recycle(r, owner, 0, part) {
                break;
            }
            part = next;
        }
        self.host.release(owner);
    }

    fn expire(&self, owner: u32) {
        let r = self.r;
        let state = r.u32(owner + MODEL_STATE);
        if signed(r, state + 24) >= 0 {
            return;
        }
        let code = r.u8(owner + SUCCESSOR);
        finish(r, owner);
        if code == 0 {
            return;
        }
        let (speed, mut direction) = guidance(vector(r, state + 12));
        direction[1] = direction[1].wrapping_abs();
        let motion = Impulse {
            direction,
            magnitude: (speed >> 12) as u16,
        };
        // The successor occupies only the low byte. Preserve the upper
        // bits of the upward velocity in the dispatch word.
        let code = u32::from(code) | (direction[1] as u32 & !255);
        self.host.spawn(
            r.u32(owner + ATTACHMENT),
            code,
            Some(motion),
            bank(r, owner),
        );
    }

    fn successor(&self, owner: u32, part: u32) {
        let r = self.r;
        if r.u32(COUNT) & 3 <= 1 {
            return;
        }
        let code = r.u8(owner + SUCCESSOR);
        if code == 0 {
            return;
        }
        let scale = signed(r, faces::radius_field(r, part)) << 4;
        self.host
            .request(code, scale, vector(r, position(r, part)), bank(r, owner));
    }

    fn remove_faces(&self, owner: u32) {
        let r = self.r;
        let mut previous = 0;
        let mut part = r.u32(owner + HEAD);
        while part != 0 {
            let next = r.u32(part + NEXT);
            if signed(r, part + LIFETIME) >= 0 {
                previous = part;
            } else {
                if recycle(r, owner, previous, part) {
                    finish(r, owner);
                }
                self.successor(owner, part);
            }
            part = next;
        }
    }

    pub fn remove(&self, mut owner: u32) {
        while owner != 0 {
            match self.r.u8(owner + PIECE_FLAGS) & (WHOLE | BREAKUP) {
                0 => self.remove_faces(owner),
                BREAKUP => {}
                _ => self.expire(owner),
            }
            owner = self.r.u32(owner);
        }
    }
}

//! An authored prop may request terrain placement, randomized angles and
//! scale. A wreck inherits its full pose from the actor that just died.
use super::*;
use crate::cells::{cell_index, mask};
use crate::{
    contacts::{BASIS, CENTER, DRAW_FLAGS, ORIGIN, packed, store_vector, vector},
    geometry::world_axes,
    random, terrain,
};

pub enum Request {
    Mission { definition: u32 },
    Wreck { number: u16, pose: u32 },
}

#[derive(Default)]
struct Settings {
    number: u16,
    heading: u16,
    flags: u8,
    rate: u8,
    turn: u8,
    swing: u8,
}

impl Request {
    fn settings(&self, r: Records<'_>) -> Settings {
        match *self {
            Self::Mission { definition } => Settings {
                number: r.u16(definition),
                heading: r.u16(definition + 20),
                flags: r.u8(definition + 29),
                rate: r.u8(definition + 30),
                turn: r.u8(definition + 34),
                swing: r.u8(definition + 35),
            },
            Self::Wreck { number, .. } => Settings {
                number,
                ..Settings::default()
            },
        }
    }
}

/// Negative angles each consume a separate primary draw.
fn angle(r: Records<'_>, at: u32) -> i32 {
    let value = r.u16(at) as i16;
    if value < 0 {
        (random::primary() & 4095) as i32
    } else {
        i32::from(value)
    }
}

// Each scale is in sixty-fourths. A negative value selects a range
// about unity, inclusive at the lower end and exclusive at the upper.
fn scale(value: i8) -> i32 {
    let n = i32::from(value);
    if n < 0 {
        64 + n + (random::primary() % (-2 * n) as u32) as i32
    } else {
        n
    }
}

pub(super) fn cadence(rate: u8) -> u8 {
    match rate {
        0 => 0,
        1 => u8::MAX,
        n => (HZ / u32::from(n)) as u8,
    }
}

impl Prop {
    fn configure(self, r: Records<'_>, settings: Settings, duration: u32) -> i32 {
        let prop = self.0;
        r.set_u8(prop + VOICE_SLOT, u8::MAX);
        r.set_u8(prop + TURN, settings.turn);
        r.set_u16(prop + NUMBER, settings.number);
        r.set_u8(prop + FLAGS, settings.flags);
        let draw = ((settings.flags & 1) << 3) | ((settings.flags & 2) << 1);
        r.set_u8(prop + DRAW_FLAGS, r.u8(prop + DRAW_FLAGS) | draw);
        r.set_u8(prop + TICKS, cadence(settings.rate));
        if (duration as i32) < 0 {
            r.set_u8(prop + FLAGS, settings.flags | SWING);
            r.set_u16(prop + HEADING, settings.heading);
            r.set_u16(
                prop + AMPLITUDE,
                ((u32::from(settings.swing) << 12) / 360) as u16,
            );
            duration as i32
        } else {
            let deadline = r.u32(CLOCK).wrapping_add(duration);
            r.set_u32(prop + DEADLINE, deadline);
            deadline as i32
        }
    }

    fn place(self, r: Records<'_>, host: &impl Services, definition: u32) {
        const FREE_HEIGHT: i8 = -99;
        let point = vector(r, definition + 8);
        self.shape().set_origin(r, point);
        let layer = r.u8(definition + 28) as i8;
        if layer != FREE_HEIGHT {
            let floor = host.ranked(r, point, terrain::layer_rank(layer));
            let altitude = i32::from(r.u16(definition + 26) as i16) << 4;
            let height = floor.wrapping_add(altitude);
            r.set_u32(self.0 + ORIGIN + 4, height as u32);
        }

        let yaw = angle(r, definition + 20);
        let pitch = angle(r, definition + 24);
        // A prop with sound reuses the roll field as its sound code.
        let (sound, roll) = if r.u8(self.0 + FLAGS) & HAS_SOUND != 0 {
            (r.u8(definition + 22), 0)
        } else {
            (0, angle(r, definition + 22))
        };
        r.set_u8(self.0 + SOUND, sound);
        let mut basis = world_axes(r, yaw, pitch, roll);
        let factors = [31, 32, 33].map(|i| r.u8(definition + i) as i8);
        if factors != [64; 3] {
            for (column, factor) in basis.iter_mut().zip(factors) {
                let multiplier = scale(factor);
                *column = column.map(|x| x.wrapping_mul(multiplier) >> 6);
            }
        }
        self.shape().set_basis(r, basis);
    }

    // Use the transformed center of the first frame, but the original
    // local half extents. Rotating a model never rotates the mask spans.
    fn index(self, r: Records<'_>) -> u32 {
        let shape = self.shape();
        let first = shape.box_table(r) + 8;
        let center = packed(r, first).map(|x| x << 4);
        let [half_x, _, half_z] = packed(r, first + 6).map(|x| x.unsigned_abs() << 4);
        let point = shape.pose(r).point(center);
        store_vector(r, self.0 + CENTER, point);
        let [x, _, z] = point;
        r.set_u16(self.0 + MASK, mask(x as u32, z as u32, half_x, half_z));
        cell_index(x, z, r.u32(COLUMNS))
    }

    fn insert(self, r: Records<'_>, deadline: i32) {
        let head = cell(r.u32(GRID), self.index(r));
        let mut link = head;
        // Test the sign after adding the clock. A timed wreck can append
        // behind mission scenery if its absolute deadline wraps.
        if deadline < 0 {
            while r.u32(link) != 0 {
                link = r.u32(link) + NEXT;
            }
        }
        r.set_u32(self.0 + NEXT, r.u32(link));
        r.set_u32(link, self.0);
        r.set_u32(head + STAMP, r.u32(CLOCK));
        if r.u8(self.0 + SOUND) != 0 {
            self.shape().refresh_center(r);
        }
    }
}

pub fn create(
    r: Records<'_>,
    host: &impl Services,
    request: Request,
    model: u32,
    duration: u32,
) -> bool {
    let mut key = host.allocate(r.u32(POOL));
    if key == 0 {
        reclaim(r, host);
        key = host.allocate(r.u32(POOL));
        if key == 0 {
            return false;
        }
    }
    let prop = Prop(key);
    prop.shape().initialize(r, model, 0);
    let deadline = prop.configure(r, request.settings(r), duration);
    match request {
        Request::Mission { definition } => prop.place(r, host, definition),
        Request::Wreck { pose, .. } => {
            for offset in (0..48).step_by(4) {
                r.set_u32(key + BASIS + offset, r.u32(pose + offset));
            }
            r.set_u8(key + SOUND, 0);
        }
    }
    if r.u8(key + TURN) != 0 {
        // Turning props rotate around an upright axis even after placement.
        r.set_u32(key + 20, 65536);
        for offset in [32, 24, 16, 8] {
            r.set_u32(key + offset, 0);
        }
    }
    prop.insert(r, deadline);
    true
}

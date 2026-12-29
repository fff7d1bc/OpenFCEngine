//! A glow draws four copies of one quadrant. A fan joins adjacent rim
//! points to the center. A star joins each tip to two inner points.
use super::packet::{self, Packet};
use crate::{geometry::sincos, records::Records};

#[cfg(test)]
mod tests;

type Point = [i32; 2];

pub struct Glow {
    pub star: bool,
    pub primary: u32,
    pub secondary: u32,
    pub cap: u32,
    pub size: u32,
    pub bias: u32,
    /// High 24 bits rotate the shape. The low byte selects the first
    /// fan edge or the shift to apply to the star's inner points.
    pub phase: u32,
}

fn ray(r: Records<'_>, angle: i32, radius: i32) -> Point {
    let (sin, cos) = sincos(r, angle as u16);
    [cos, sin].map(|v| v.wrapping_mul(radius) >> 16)
}

fn quadrant([x, y]: Point, [u, v]: Point, q: u32) -> Point {
    match q & 3 {
        0 => [x + u, y + v],
        1 => [x - v, y + u],
        2 => [x - u, y - v],
        _ => [x + v, y - u],
    }
}

impl Glow {
    fn samples(&self, radius: i32) -> u32 {
        // Fans round down to a multiple of four before imposing the
        // cap. The cap itself need not end on a quadrant boundary.
        let desired = if self.star {
            radius.wrapping_mul(4)
        } else {
            radius / 4 * 4
        };
        let count = desired.max(4);
        if count.wrapping_sub(self.cap as i32) < 0 {
            count as u32
        } else {
            self.cap
        }
    }

    fn reserve(&self, r: Records<'_>, center: Point, depth: i32, count: u32) {
        let (fill, edge) = if self.star {
            (self.secondary, self.primary)
        } else {
            (self.primary, self.secondary)
        };
        // A zero cap still reserves a command. Short stars leave all
        // coordinates in those reused slots alone.
        for _ in 0..(count as i32).max(1) {
            let packet = Packet::allocate(r);
            r.set_u32(packet.0, depth as u32);
            r.set_u8(packet.0 + packet::COMMAND, 0x5b);
            r.set_u8(packet.0 + packet::BLEND, 2);
            if !self.star {
                packet.set_xy(r, 0, center);
            }
            r.set_u32(packet.colour(0), fill & !255);
            r.set_u32(packet.colour(1), edge);
            r.set_u32(packet.colour(2), edge);
            r.set_u8(packet.0 + packet::FORMAT, 7);
        }
    }

    pub fn draw(&self, r: Records<'_>, [x, y, z]: [i16; 3]) {
        let center = [x, y].map(i32::from);
        let depth = i32::from(z).wrapping_sub(self.bias as i32);
        if depth <= 0 {
            return;
        }
        let radius = if z == 0 {
            0
        } else {
            ((self.size << 12) as i32).wrapping_div(i32::from(z))
        };
        let count = self.samples(radius);
        let base = r.u32(packet::CURSOR);
        self.reserve(r, center, depth, count);
        if (count as i32) < 4 {
            return;
        }

        // A turn has 4096 angle units and the subdivision keeps five
        // extra bits until each individual ray is sampled.
        let step = (4096 << 5) / count;
        let angle = (self.phase as i32) >> 8;
        let shift = self.phase & 255;
        let mut position = if self.star {
            step
        } else {
            (shift + 1) * step + 16
        };
        let mut previous = if self.star {
            [0; 2]
        } else {
            ray(r, angle, radius)
        };
        for i in 0..count / 4 {
            let next = ray(r, angle + (position >> 5) as i32, radius);
            for q in 0u32..4 {
                let packet = Packet(base + (q * count / 4 + i) * packet::BYTES);
                if self.star {
                    // Odd quadrants reverse the inner edge winding.
                    let inner = next.map(|v| v.wrapping_shr(shift));
                    packet.set_xy(r, 0, quadrant(center, next, q));
                    packet.set_xy(r, 1, quadrant(center, inner, 1u32.wrapping_sub(q)));
                    packet.set_xy(r, 2, quadrant(center, inner, 3 - q));
                } else {
                    packet.set_xy(r, 1, quadrant(center, previous, q));
                    packet.set_xy(r, 2, quadrant(center, next, q));
                }
            }
            previous = next;
            position += step;
        }
    }
}

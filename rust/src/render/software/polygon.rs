//! Route whole faces to a scanline painter or a triangle fan. A quad
//! with two low corners needs a different split before either walk.
use super::{
    commands::{Bounds, Corner},
    material::{Painter, Raster},
    pixels::{Target, shade},
    raster::{self, Vertex},
    scan,
};

#[derive(Clone, Copy)]
pub(super) struct Face {
    pub vertices: [Corner; 4],
    pub bounds: Bounds,
    pub style: u8,
    pub blend: u8,
    pub width: i32,
    pub height: i32,
    pub uv_scale: f32,
}

/// A product with a negative factor and a zero keeps a negative sign.
/// That sign selects the winding even for a collapsed triangle. Keep
/// both exact products until the final conversion to single precision.
fn orientation(a: Corner, b: Corner, c: Corner) -> f32 {
    let dx = |v: Corner| f64::from(i32::from(v.x) - i32::from(b.x));
    let dy = |v: Corner| f64::from(i32::from(v.y) - i32::from(b.y));
    (dx(a) * dy(c) - dx(c) * dy(a)) as f32
}

impl Face {
    fn reverse(&self, mode: Raster) -> bool {
        let [a, b, c, d] = self.vertices;
        // A pointed ramp wall can collapse its first two corners. Only
        // opaque fixed-palette quads with matching UVs use the other triangle.
        if self.bounds.count == 4
            && self.style & 7 == 4
            && mode == Raster::Texture
            && (a.x, a.y, a.u, a.v) == (b.x, b.y, b.u, b.v)
            && (b.x, b.y) != (c.x, c.y)
        {
            let other = orientation(a, c, d);
            if other != 0.0 {
                return other.is_sign_negative();
            }
        }
        orientation(a, b, c).is_sign_negative()
    }

    fn fan(&self, t: &Target<'_>, mode: Raster) {
        let count = self.bounds.count;
        let reverse = self.reverse(mode);
        let mut vertices = [Vertex::default(); 4];
        for (i, out) in vertices[..count].iter_mut().enumerate() {
            let v = self.vertices[if reverse { count - i - 1 } else { i }];
            *out = Vertex {
                x: v.x,
                y: v.y,
                u: f32::from(v.u) * self.uv_scale,
                v: f32::from(v.v) * self.uv_scale,
                level: u16::from(v.level.clamp(7, 248)),
                rgb: v.rgb.map(|n| u16::from(n.clamp(7, 248))),
            };
        }
        if matches!(mode, Raster::TintAdd | Raster::TintSubtract) {
            // The first colour belongs to the packet, independent of winding.
            vertices[0].rgb = shade(self.vertices[0].rgb).map(|n| n as u16);
        }
        raster::draw(t, mode, &vertices[..count]);
    }

    fn material(&self, t: &Target<'_>, painter: Painter) {
        match painter {
            Painter::Scan(path) => scan::draw(t, self, path),
            Painter::Raster(mode) => self.fan(t, mode),
        }
    }

    fn split(mut self, t: &Target<'_>, painter: Painter, replace: usize) {
        // Draw 0/1/3 and 3/1/2 without moving the colour or light slots.
        let d = self.vertices[3];
        let corner = &mut self.vertices[replace];
        (corner.x, corner.y, corner.u, corner.v) = (d.x, d.y, d.u, d.v);
        let (mut b, left, right) = Bounds::measure(&self.vertices[..3]);
        if b.bottom < 0
            || b.top >= b.bottom
            || right < 0
            || right <= left
            || left >= self.width
            || b.top >= self.height
        {
            return;
        }
        b.bottom = b.bottom.min(self.height);
        self.bounds = b;
        self.material(t, painter);
    }

    pub fn draw(mut self, t: &Target<'_>, painter: Painter) {
        let b = self.bounds;
        if !(3..=4).contains(&b.count) || b.first >= b.count || b.top >= self.height {
            return;
        }
        if b.count == 4 {
            let y = |offset: usize| self.vertices[(b.first + offset) & 3].y;
            if y(2) < y(1) && y(2) < y(3) {
                self.split(t, painter, 2);
                self.split(t, painter, 0);
                return;
            }
        }
        self.bounds.bottom = b.bottom.min(self.height);
        self.material(t, painter);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn signed_zero_and_exact_products_choose_winding() {
        let p = |x, y| Corner {
            x,
            y,
            ..Default::default()
        };
        assert_eq!(
            orientation(p(-6, 31), p(12, 31), p(12, 31)).to_bits(),
            0x80000000
        );
        assert_eq!(orientation(p(12, 31), p(-6, 31), p(-6, 31)).to_bits(), 0);
        assert_eq!(orientation(p(0, 0), p(1, 1), p(1, 0)), 1.0);
        assert_eq!(orientation(p(1, 0), p(1, 1), p(0, 0)), -1.0);
        for n in (5000..=16000).step_by(125) {
            assert_eq!(orientation(p(n, n + 1), p(0, 0), p(n + 1, n + 2)), -1.0);
        }
    }
}

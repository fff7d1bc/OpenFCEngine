//! Convert one list node to the triangle stream. The original software
//! machine decides coverage and blend mode, even at a larger output size.
use super::{
    CORNERS, Draw, Frame, INDEXED, MAX_DRAWS, MAX_VERTICES, PACKED, Presentation, Result, Source,
    Stats, Storage, Surface, Vertex, half, packet,
};
use packet::{BLEND, BYTES, COLOUR, COMMAND, FORMAT, UV, XY};

const POINT: u8 = 1;
const LINE: u8 = 2;
const TRIANGLE: u8 = 3;
const QUAD: u8 = 4;
const SCALED: u8 = 5;
const SCREEN: u8 = 6;
const BLEND_REQUEST: u8 = 8;
const TEXTURED: u8 = 128;

pub(super) const SOLID: i32 = 0;
const PALETTE: i32 = 1;
const TINTED: i32 = 2;
pub(super) const FLAT: i32 = 3;
const MARKED: i32 = 4;
const MARKED_TINT: i32 = 5;
pub(super) const MASKED_ADD: i32 = 6;
pub(super) const ADD: i32 = 2;

pub(super) struct Packet {
    pub va: u32,
    pub bytes: [u8; BYTES as usize],
}
impl Packet {
    pub fn command(&self) -> u8 {
        self.bytes[COMMAND as usize]
    }
    pub fn style(&self) -> u8 {
        self.command() & 0x70
    }
    pub fn format(&self) -> u8 {
        self.bytes[FORMAT as usize]
    }
    fn kind(&self) -> u8 {
        self.command() & 7
    }
    fn blend(&self) -> u8 {
        self.bytes[BLEND as usize]
    }
    fn textured(&self) -> bool {
        self.command() & TEXTURED != 0
    }
    fn requested(&self) -> bool {
        self.command() & BLEND_REQUEST != 0
    }
    pub fn xy(&self, i: usize) -> [i32; 2] {
        core::array::from_fn(|j| half(&self.bytes, XY as usize + 4 * i + 2 * j) as i16 as i32)
    }
    fn uv(&self, i: usize) -> [u8; 2] {
        core::array::from_fn(|j| self.bytes[UV as usize + 2 * i + j])
    }
    fn line_has_extent(&self, f: &Frame<'_>) -> bool {
        // A collapsed line in the original display mode is discarded.
        // Checking it at output resolution would add a white minimap streak.
        fn pixel(n: i32, size: i32, extent: f32) -> i32 {
            let v = n.wrapping_mul(size) as f32 / extent;
            let i = v as i32;
            i - i32::from(i as f32 > v)
        }
        let [x, y] = self.xy(0);
        let [xx, yy] = self.xy(1);
        pixel(x, f.source_width, 2560.) != pixel(xx, f.source_width, 2560.)
            && pixel(y, f.source_height, 1920.) != pixel(yy, f.source_height, 1920.)
    }
    fn material(&self, d: &mut Draw) {
        let class = i32::from(self.blend());
        let flag = self.requested();
        let style = self.style();
        d.shade = if !self.textured() {
            SOLID
        } else if matches!(style, 0x30 | 0x50) {
            TINTED
        } else {
            PALETTE
        };
        d.alpha = 1.;
        d.blend = if flag && class >= 2 { class } else { 0 };
        if self.kind() < TRIANGLE {
            return;
        }
        if !self.textured() {
            if flag && class == 1 {
                d.blend = 1;
                d.alpha = 0.5;
            }
        } else if self.format() == PACKED {
            if flag && class == 1 {
                d.shade = MARKED;
                d.blend = 1;
            }
        } else if style == 0x30 || style >= 0x60 {
            if flag && class != 1 {
                d.shade = FLAT;
                d.blend = if class == 2 { 2 } else { 3 };
            } else if flag || style >= 0x60 {
                d.shade = if style == 0x30 { MARKED_TINT } else { MARKED };
                d.blend = 1;
            }
        } else if flag && class < 2 && style != 0x50 {
            d.shade = MARKED;
            d.blend = 1;
        }
    }
    fn vertex(&self, i: usize, shade: i32, base: f32) -> Vertex {
        let mut v = Vertex {
            xy: self.xy(i).map(|p| p as f32),
            uv: self.uv(i).map(f32::from),
            rgb: [1.; 3],
            row: base,
            ..Vertex::default()
        };
        let style = self.style();
        let colour = COLOUR as usize
            + if matches!(style, 0x40 | 0x50) {
                4 * i
            } else {
                0
            };
        if matches!(style, 0x20 | 0x40) {
            let intensity = self.bytes[colour];
            // Only a constant palette row rounds down before interpolation.
            v.row += if style == 0x20 {
                f32::from(intensity / 4)
            } else {
                f32::from(intensity) / 4.
            };
            v.rgb = [(f32::from(intensity) / 128.).min(1.); 3];
        } else if !self.textured() || style == 0x10 || style >= 0x30 {
            v.rgb = core::array::from_fn(|j| {
                let c = f32::from(self.bytes[colour + j + 1]) / 128.;
                if shade == MARKED_TINT { c } else { c.min(1.) }
            });
        }
        v
    }

    fn rectangle(&self, v: &mut [Vertex; 4], f: &Frame<'_>) {
        let first = v[0];
        let scaled = self.kind() == SCALED;
        let src = [f.source_width as f32, f.source_height as f32];
        let uv = self.uv(0);
        let texels = self.uv(1);
        let mut origin = first.xy;
        let mut size = if self.textured() {
            texels.map(|x| f32::from(x) * if scaled { 2. } else { 1. })
        } else {
            self.xy(1).map(|x| x as f32)
        };
        if scaled {
            for j in 0..2 {
                let scale = src[j] / [640., 480.][j];
                origin[j] *= scale;
                size[j] *= scale;
            }
        }
        for (dst, corner) in v.iter_mut().zip([[0u8, 0], [1, 0], [1, 1], [0, 1]]) {
            *dst = first;
            for j in 0..2 {
                dst.xy[j] =
                    (origin[j] + f32::from(corner[j]) * size[j]) * ([2560., 1920.][j] / src[j]);
                dst.uv[j] = f32::from(uv[j].wrapping_add(corner[j] * texels[j]));
            }
            f.display.project(dst);
        }
    }
    fn is_flash(&self, right: i32) -> bool {
        self.command() == 0x3c
            && self.format() == INDEXED
            && self.blend() == 2
            && self.xy(0) == [0, 0]
            && self.xy(1) == [right, 0]
            && self.xy(2) == [right, 1920]
            && self.xy(3) == [0, 1920]
    }
    fn is_wedge(&self) -> bool {
        self.command() == 0x5b && self.format() == INDEXED && self.blend() == 2
    }
    fn bounds(&self, n: usize) -> [u8; 4] {
        let mut bounds = [255, 255, 0, 0];
        for i in 0..n {
            for (j, p) in self.uv(i).into_iter().enumerate() {
                bounds[j] = bounds[j].min(p);
                bounds[j + 2] = bounds[j + 2].max(p);
            }
        }
        bounds
    }
}
impl Presentation {
    fn project(self, v: &mut Vertex) {
        let scale = self.scale();
        v.xy[0] =
            (v.xy[0] - self.source_extent() as f32 * 0.5) * scale + self.view_width() as f32 * 0.5;
        v.xy[1] = (v.xy[1] - 960.) * scale + self.height as f32 * 0.5;
    }
}
fn line(v: &mut [Vertex; 4], height: i32) {
    // Expand after projection. Preserve the colour and UV at both ends.
    let [a, b, ..] = *v;
    let dx = b.xy[0] - a.xy[0];
    let dy = b.xy[1] - a.xy[1];
    let len = super::sqrt(dx * dx + dy * dy);
    let half = (height as f32 / 480.).max(1.) * 0.5;
    let (x, y) = if len != 0. {
        (-dy / len * half, dx / len * half)
    } else {
        (half, 0.)
    };
    *v = [a, b, b, a];
    for (i, p) in v.iter_mut().enumerate() {
        if i < 2 {
            p.xy[0] -= x;
            p.xy[1] -= y;
        } else {
            p.xy[0] += x;
            p.xy[1] += y;
        }
    }
}

impl Storage {
    pub(super) fn packet(
        &mut self,
        source: &impl Source,
        f: &Frame<'_>,
        p: Packet,
        stats: &mut Stats,
        surfaces: &mut alloc::vec::Vec<Surface>,
    ) -> Result {
        let va = p.va;
        let kind = p.kind();
        if kind == 0 {
            return Err(stats.refuse(
                va,
                "viewport/control packet requires source viewport snapshot",
            ));
        }
        if kind == 7 {
            return Err(stats.refuse(
                va,
                format_args!("unsupported primitive/style {kind}/{:02x}", p.style()),
            ));
        }
        if p.blend() > 3 {
            return Err(stats.refuse(va, format_args!("unsupported blend class {}", p.blend())));
        }
        if kind == LINE && !p.line_has_extent(f) {
            stats.skipped += 1;
            return Ok(());
        }
        let count = if kind == TRIANGLE { 3 } else { 6 };
        let m = &mut self.mesh;
        if m.draws.len() >= MAX_DRAWS || m.vertices.len() + count > MAX_VERTICES {
            return Err(stats.refuse(va, "frame draw capacity"));
        }
        let (tex, base) = if p.textured() {
            self.pages.texture_for(source, f.radio_image, &p, stats)?
        } else {
            (0, 0.)
        };
        let mut d = Draw {
            first: m.vertices.len() as u32,
            count: count as u32,
            tex,
            hud: source.hud_side(va),
            ..Draw::default()
        };
        p.material(&mut d);
        let n = if kind == TRIANGLE { 3 } else { 4 };
        let mut v = [Vertex::default(); 4];
        for (i, dst) in v[..usize::from(kind.min(4))].iter_mut().enumerate() {
            *dst = p.vertex(i, d.shade, base);
        }
        if matches!(kind, SCALED | SCREEN) {
            p.rectangle(&mut v, f);
        } else {
            for vertex in &mut v[..usize::from(kind)] {
                f.display.project(vertex);
            }
        }
        if d.hud == 0 && p.is_flash(f.display.source_extent()) {
            d.full_view = 1;
            if f.display.aspect == 1 {
                v[0].xy[0] = 0.;
                v[3].xy[0] = 0.;
                v[1].xy[0] = f.display.view_width() as f32;
                v[2].xy[0] = v[1].xy[0];
            }
        }
        match kind {
            POINT => {
                let step = f.display.height as f32 / 480.;
                v[1] = v[0];
                v[1].xy[0] += step;
                v[2] = v[1];
                v[2].xy[1] += step;
                v[3] = v[0];
                v[3].xy[1] += step;
                stats.points += 1;
            }
            LINE => {
                line(&mut v, f.display.height);
                stats.lines += 1;
            }
            _ => {}
        }
        let polygon = matches!(kind, TRIANGLE | QUAD) && d.hud == 0;
        d.polygon = i32::from(polygon);
        // Vertex tint can ignore a blend request. A marked palette can
        // enable blending without one. A receiver must pass both checks.
        let opaque = polygon && p.textured() && d.blend == 0 && !p.requested();
        if f.terrain.is_some() && polygon {
            if p.is_wedge() {
                d.glow_packet = va;
                self.wedges += 1;
            } else if (f.fire.is_some()
                && kind == QUAD
                && d.blend == ADD
                && matches!(d.shade, FLAT | SOLID))
                || (opaque && (kind == QUAD || f.impacts.is_some_and(|pass| pass.count != 0)))
            {
                d.glow_packet = va;
            }
        }
        if let Some(depth) = f.occlusion {
            surfaces.push(Surface::record(depth, va, &v[..n], d.hud != 0, opaque));
        }
        if polygon && p.textured() && p.format() == INDEXED && p.style() < 0x60 && d.blend <= 1 {
            d.world_texture = 1;
            self.pages.active[tex as usize].in_world = 1;
            let bounds = p.bounds(n);
            for vertex in &mut v[..n] {
                vertex.bounds = bounds;
            }
        }
        let shadow = source.shadow(va, count);
        for (i, &j) in CORNERS[..count].iter().enumerate() {
            let mut vertex = v[j];
            if let Some(shadow) = shadow {
                vertex.shadow = shadow[i];
            }
            m.vertices.push(vertex);
        }
        if self.lighting.count != 0 && d.world_texture != 0 && opaque {
            self.lighting.surface(
                f,
                &p,
                &mut m.vertices[d.range()],
                self.pages.indices(tex),
                n,
            );
        }
        m.draws.push(d);
        stats.triangles += count as u32 / 3;
        stats.packets += 1;
        Ok(())
    }
}

#[test]
fn shadow_receivers_follow_the_opacity_of_terrain_draws() {
    crate::records::fixture(0x480000, BYTES as usize, |r| {
        let mut p = Packet {
            va: 0x480000,
            bytes: [0; BYTES as usize],
        };
        for command in [
            0xa3, 0xa4, 0xab, 0xac, 0xc3, 0xc4, 0xcb, 0xcc, 0xd3, 0xd4, 0xdb, 0xdc,
        ] {
            for format in [INDEXED, PACKED] {
                for blend in [1, 2, 3] {
                    for (field, byte) in [(COMMAND, command), (FORMAT, format), (BLEND, blend)] {
                        p.bytes[field as usize] = byte;
                        r.set_u8(p.va + field, byte);
                    }
                    let mut draw = Draw::default();
                    p.material(&mut draw);
                    assert_eq!(
                        packet::Packet(p.va).opaque_terrain(r),
                        draw.blend == 0 && draw.alpha == 1.,
                        "command={command:x} format={format} blend={blend}"
                    );
                }
            }
        }
    });
}

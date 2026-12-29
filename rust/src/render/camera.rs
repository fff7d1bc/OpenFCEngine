//! Read-only descriptors shared by the decoder, both backends and replay.
//! An owner supplies the arrays for one camera. A rewind keeps its own
//! copy because the next decode can overwrite even the texture pages.
pub const TEXTURES: usize = 128;

#[derive(Clone, Copy, Default)]
#[repr(C)]
pub struct Shadow {
    pub surface: [f32; 4],
    pub ids: [u8; 4],
}

#[derive(Clone, Copy, Default)]
#[repr(C)]
pub struct LightWalls {
    pub panels: [[f32; 4]; 20],
    pub masks: [[f32; 4]; 3],
}

#[derive(Clone, Copy, Default)]
#[repr(C)]
pub struct Texture {
    pub indices: *const u8,
    pub palette: *const u16,
    pub format: u32,
    pub rows: u32,
    pub in_world: u32,
    pub slot: u32,
    pub revision: u64,
    pub sheet: u32,
    pub serial: u64,
    pub original: *const u16,
}

#[derive(Clone, Copy, Default)]
#[repr(C)]
pub struct Presentation {
    pub width: i32,
    pub height: i32,
    pub aspect: i32,
    pub view: i32,
    pub clear_rgba: [u8; 4],
    pub smooth_textures: i32,
    pub antialias: i32,
    pub surface_shadows: i32,
    pub edge_hud: i32,
    pub texture_mode: i32,
    pub details: i32,
}

#[derive(Clone, Copy, Default)]
#[repr(C)]
pub struct Draw {
    pub first: u32,
    pub count: u32,
    pub tex: u32,
    pub shade: i32,
    pub blend: i32,
    pub hud: i32,
    pub polygon: i32,
    pub world_texture: i32,
    pub full_view: i32,
    pub alpha: f32,
    pub glow_packet: u32,
}

#[derive(Clone, Copy, Default)]
#[repr(C)]
pub struct Vertex {
    pub xy: [f32; 2],
    pub uv: [f32; 2],
    pub rgb: [f32; 3],
    pub row: f32,
    pub shadow: Shadow,
    pub bounds: [u8; 4],
    pub lights: u16,
}

#[derive(Clone, Copy, Default)]
#[repr(C)]
pub struct Camera {
    pub presentation: Presentation,
    pub source_width: i32,
    pub source_height: i32,
    pub serial: u32,
    pub vertices: *const Vertex,
    pub draws: *const Draw,
    pub order: *const u16,
    pub textures: *const Texture,
    pub vertex_count: u32,
    pub draw_count: u32,
    pub texture_count: u32,
    pub casters: *const [f32; 8],
    pub lamps: *const [f32; 8],
    pub walls: *const LightWalls,
    pub caster_count: u32,
    pub lamp_count: u32,
    pub lit_terrain: u32,
    pub lit_units: u32,
    pub soft_glows: u32,
}

/// A camera borrowed for a synchronous draw or replay capture. Packet
/// order remains available alongside the optional corrected paint order.
/// Texture descriptors point into the same snapshot as the vertex data.
#[derive(Clone, Copy)]
pub struct View<'a> {
    pub info: &'a Camera,
    pub vertices: &'a [Vertex],
    pub draws: &'a [Draw],
    pub order: &'a [u16],
    pub textures: &'a [Texture],
    pub casters: &'a [[f32; 8]],
    pub lamps: &'a [[f32; 8]],
    pub walls: Option<&'a LightWalls>,
}

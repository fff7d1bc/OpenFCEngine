//! OpenGL 3.3 core entry points. Resolve once per context. The same
//! loader path works with SDL and the isolated offscreen caller.
use core::ffi::{CStr, c_char, c_void};

macro_rules! procedures {
    ($($(#[$attr:meta])* $field:ident: $name:ident($($arg:ty),*) $(-> $ret:ty)?,)*) => {
        pub(super) struct Api {
            $($(#[$attr])* pub(super) $field: unsafe extern "system" fn($($arg),*) $(-> $ret)?,)*
        }
        impl Api {
            pub(super) unsafe fn load(mut lookup:impl FnMut(&CStr)->*const c_void)->Result<Self,&'static str> {
                Ok(Self {
                    $($(#[$attr])* $field: {
                        let name=CStr::from_bytes_with_nul(concat!("gl",stringify!($name),"\0").as_bytes()).unwrap();
                        let address=lookup(name);
                        if address.is_null(){return Err(concat!("missing gl",stringify!($name)));}
                        // SAFETY: the caller supplies the current context's loader.
                        // Each GL name below has its matching system ABI signature.
                        unsafe {core::mem::transmute::<*const c_void,unsafe extern "system" fn($($arg),*) $(-> $ret)?>(address)}
                    },)*
                })
            }
        }
    };
}

procedures! {
    #[cfg_attr(feature="module-tests",allow(dead_code))]
    get_string: GetString(u32) -> *const u8,
    get_integer: GetIntegerv(u32, *mut i32),
    get_float: GetFloatv(u32, *mut f32),
    get_boolean: GetBooleanv(u32, *mut u8),
    get_error: GetError() -> u32,
    is_enabled: IsEnabled(u32) -> u8,
    enable: Enable(u32),
    disable: Disable(u32),
    create_shader: CreateShader(u32) -> u32,
    shader_source: ShaderSource(u32, i32, *const *const c_char, *const i32),
    compile_shader: CompileShader(u32),
    get_shader: GetShaderiv(u32, u32, *mut i32),
    get_shader_info_log: GetShaderInfoLog(u32, i32, *mut i32, *mut c_char),
    delete_shader: DeleteShader(u32),
    create_program: CreateProgram() -> u32,
    attach_shader: AttachShader(u32, u32),
    link_program: LinkProgram(u32),
    get_program: GetProgramiv(u32, u32, *mut i32),
    get_program_info_log: GetProgramInfoLog(u32, i32, *mut i32, *mut c_char),
    delete_program: DeleteProgram(u32),
    use_program: UseProgram(u32),
    get_uniform_location: GetUniformLocation(u32, *const c_char) -> i32,
    uniform_4fv: Uniform4fv(i32, i32, *const f32),
    uniform_1i: Uniform1i(i32, i32),
    uniform_1f: Uniform1f(i32, f32),
    uniform_2f: Uniform2f(i32, f32, f32),
    gen_vertex_arrays: GenVertexArrays(i32, *mut u32),
    delete_vertex_arrays: DeleteVertexArrays(i32, *const u32),
    bind_vertex_array: BindVertexArray(u32),
    gen_buffers: GenBuffers(i32, *mut u32),
    delete_buffers: DeleteBuffers(i32, *const u32),
    bind_buffer: BindBuffer(u32, u32),
    buffer_data: BufferData(u32, isize, *const c_void, u32),
    enable_vertex_attrib_array: EnableVertexAttribArray(u32),
    vertex_attrib_pointer: VertexAttribPointer(u32, i32, u32, u8, i32, *const c_void),
    gen_textures: GenTextures(i32, *mut u32),
    delete_textures: DeleteTextures(i32, *const u32),
    active_texture: ActiveTexture(u32),
    bind_texture: BindTexture(u32, u32),
    tex_parameter: TexParameteri(u32, u32, i32),
    tex_image_2d: TexImage2D(u32, i32, i32, i32, i32, i32, u32, u32, *const c_void),
    pixel_store: PixelStorei(u32, i32),
    bind_sampler: BindSampler(u32, u32),
    gen_renderbuffers: GenRenderbuffers(i32, *mut u32),
    delete_renderbuffers: DeleteRenderbuffers(i32, *const u32),
    bind_renderbuffer: BindRenderbuffer(u32, u32),
    renderbuffer_storage_multisample: RenderbufferStorageMultisample(u32, i32, u32, i32, i32),
    framebuffer_renderbuffer: FramebufferRenderbuffer(u32, u32, u32, u32),
    blit_framebuffer: BlitFramebuffer(i32, i32, i32, i32, i32, i32, i32, i32, u32, u32),
    gen_framebuffers: GenFramebuffers(i32, *mut u32),
    delete_framebuffers: DeleteFramebuffers(i32, *const u32),
    bind_framebuffer: BindFramebuffer(u32, u32),
    framebuffer_texture_2d: FramebufferTexture2D(u32, u32, u32, u32, i32),
    check_framebuffer_status: CheckFramebufferStatus(u32) -> u32,
    viewport: Viewport(i32, i32, i32, i32),
    scissor: Scissor(i32, i32, i32, i32),
    clear_color: ClearColor(f32, f32, f32, f32),
    clear: Clear(u32),
    color_mask: ColorMask(u8, u8, u8, u8),
    blend_func_separate: BlendFuncSeparate(u32, u32, u32, u32),
    blend_equation_separate: BlendEquationSeparate(u32, u32),
    draw_arrays: DrawArrays(u32, i32, i32),
    #[cfg(not(feature="module-tests"))]
    read_pixels: ReadPixels(i32, i32, i32, i32, u32, u32, *mut c_void),
    #[cfg(not(feature="module-tests"))]
    tex_sub_image_2d: TexSubImage2D(u32, i32, i32, i32, i32, i32, u32, u32, *const c_void),
}
pub(super) const TEXTURE_2D: u32 = 0x0de1;
pub(super) const TEXTURE0: u32 = 0x84c0;
pub(super) const RGBA: u32 = 0x1908;
pub(super) const RGBA8: u32 = 0x8058;
pub(super) const RED_INTEGER: u32 = 0x8d94;
pub(super) const R8UI: u32 = 0x8232;
pub(super) const R16UI: u32 = 0x8234;
pub(super) const UNSIGNED_BYTE: u32 = 0x1401;
pub(super) const UNSIGNED_SHORT: u32 = 0x1403;
pub(super) const FLOAT: u32 = 0x1406;
pub(super) const NEAREST: u32 = 0x2600;
pub(super) const CLAMP: u32 = 0x812f;
pub(super) const MIN_FILTER: u32 = 0x2801;
pub(super) const MAG_FILTER: u32 = 0x2800;
pub(super) const WRAP_S: u32 = 0x2802;
pub(super) const WRAP_T: u32 = 0x2803;
pub(super) const VERTEX_SHADER: u32 = 0x8b31;
pub(super) const FRAGMENT_SHADER: u32 = 0x8b30;
pub(super) const COMPILE_STATUS: u32 = 0x8b81;
pub(super) const LINK_STATUS: u32 = 0x8b82;
pub(super) const ARRAY_BUFFER: u32 = 0x8892;
pub(super) const ARRAY_BUFFER_BINDING: u32 = 0x8894;
pub(super) const STREAM_DRAW: u32 = 0x88e0;
pub(super) const TRIANGLES: u32 = 4;
pub(super) const DRAW_FRAMEBUFFER: u32 = 0x8ca9;
pub(super) const READ_FRAMEBUFFER: u32 = 0x8ca8;
pub(super) const DRAW_FRAMEBUFFER_BINDING: u32 = 0x8ca6;
pub(super) const READ_FRAMEBUFFER_BINDING: u32 = 0x8caa;
pub(super) const MULTISAMPLE: u32 = 0x809d;
pub(super) const MAX_SAMPLES: u32 = 0x8d57;
pub(super) const RENDERBUFFER: u32 = 0x8d41;
pub(super) const RENDERBUFFER_BINDING: u32 = 0x8ca7;
pub(super) const COLOR_ATTACHMENT: u32 = 0x8ce0;
pub(super) const FRAMEBUFFER_COMPLETE: u32 = 0x8cd5;
pub(super) const COLOR_BUFFER_BIT: u32 = 0x4000;
pub(super) const BLEND: u32 = 0x0be2;
pub(super) const DEPTH: u32 = 0x0b71;
pub(super) const CULL: u32 = 0x0b44;
pub(super) const SCISSOR: u32 = 0x0c11;
pub(super) const DITHER: u32 = 0x0bd0;
pub(super) const STENCIL: u32 = 0x0b90;
pub(super) const SRGB: u32 = 0x8db9;
pub(super) const RASTER_DISCARD: u32 = 0x8c89;
pub(super) const ONE: u32 = 1;
pub(super) const ZERO: u32 = 0;
pub(super) const SRC_ALPHA: u32 = 0x0302;
pub(super) const INV_SRC_ALPHA: u32 = 0x0303;
pub(super) const FUNC_ADD: u32 = 0x8006;
pub(super) const FUNC_REVERSE_SUBTRACT: u32 = 0x800b;
pub(super) const VIEWPORT: u32 = 0x0ba2;
pub(super) const SCISSOR_BOX: u32 = 0x0c10;
pub(super) const CLEAR_COLOR: u32 = 0x0c22;
pub(super) const COLOR_WRITEMASK: u32 = 0x0c23;
pub(super) const CURRENT_PROGRAM: u32 = 0x8b8d;
pub(super) const VERTEX_ARRAY_BINDING: u32 = 0x85b5;
pub(super) const ACTIVE_TEXTURE: u32 = 0x84e0;
pub(super) const TEXTURE_BINDING_2D: u32 = 0x8069;
pub(super) const SAMPLER_BINDING: u32 = 0x8919;
pub(super) const BLEND_SRC_RGB: u32 = 0x80c9;
pub(super) const BLEND_DST_RGB: u32 = 0x80c8;
pub(super) const BLEND_SRC_ALPHA: u32 = 0x80cb;
pub(super) const BLEND_DST_ALPHA: u32 = 0x80ca;
pub(super) const BLEND_EQ_RGB: u32 = 0x8009;
pub(super) const BLEND_EQ_ALPHA: u32 = 0x883d;
pub(super) const UNPACK_ALIGNMENT: u32 = 0x0cf5;
pub(super) const UNPACK_ROW_LENGTH: u32 = 0x0cf2;
pub(super) const UNPACK_SKIP_ROWS: u32 = 0x0cf3;
pub(super) const UNPACK_SKIP_PIXELS: u32 = 0x0cf4;
pub(super) const MAJOR_VERSION: u32 = 0x821b;
pub(super) const MINOR_VERSION: u32 = 0x821c;
pub(super) const MAX_TEXTURE_SIZE: u32 = 0x0d33;

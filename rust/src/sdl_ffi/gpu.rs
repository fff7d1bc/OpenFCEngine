//! SDL 3 GPU calls used by the offscreen scene. The shader bridge checks
//! layout and enum values against the SDL headers selected by the build.
use super::video::Rect;
use core::ffi::{c_char, c_void};

pub(crate) type Handle = *mut c_void;
pub(crate) const RGBA: u32 = 4;
pub(crate) const INDEX: u32 = 34;
pub(crate) const PALETTE: u32 = 37;
pub(crate) const COLOR_TARGET: u32 = 2;
pub(crate) const STORAGE_READ: u32 = 8;
pub(crate) const SAMPLE_4: u32 = 2;
pub(crate) const UPLOAD: u32 = 0;
pub(crate) const DOWNLOAD: u32 = 1;
pub(crate) const VERTEX: u32 = 1;
pub(crate) const CLEAR: u32 = 1;
pub(crate) const RESOLVE: u32 = 2;
pub(crate) const VSYNC: u32 = 0;
pub(crate) const IMMEDIATE: u32 = 1;
pub(crate) const MAILBOX: u32 = 2;
pub(crate) const SRGB: i64 = 301991328;
pub(crate) const HIDDEN: u64 = 8;
pub(crate) const MINIMIZED: u64 = 64;

#[repr(C)]
#[derive(Default)]
pub(crate) struct TextureInfo {
    pub kind: u32,
    pub format: u32,
    pub usage: u32,
    pub width: u32,
    pub height: u32,
    pub layers: u32,
    pub levels: u32,
    pub samples: u32,
    pub props: u32,
}
#[repr(C)]
pub(crate) struct BufferInfo {
    pub usage: u32,
    pub size: u32,
    pub props: u32,
}
#[repr(C)]
#[derive(Default)]
pub(crate) struct TextureTransfer {
    pub buffer: Handle,
    pub offset: u32,
    pub pitch: u32,
    pub rows: u32,
}
#[repr(C)]
#[derive(Default)]
pub(crate) struct Region {
    pub texture: Handle,
    pub mip: u32,
    pub layer: u32,
    pub x: u32,
    pub y: u32,
    pub z: u32,
    pub w: u32,
    pub h: u32,
    pub d: u32,
}
#[repr(C)]
pub(crate) struct Buffer {
    pub buffer: Handle,
    pub offset: u32,
}
#[repr(C)]
pub(crate) struct Range {
    pub buffer: Handle,
    pub offset: u32,
    pub size: u32,
}
#[repr(C)]
#[derive(Default)]
pub(crate) struct Target {
    pub texture: Handle,
    pub mip: u32,
    pub layer: u32,
    pub clear: [f32; 4],
    pub load: u32,
    pub store: u32,
    pub resolve: Handle,
    pub resolve_mip: u32,
    pub resolve_layer: u32,
    pub cycle: bool,
    pub cycle_resolve: bool,
    pub padding: [u8; 2],
}

const _: () = {
    assert!(size_of::<TextureInfo>() == 36 && size_of::<BufferInfo>() == 12);
    if size_of::<Handle>() == 8 {
        assert!(size_of::<TextureTransfer>() == 24 && size_of::<Region>() == 40);
        assert!(size_of::<Buffer>() == 16 && size_of::<Range>() == 16);
        assert!(size_of::<Target>() == 64 && core::mem::offset_of!(Target, resolve) == 40);
    }
};

#[repr(C)]
pub(crate) struct ShaderInfo {
    pub size: usize,
    pub code: *const u8,
    pub entry: *const c_char,
    pub format: u32,
    pub stage: u32,
    pub samplers: u32,
    pub storage_textures: u32,
    pub storage_buffers: u32,
    pub uniform_buffers: u32,
    pub props: u32,
}

#[repr(C)]
#[derive(Default)]
pub(crate) struct BlendState {
    pub source: u32,
    pub destination: u32,
    pub operation: u32,
    pub source_alpha: u32,
    pub destination_alpha: u32,
    pub alpha_operation: u32,
    pub write_mask: u8,
    pub enabled: bool,
    pub masked: bool,
    pub padding: [u8; 2],
}
const _: () = {
    assert!(size_of::<BlendState>() == 32 && core::mem::offset_of!(BlendState, enabled) == 25);
    assert!(core::mem::offset_of!(ShaderInfo, props) == 3 * size_of::<Handle>() + 24);
    if size_of::<Handle>() == 8 {
        assert!(size_of::<ShaderInfo>() == 56);
    }
};

unsafe extern "C" {
    pub(crate) fn SDL_GetGPURendererDevice(renderer: Handle) -> Handle;
    pub(crate) fn SDL_GetGPUDeviceDriver(device: Handle) -> *const c_char;
    pub(crate) fn SDL_GetGPUShaderFormats(device: Handle) -> u32;
    pub(crate) fn SDL_GPUTextureSupportsFormat(
        device: Handle,
        format: u32,
        kind: u32,
        usage: u32,
    ) -> bool;
    pub(crate) fn SDL_GetGPUDeviceProperties(device: Handle) -> u32;
    pub(crate) fn SDL_GetStringProperty(
        id: u32,
        key: *const c_char,
        fallback: *const c_char,
    ) -> *const c_char;
    pub(crate) fn SDL_GetNumberProperty(id: u32, key: *const c_char, fallback: i64) -> i64;
    pub(crate) fn SDL_GetPointerProperty(id: u32, key: *const c_char, fallback: Handle) -> Handle;
    pub(crate) fn SDL_GetRenderWindow(renderer: Handle) -> Handle;
    pub(crate) fn SDL_GetRendererProperties(renderer: Handle) -> u32;
    pub(crate) fn SDL_GetRenderVSync(renderer: Handle, interval: *mut i32) -> bool;
    pub(crate) fn SDL_GetTextureProperties(texture: Handle) -> u32;
    pub(crate) fn SDL_ClearError() -> bool;
    pub(crate) fn SDL_WindowSupportsGPUPresentMode(
        device: Handle,
        window: Handle,
        mode: u32,
    ) -> bool;
    pub(crate) fn SDL_SetGPUSwapchainParameters(
        device: Handle,
        window: Handle,
        composition: u32,
        mode: u32,
    ) -> bool;
    pub(crate) fn SDL_GPUTextureSupportsSampleCount(
        device: Handle,
        format: u32,
        count: u32,
    ) -> bool;
    pub(crate) fn SDL_CreateGPUShader(device: Handle, info: *const ShaderInfo) -> Handle;
    pub(crate) fn SDL_ReleaseGPUShader(device: Handle, shader: Handle);
    pub(crate) fn SDL_ReleaseGPUGraphicsPipeline(device: Handle, pipeline: Handle);
    pub(crate) fn SDL_CreateGPUTexture(device: Handle, info: *const TextureInfo) -> Handle;
    pub(crate) fn SDL_ReleaseGPUTexture(device: Handle, texture: Handle);
    pub(crate) fn SDL_CreateGPUTransferBuffer(device: Handle, info: *const BufferInfo) -> Handle;
    pub(crate) fn SDL_MapGPUTransferBuffer(device: Handle, buffer: Handle, cycle: bool) -> Handle;
    pub(crate) fn SDL_UnmapGPUTransferBuffer(device: Handle, buffer: Handle);
    pub(crate) fn SDL_ReleaseGPUTransferBuffer(device: Handle, buffer: Handle);
    pub(crate) fn SDL_CreateGPUBuffer(device: Handle, info: *const BufferInfo) -> Handle;
    pub(crate) fn SDL_ReleaseGPUBuffer(device: Handle, buffer: Handle);
    pub(crate) fn SDL_AcquireGPUCommandBuffer(device: Handle) -> Handle;
    pub(crate) fn SDL_CancelGPUCommandBuffer(command: Handle) -> bool;
    pub(crate) fn SDL_SubmitGPUCommandBuffer(command: Handle) -> bool;
    pub(crate) fn SDL_SubmitGPUCommandBufferAndAcquireFence(command: Handle) -> Handle;
    pub(crate) fn SDL_WaitForGPUFences(
        device: Handle,
        all: bool,
        fences: *const Handle,
        count: u32,
    ) -> bool;
    pub(crate) fn SDL_ReleaseGPUFence(device: Handle, fence: Handle);
    pub(crate) fn SDL_BeginGPUCopyPass(command: Handle) -> Handle;
    pub(crate) fn SDL_EndGPUCopyPass(pass: Handle);
    pub(crate) fn SDL_UploadToGPUTexture(
        pass: Handle,
        src: *const TextureTransfer,
        dst: *const Region,
        cycle: bool,
    );
    pub(crate) fn SDL_DownloadFromGPUTexture(
        pass: Handle,
        src: *const Region,
        dst: *const TextureTransfer,
    );
    pub(crate) fn SDL_UploadToGPUBuffer(
        pass: Handle,
        src: *const Buffer,
        dst: *const Range,
        cycle: bool,
    );
    pub(crate) fn SDL_BeginGPURenderPass(
        command: Handle,
        targets: *const Target,
        count: u32,
        depth: *const c_void,
    ) -> Handle;
    pub(crate) fn SDL_EndGPURenderPass(pass: Handle);
    pub(crate) fn SDL_SetGPUViewport(pass: Handle, area: *const [f32; 6]);
    pub(crate) fn SDL_SetGPUScissor(pass: Handle, clip: *const Rect);
    pub(crate) fn SDL_BindGPUVertexBuffers(
        pass: Handle,
        first: u32,
        buffers: *const Buffer,
        count: u32,
    );
    pub(crate) fn SDL_BindGPUGraphicsPipeline(pass: Handle, pipeline: Handle);
    pub(crate) fn SDL_BindGPUFragmentStorageTextures(
        pass: Handle,
        first: u32,
        textures: *const Handle,
        count: u32,
    );
    pub(crate) fn SDL_PushGPUVertexUniformData(
        command: Handle,
        slot: u32,
        data: *const c_void,
        bytes: u32,
    );
    pub(crate) fn SDL_PushGPUFragmentUniformData(
        command: Handle,
        slot: u32,
        data: *const c_void,
        bytes: u32,
    );
    pub(crate) fn SDL_DrawGPUPrimitives(
        pass: Handle,
        count: u32,
        instances: u32,
        first: u32,
        base: u32,
    );
}

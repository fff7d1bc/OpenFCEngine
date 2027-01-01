//! GPU storage lives on the renderer thread. Mapped addresses expire on unmap.
use super::*;
use core::mem::{size_of_val, take};

#[derive(Default)]
pub(super) struct Texture {
    device: Handle,
    pub handle: Handle,
}
impl Drop for Texture {
    fn drop(&mut self) {
        if !self.handle.is_null() {
            // SAFETY: this object owns one reference on the same live device.
            unsafe { SDL_ReleaseGPUTexture(self.device, self.handle) }
        }
    }
}
impl Texture {
    pub fn new(device: Handle, format: u32, width: u32, height: u32, aa: bool) -> Option<Self> {
        let info = TextureInfo {
            format,
            width,
            height,
            layers: 1,
            levels: 1,
            usage: if aa { COLOR_TARGET } else { STORAGE_READ },
            samples: if aa { SAMPLE_4 } else { 0 },
            ..TextureInfo::default()
        };
        // SAFETY: SDL copies the validated descriptor before returning.
        let handle = unsafe { SDL_CreateGPUTexture(device, &info) };
        (!handle.is_null()).then_some(Self { device, handle })
    }
    pub fn write<T>(&self, pass: Handle, pixels: &[T], width: u32, height: u32) -> Option<()> {
        let copy = Transfer::upload(self.device, pixels)?;
        let src = TextureTransfer {
            buffer: copy.handle,
            ..Default::default()
        };
        let dst = Region {
            texture: self.handle,
            w: width,
            h: height,
            d: 1,
            ..Default::default()
        };
        // SAFETY: each caller supplies a complete texture plane. SDL may
        // cycle the texture while a previous command still reads it.
        unsafe { SDL_UploadToGPUTexture(pass, &src, &dst, true) }
        Some(())
    }
}

struct Transfer {
    device: Handle,
    handle: Handle,
}
impl Drop for Transfer {
    fn drop(&mut self) {
        // SAFETY: any mapping has ended. SDL's Vulkan and Metal backends
        // retain the backing buffer when recording the copy, so we can
        // release the upload handle before command submission.
        unsafe { SDL_ReleaseGPUTransferBuffer(self.device, self.handle) }
    }
}
impl Transfer {
    fn new(device: Handle, size: u32, usage: u32) -> Option<Self> {
        let info = BufferInfo {
            usage,
            size,
            props: 0,
        };
        // SAFETY: no shader retains the descriptor.
        let handle = unsafe { SDL_CreateGPUTransferBuffer(device, &info) };
        if handle.is_null() {
            None
        } else {
            Some(Self { device, handle })
        }
    }
    fn upload<T>(device: Handle, data: &[T]) -> Option<Self> {
        let bytes = size_of_val(data);
        let upload = Self::new(device, bytes.try_into().ok()?, UPLOAD)?;
        // SAFETY: the newly allocated buffer has exactly this span. A raw
        // copy preserves the unused tail padding of packed GPU vertices
        // without ever observing that padding through a Rust byte slice.
        unsafe {
            let mapped = SDL_MapGPUTransferBuffer(device, upload.handle, false);
            if mapped.is_null() {
                return None;
            }
            ptr::copy_nonoverlapping(data.as_ptr().cast::<u8>(), mapped.cast(), bytes);
            SDL_UnmapGPUTransferBuffer(device, upload.handle);
        }
        Some(upload)
    }
}

#[derive(Default)]
pub(super) struct Vertices {
    device: Handle,
    pub handle: Handle,
    capacity: u32,
}
impl Drop for Vertices {
    fn drop(&mut self) {
        if !self.handle.is_null() {
            // SAFETY: only this vertex bank owns the buffer.
            unsafe { SDL_ReleaseGPUBuffer(self.device, self.handle) }
        }
    }
}
impl Vertices {
    pub fn upload(&mut self, device: Handle, pass: Handle, data: &[Vertex]) -> Option<()> {
        if data.is_empty() {
            return Some(());
        }
        let size = u32::try_from(size_of_val(data)).ok()?;
        if size > self.capacity {
            let capacity = size.checked_next_multiple_of(65536)?;
            let info = BufferInfo {
                size: capacity,
                usage: VERTEX,
                props: 0,
            };
            // SAFETY: an existing buffer stays live until its replacement succeeds.
            let handle = unsafe { SDL_CreateGPUBuffer(device, &info) };
            if handle.is_null() {
                return None;
            }
            *self = Self {
                device,
                handle,
                capacity,
            };
        }
        let upload = Transfer::upload(device, data)?;
        let src = Buffer {
            buffer: upload.handle,
            offset: 0,
        };
        let dst = Range {
            buffer: self.handle,
            offset: 0,
            size,
        };
        // SAFETY: these descriptor ranges are within the two allocations.
        unsafe { SDL_UploadToGPUBuffer(pass, &src, &dst, true) }
        Some(())
    }
}

#[derive(Default)]
pub(super) struct Picture {
    pub wrapper: Handle,
    pub color: Handle,
    pub w: i32,
    pub h: i32,
}
impl Drop for Picture {
    fn drop(&mut self) {
        if !self.wrapper.is_null() {
            // SAFETY: the SDL texture also owns the borrowed GPU color target.
            unsafe { SDL_DestroyTexture(self.wrapper) }
        }
    }
}

impl Picture {
    pub fn resize(&mut self, renderer: Handle, w: i32, h: i32) -> Option<()> {
        if !self.color.is_null() && (self.w, self.h) == (w, h) {
            return Some(());
        }
        if w <= 0 || h <= 0 {
            return None;
        }
        // SAFETY: the wrapper belongs to this renderer. Its texture
        // property is borrowed until the wrapper is destroyed.
        unsafe {
            let wrapper = SDL_CreateTexture(renderer, RGBA32, 2, w, h);
            if wrapper.is_null() {
                return None;
            }
            let color = SDL_GetPointerProperty(
                SDL_GetTextureProperties(wrapper),
                c"SDL.texture.gpu.texture".as_ptr(),
                ptr::null_mut(),
            );
            if color.is_null()
                || !SDL_SetTextureBlendMode(wrapper, 0)
                || !SDL_SetTextureScaleMode(wrapper, 1)
            {
                SDL_DestroyTexture(wrapper);
                return None;
            }
            *self = Self {
                wrapper,
                color,
                w,
                h,
            };
        }
        Some(())
    }

    /// The UI owns a complete RGBA ribbon. Its pitch includes any row
    /// padding and may exceed the width of the destination rectangle.
    pub unsafe fn ribbon(&self, device: Handle, s: &Surface, x: i32, y: i32) -> Option<()> {
        if x < 0
            || y < 0
            || s.w <= 0
            || s.h <= 0
            || s.w > self.w - x
            || s.h > self.h - y
            || s.pitch < s.w.checked_mul(4)?
            || s.pitch % 4 != 0
            || s.pixels.is_null()
        {
            return None;
        }
        let count = (s.pitch as usize).checked_mul(s.h as usize)?;
        // SAFETY: the caller keeps the UI surface readable during upload.
        let data = unsafe { slice::from_raw_parts(s.pixels.cast::<u8>(), count) };
        let upload = Transfer::upload(device, data)?;
        let command = Command::acquire(device)?;
        let src = TextureTransfer {
            buffer: upload.handle,
            pitch: (s.pitch / 4) as u32,
            ..Default::default()
        };
        let dst = Region {
            texture: self.color,
            x: x as u32,
            y: y as u32,
            w: s.w as u32,
            h: s.h as u32,
            d: 1,
            ..Default::default()
        };
        // SAFETY: the bounds above keep the ribbon within the published
        // picture. Do not cycle away the rest of that picture.
        unsafe {
            let pass = SDL_BeginGPUCopyPass(command.handle);
            SDL_UploadToGPUTexture(pass, &src, &dst, false);
            SDL_EndGPUCopyPass(pass);
        }
        drop(upload);
        command.submit()
    }

    pub fn read(&self, device: Handle) -> Option<*mut Surface> {
        if self.color.is_null() {
            return None;
        }
        let pitch = (self.w as u32).checked_mul(4)?;
        let size = pitch.checked_mul(self.h as u32)?;
        let download = Transfer::new(device, size, DOWNLOAD)?;
        let command = Command::acquire(device)?;
        let src = Region {
            texture: self.color,
            w: self.w as u32,
            h: self.h as u32,
            d: 1,
            ..Default::default()
        };
        let dst = TextureTransfer {
            buffer: download.handle,
            ..Default::default()
        };
        // SAFETY: the transfer is large enough for a tightly packed RGBA
        // image. Wait for completion before mapping, then copy full rows
        // into a new, caller-owned SDL surface in the same bottom-up order.
        unsafe {
            let copy = SDL_BeginGPUCopyPass(command.handle);
            SDL_DownloadFromGPUTexture(copy, &src, &dst);
            SDL_EndGPUCopyPass(copy);
            command.fence(device)?.wait()?;
            let src = SDL_MapGPUTransferBuffer(device, download.handle, false).cast::<u8>();
            if src.is_null() {
                return None;
            }
            let result = SDL_CreateSurface(self.w, self.h, RGBA32);
            if let Some(surface) = result.as_ref() {
                for row in 0..self.h as usize {
                    ptr::copy_nonoverlapping(
                        src.add(row * pitch as usize),
                        surface
                            .pixels
                            .cast::<u8>()
                            .add(row * surface.pitch as usize),
                        pitch as usize,
                    );
                }
            }
            SDL_UnmapGPUTransferBuffer(device, download.handle);
            (!result.is_null()).then_some(result)
        }
    }
}

pub(super) struct Command {
    pub handle: Handle,
}
impl Command {
    pub fn acquire(device: Handle) -> Option<Self> {
        // SAFETY: the calling thread owns the device and command lifetime.
        let handle = unsafe { SDL_AcquireGPUCommandBuffer(device) };
        (!handle.is_null()).then_some(Self { handle })
    }
    pub fn submit(mut self) -> Option<()> {
        // SAFETY: a submitted command is consumed, including on failure.
        unsafe { SDL_SubmitGPUCommandBuffer(take(&mut self.handle)) }.then_some(())
    }
    pub fn fence(mut self, device: Handle) -> Option<Fence> {
        // SAFETY: the command owns all passes and each pass has ended.
        let handle = unsafe { SDL_SubmitGPUCommandBufferAndAcquireFence(take(&mut self.handle)) };
        if handle.is_null() {
            None
        } else {
            Some(Fence { device, handle })
        }
    }
}
impl Drop for Command {
    fn drop(&mut self) {
        if !self.handle.is_null() {
            // SAFETY: this command was never submitted or presented.
            unsafe {
                SDL_CancelGPUCommandBuffer(self.handle);
            }
        }
    }
}
pub(super) struct Fence {
    device: Handle,
    handle: Handle,
}
impl Fence {
    pub fn wait(self) -> Option<()> {
        // SAFETY: this is one live fence returned for the device.
        unsafe { SDL_WaitForGPUFences(self.device, true, &self.handle, 1) }.then_some(())
    }
}
impl Drop for Fence {
    fn drop(&mut self) {
        // SAFETY: release once, even if the wait itself failed.
        unsafe { SDL_ReleaseGPUFence(self.device, self.handle) }
    }
}

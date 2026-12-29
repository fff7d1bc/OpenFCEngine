//! Open the complete pipeline set before gameplay. Four-sample support
//! is optional. A failed basic pipeline refuses this renderer cleanly.
use super::*;
use alloc::{
    alloc::{Layout, alloc},
    ffi::CString,
};
use core::fmt::Write;

#[derive(Default)]
pub(super) struct Modes {
    pub current: u32,
    pub menu: u32,
    pub play: u32,
    pub manage: bool,
    pub playing: bool,
}
impl Renderer {
    pub(super) fn name(&self) -> *const c_char {
        // SAFETY: the live device owns this diagnostic name.
        unsafe {
            SDL_GetStringProperty(
                SDL_GetGPUDeviceProperties(self.device),
                c"SDL.gpu.device.name".as_ptr(),
                c"unknown".as_ptr(),
            )
        }
    }

    fn discover_modes(&mut self) {
        // SAFETY: SDL keeps the renderer and window bound throughout
        // setup. Respect an explicit hint, a saved interval or HDR output.
        unsafe {
            let window = SDL_GetRenderWindow(self.renderer);
            let immediate = SDL_WindowSupportsGPUPresentMode(self.device, window, IMMEDIATE);
            let mailbox = SDL_WindowSupportsGPUPresentMode(self.device, window, MAILBOX);
            crate::log!(
                "scene GPU supported immediate={} mailbox={}",
                immediate as i32,
                mailbox as i32
            );
            let mut interval = 0;
            let props = SDL_GetRendererProperties(self.renderer);
            self.modes.manage = SDL_GetHint(c"SDL_RENDER_VSYNC".as_ptr()).is_null()
                && SDL_GetRenderVSync(self.renderer, &mut interval)
                && interval == 1
                && SDL_GetNumberProperty(props, c"SDL.renderer.output_colorspace".as_ptr(), 0)
                    == SRGB;
            self.modes.menu = if mailbox { MAILBOX } else { VSYNC };
            self.modes.play = if immediate {
                IMMEDIATE
            } else {
                self.modes.menu
            };
        }
    }

    pub(super) fn present_mode(&mut self, mode: u32) {
        if !self.modes.manage || mode == self.modes.current {
            return;
        }
        // Select through the device for the entire visit. The SDL
        // renderer interval has an independent cache of its last choice.
        // SAFETY: only the synchronized SDR window passes discover_modes.
        if !unsafe {
            SDL_SetGPUSwapchainParameters(self.device, SDL_GetRenderWindow(self.renderer), 0, mode)
        } {
            crate::log!("scene GPU presentation change failed: {}", error());
            self.modes.manage = false;
            return;
        }
        self.modes.current = mode;
        let name = match mode {
            MAILBOX => "mailbox",
            IMMEDIATE => "immediate",
            _ => "vsync",
        };
        crate::log!(
            "scene GPU present={name} playing={}",
            self.modes.playing as i32
        );
    }

    fn pipelines(&mut self, program: &Program) -> Result<(), String> {
        let device = self.device;
        let vertex = program.shader(device, false, "vertex shader")?;
        let fragment = program.shader(device, true, "fragment shader")?;
        for (samples, row) in self.pipelines.iter_mut().enumerate() {
            let aa = samples != 0;
            // SAFETY: this is the texture format shared by both image slots.
            if aa && !unsafe { SDL_GPUTextureSupportsSampleCount(device, RGBA, SAMPLE_4) } {
                break;
            }
            for (blend, pipe) in row.iter_mut().enumerate() {
                // SAFETY: both shaders and the selected descriptor factory
                // remain live through each synchronous creation.
                unsafe {
                    SDL_ClearError();
                    *pipe = program.pipeline(device, vertex.handle, fragment.handle, blend, aa);
                }
                if pipe.is_null() {
                    let prefix = if aa { "4x MSAA " } else { "" };
                    let failure = program.failure(format_args!("{prefix}blend pipeline {blend}"));
                    if !aa {
                        return Err(failure);
                    }
                    crate::log!("scene GPU MSAA unavailable: {failure}");
                    break;
                }
            }
        }
        Ok(())
    }

    fn initialize(&mut self, program: &Program) -> Result<(), String> {
        // SAFETY: the decoder returns an independent owned camera store.
        self.scene = decoder::hd_scene_create(8192);
        if self.scene.is_null() {
            return Err(String::from("Out of memory"));
        }
        unsafe { SDL_ClearError() };
        self.dummy = Texture::new(self.device, INDEX, 1, 1, false)
            .ok_or_else(|| program.failure("index texture"))?;
        let start = unsafe { SDL_GetTicksNS() };
        self.pipelines(program)?;
        let pipelines = if self.pipelines[1][BLENDS - 1].is_null() {
            BLENDS
        } else {
            2 * BLENDS
        };
        // SAFETY: both names are borrowed from the bound SDL device.
        unsafe {
            let driver = CStr::from_ptr(SDL_GetGPUDeviceDriver(self.device)).to_string_lossy();
            let device = CStr::from_ptr(self.name()).to_string_lossy();
            let ms = SDL_GetTicksNS().wrapping_sub(start) as f64 / 1e6;
            crate::log!(
                "scene GPU ready driver={driver} device={device} pipelines={pipelines} ms={ms:.2} format={}",
                program.profile().language.to_string_lossy()
            );
        }
        self.discover_modes();
        Ok(())
    }
}
struct Shader {
    device: Handle,
    handle: Handle,
}
impl Drop for Shader {
    fn drop(&mut self) {
        // SAFETY: each shader is released once after pipeline creation.
        unsafe { SDL_ReleaseGPUShader(self.device, self.handle) }
    }
}

impl Program {
    fn failure(&self, stage: impl core::fmt::Display) -> String {
        let why = error();
        let why = if why.is_empty() {
            "see SDL driver log"
        } else {
            &why
        };
        let mut msg = String::new();
        let _ = write!(
            msg,
            "{} {stage} failed: {why}",
            self.profile().language.to_string_lossy()
        );
        msg
    }
    fn shader(&self, device: Handle, fragment: bool, stage: &str) -> Result<Shader, String> {
        let info = self.stage(fragment);
        // SAFETY: the embedded arrays are static. Creation reads the
        // typed descriptor synchronously, before this stage returns.
        let handle = unsafe {
            SDL_ClearError();
            SDL_CreateGPUShader(device, &info)
        };
        if handle.is_null() {
            Err(self.failure(stage))
        } else {
            Ok(Shader { device, handle })
        }
    }

    /// Called only with a live SDL GPU renderer on the screen thread.
    pub(in crate::render_ffi) unsafe fn open(self, renderer: Handle) -> Handle {
        // SAFETY: the renderer owns the borrowed device and its driver name.
        let device = unsafe { SDL_GetGPURendererDevice(renderer) };
        if device.is_null() {
            return ptr::null_mut();
        }
        let profile = self.profile();
        let compatible = unsafe {
            let indices = SDL_GPUTextureSupportsFormat(device, INDEX, 0, STORAGE_READ);
            let palette = SDL_GPUTextureSupportsFormat(device, PALETTE, 0, STORAGE_READ);
            let name = SDL_GetGPUDeviceDriver(device);
            let formats = SDL_GetGPUShaderFormats(device);
            let driver = if name.is_null() {
                c"unknown"
            } else {
                CStr::from_ptr(name)
            };
            profile.compatible(driver, formats, indices, palette)
        };
        if !compatible {
            return ptr::null_mut();
        }
        // A renderer allocation failure must return to the GL/software path.
        // Allocate one Box-sized slot and transfer it only after initialization.
        let slot = unsafe { alloc(Layout::new::<Renderer>()) }.cast::<Renderer>();
        if slot.is_null() {
            unsafe { SDL_SetError(c"Out of memory".as_ptr()) };
            return ptr::null_mut();
        }
        let mut scene = unsafe {
            slot.write(Renderer::default());
            Box::from_raw(slot)
        };
        scene.renderer = renderer;
        scene.device = device;
        scene.label = profile.label.as_ptr();
        if let Err(message) = scene.initialize(&self) {
            drop(scene);
            // Preserve the failing stage across resource release.
            if let Ok(why) = CString::new(message) {
                unsafe {
                    SDL_SetError(c"%s".as_ptr(), why.as_ptr());
                }
            }
            return ptr::null_mut();
        }
        Box::into_raw(scene).cast()
    }
}

//! One immutable pair of shader arrays is compiled into each GPU build.
//! Choose one driver, shader format and entry point for both stages.
use super::*;

#[repr(C)]
#[derive(Clone, Copy)]
pub(super) struct Code {
    pub data: *const u8,
    pub size: usize,
}

#[repr(C)]
struct Build {
    vertex: Code,
    fragment: Code,
    pipeline: unsafe extern "C" fn(Handle, Handle, Handle, *const BlendState, u32) -> Handle,
    metal: bool,
}
const _: () = {
    if size_of::<Handle>() == 8 {
        assert!(size_of::<Build>() == 48 && core::mem::offset_of!(Build, metal) == 40);
    }
};

#[derive(Clone, Copy)]
pub(in crate::render_ffi) struct Program(&'static Build);

pub(in crate::render_ffi) struct Profile {
    pub driver: &'static CStr,
    pub label: &'static CStr,
    pub language: &'static CStr,
    pub entry: &'static CStr,
    pub format: u32,
}

impl Profile {
    pub(super) fn select(metal: bool) -> Self {
        if metal {
            Self {
                driver: c"metal",
                label: c"METAL",
                language: c"MSL",
                entry: c"main0",
                format: 1 << 4,
            }
        } else {
            Self {
                driver: c"vulkan",
                label: c"VULKAN",
                language: c"SPIR-V",
                entry: c"main",
                format: 1 << 1,
            }
        }
    }

    /// An external SDL hint can select a different backend. Check the
    /// driver first, then its language and both indexed texture formats.
    pub(super) fn compatible(
        &self,
        driver: &CStr,
        formats: u32,
        indices: bool,
        palette: bool,
    ) -> bool {
        // SAFETY: all format arguments are live C strings. SDL_SetError
        // stores the diagnostic immediately and always returns false.
        unsafe {
            if !driver
                .to_bytes()
                .eq_ignore_ascii_case(self.driver.to_bytes())
            {
                return SDL_SetError(
                    c"Expected %s GPU driver, got %s".as_ptr(),
                    self.driver.as_ptr(),
                    driver.as_ptr(),
                );
            }
            if formats & self.format == 0 {
                return SDL_SetError(
                    c"%s device does not accept %s shaders".as_ptr(),
                    self.driver.as_ptr(),
                    self.language.as_ptr(),
                );
            }
            if !indices || !palette {
                let missing = if indices { c"R16_UINT" } else { c"R8_UINT" };
                return SDL_SetError(
                    c"%s cannot read %s textures".as_ptr(),
                    self.driver.as_ptr(),
                    missing.as_ptr(),
                );
            }
        }
        true
    }

    pub(super) fn shader(&self, code: Code, fragment: bool) -> ShaderInfo {
        ShaderInfo {
            size: code.size,
            code: code.data,
            entry: self.entry.as_ptr(),
            format: self.format,
            stage: fragment.into(),
            samplers: 0,
            storage_textures: if fragment { 3 } else { 0 },
            storage_buffers: 0,
            uniform_buffers: if fragment { 2 } else { 1 },
            props: 0,
        }
    }
}

impl Program {
    pub(in crate::render_ffi) fn embedded() -> Option<Self> {
        unsafe extern "C" {
            fn fc_built_gpu() -> *const Build;
        }
        // SAFETY: no shader pack in OpenGL-only builds. Otherwise this
        // points to the immutable descriptor and arrays in the executable.
        unsafe { fc_built_gpu().as_ref() }.map(Self)
    }

    pub(in crate::render_ffi) fn profile(self) -> Profile {
        Profile::select(self.0.metal)
    }

    pub(super) fn stage(self, fragment: bool) -> ShaderInfo {
        self.profile().shader(
            if fragment {
                self.0.fragment
            } else {
                self.0.vertex
            },
            fragment,
        )
    }

    pub(super) unsafe fn pipeline(
        self,
        device: Handle,
        vertex: Handle,
        fragment: Handle,
        blend: usize,
        aa: bool,
    ) -> Handle {
        const ZERO: u32 = 1;
        const ONE: u32 = 2;
        const SRC_ALPHA: u32 = 7;
        const INV_SRC_ALPHA: u32 = 8;
        const ADD: u32 = 1;
        const REVERSE_SUBTRACT: u32 = 3;
        // The four decoder passes are opaque, alpha over, additive and
        // subtractive. Keep destination alpha intact for all blended draws.
        let (source, destination, operation) = match blend {
            0 | 2 => (ONE, ONE, ADD),
            1 => (SRC_ALPHA, INV_SRC_ALPHA, ADD),
            3 => (ONE, ONE, REVERSE_SUBTRACT),
            _ => unreachable!(),
        };
        let state = BlendState {
            source,
            destination,
            operation,
            source_alpha: ZERO,
            destination_alpha: ONE,
            alpha_operation: ADD,
            enabled: blend != 0,
            ..BlendState::default()
        };
        // SAFETY: caller keeps both shaders alive on this device for
        // the synchronous construction of the SDL pipeline descriptor.
        unsafe {
            (self.0.pipeline)(
                device,
                vertex,
                fragment,
                &state,
                if aa { SAMPLE_4 } else { 0 },
            )
        }
    }
}

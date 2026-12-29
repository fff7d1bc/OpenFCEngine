//! Compile the required indexed path first. An optional variant that
//! fails to link stays unavailable until a new context is created.
use super::{api::*, shaders};
use crate::profile::settings;
use core::{ffi::CStr, ptr};

const PAGE_DETAIL: usize = 1;
const SOFT_FILTER: usize = 2;
const MATERIAL_DETAILS: usize = 4;
pub(super) fn flags(mode: i32, smooth: i32, details: i32) -> usize {
    (usize::from(mode != 0) * PAGE_DETAIL)
        | (usize::from(smooth != 0) * SOFT_FILTER)
        | (usize::from(details & !settings::BRIGHTNESS != 0) * MATERIAL_DETAILS)
}

pub(super) struct Diagnostic([u8; 1024]);
impl Diagnostic {
    pub(super) fn new() -> Self {
        Self([0; 1024])
    }
    pub(super) fn set(&mut self, message: &str) {
        let n = message.len().min(self.0.len() - 1);
        self.0[..n].copy_from_slice(&message.as_bytes()[..n]);
        self.0[n] = 0;
    }
    pub(super) fn bytes(&self) -> &[u8] {
        let n = self.0.iter().position(|&b| b == 0).unwrap_or(self.0.len());
        &self.0[..n]
    }
    pub(super) fn message(&self) -> &str {
        core::str::from_utf8(self.bytes()).unwrap_or("OpenGL program error")
    }
}

fn compile<const N: usize>(g: &Api, kind: u32, parts: [&CStr; N], log: &mut Diagnostic) -> u32 {
    let source = parts.map(CStr::as_ptr);
    let mut ok = 0;
    // SAFETY: all source pointers refer to terminated, immovable strings.
    // The info log receives a writable buffer of the advertised size.
    unsafe {
        let shader = (g.create_shader)(kind);
        if shader == 0 {
            return 0;
        }
        (g.shader_source)(shader, N as i32, source.as_ptr(), ptr::null());
        (g.compile_shader)(shader);
        (g.get_shader)(shader, COMPILE_STATUS, &mut ok);
        if ok != 0 {
            return shader;
        }
        (g.get_shader_info_log)(
            shader,
            log.0.len() as i32,
            ptr::null_mut(),
            log.0.as_mut_ptr().cast(),
        );
        (g.delete_shader)(shader);
    }
    0
}

fn link(g: &Api, flags: usize, log: &mut Diagnostic) -> u32 {
    let vertex = compile(g, VERTEX_SHADER, [shaders::VERTEX], log);
    if vertex == 0 {
        return 0;
    }
    let fragment = compile(
        g,
        FRAGMENT_SHADER,
        [
            c"#version 330 core\n",
            if flags & PAGE_DETAIL != 0 {
                c"uniform int detail;"
            } else {
                c"const int detail=0;"
            },
            if flags & SOFT_FILTER != 0 {
                c"const bool filter_world=true;"
            } else {
                c"const bool filter_world=false;"
            },
            if flags & MATERIAL_DETAILS != 0 {
                c"\n#define MATERIAL_DETAILS\nuniform int surface_flags,local_lights;uniform vec4 lamps[24],panels[20],cover[3];flat in int light_mask;\n"
            } else {
                c""
            },
            shaders::FRAGMENT,
        ],
        log,
    );
    // SAFETY: the shaders remain live through linking. Both stages are
    // released on every exit, and a failed program is never published.
    unsafe {
        let mut id = if fragment == 0 {
            0
        } else {
            (g.create_program)()
        };
        if id != 0 {
            (g.attach_shader)(id, vertex);
            (g.attach_shader)(id, fragment);
            (g.link_program)(id);
            let mut ok = 0;
            (g.get_program)(id, LINK_STATUS, &mut ok);
            if ok == 0 {
                (g.get_program_info_log)(
                    id,
                    log.0.len() as i32,
                    ptr::null_mut(),
                    log.0.as_mut_ptr().cast(),
                );
                (g.delete_program)(id);
                id = 0;
            }
        }
        (g.delete_shader)(vertex);
        if fragment != 0 {
            (g.delete_shader)(fragment);
        }
        id
    }
}

#[derive(Clone, Copy, Default)]
pub(super) struct Program {
    pub id: u32,
    pub art: i32,
    pub detail: i32,
    pub surface: i32,
    pub lighting: i32,
    pub lamps: i32,
    pub panels: i32,
    pub cover: i32,
    pub shadow: i32,
    pub casters: i32,
    pub hud: i32,
    pub viewport: i32,
    pub shade: i32,
    pub alpha: i32,
    pub midtones: i32,
    pub primed: u32,
    failed: bool,
}

#[derive(Default)]
pub(super) struct Programs(pub [Program; 8]);
impl Programs {
    pub fn get(
        &mut self,
        g: &Api,
        flags: usize,
        error: Option<&mut Diagnostic>,
    ) -> Option<Program> {
        let slot = &mut self.0[flags];
        if slot.id != 0 {
            return Some(*slot);
        }
        if slot.failed {
            return None;
        }
        let mut log = Diagnostic::new();
        let id = link(g, flags, &mut log);
        if id == 0 {
            slot.failed = true;
            if let Some(error) = error {
                *error = log;
            } else {
                crate::log!("HD program failed: {}", log.message());
            }
            if flags != 0 {
                crate::log!("HD shader variant {flags} unavailable, keeping indexed rendering");
            }
            return None;
        }
        // SAFETY: the program has linked in this context. A location of
        // -1 is valid for a uniform removed by the selected variant.
        unsafe {
            let uniform = |name: &CStr| (g.get_uniform_location)(id, name.as_ptr());
            (g.use_program)(id);
            (g.uniform_1i)(uniform(c"indices"), 0);
            (g.uniform_1i)(uniform(c"palette"), 1);
            let art = uniform(c"art");
            (g.uniform_1i)(art, 2);
            *slot = Program {
                id,
                art,
                detail: uniform(c"detail"),
                surface: uniform(c"surface_flags"),
                lighting: uniform(c"local_lights"),
                lamps: uniform(c"lamps[0]"),
                panels: uniform(c"panels[0]"),
                cover: uniform(c"cover[0]"),
                shadow: uniform(c"cast_shadows"),
                casters: uniform(c"casters[0]"),
                hud: uniform(c"hud_offset"),
                viewport: uniform(c"viewport"),
                shade: uniform(c"shade"),
                alpha: uniform(c"alpha"),
                midtones: uniform(c"midtones"),
                ..Program::default()
            };
        }
        Some(*slot)
    }
}

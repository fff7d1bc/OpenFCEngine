//! Inspect each program with no GPU present, then reuse the same Rust
//! factory in the driver fault checks and the offscreen pixel fixture.
use super::{
    program::{Code, Profile},
    *,
};

#[repr(C)]
struct Description {
    driver: *const c_char,
    label: *const c_char,
    language: *const c_char,
    entry: *const c_char,
    format: u32,
}
impl From<Profile> for Description {
    fn from(p: Profile) -> Self {
        Self {
            driver: p.driver.as_ptr(),
            label: p.label.as_ptr(),
            language: p.language.as_ptr(),
            entry: p.entry.as_ptr(),
            format: p.format,
        }
    }
}

#[unsafe(no_mangle)]
extern "C" fn fc_gpu_embedded_program() -> Description {
    Program::embedded().unwrap().profile().into()
}
#[unsafe(no_mangle)]
extern "C" fn fc_gpu_program(metal: bool) -> Description {
    Profile::select(metal).into()
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_gpu_compatible(
    metal: bool,
    driver: *const c_char,
    formats: u32,
    indices: bool,
    palette: bool,
) -> bool {
    // SAFETY: test passes a terminated name or simulates a missing name.
    let name = if driver.is_null() {
        c"unknown"
    } else {
        unsafe { CStr::from_ptr(driver) }
    };
    Profile::select(metal).compatible(name, formats, indices, palette)
}
#[unsafe(no_mangle)]
extern "C" fn fc_gpu_shader(metal: bool, stage: u32, data: *const u8, size: usize) -> ShaderInfo {
    Profile::select(metal).shader(Code { data, size }, stage == 1)
}
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_gpu_open(renderer: Handle) -> Handle {
    // SAFETY: the fixture supplies the active renderer, and will close
    // a successful scene before releasing it.
    unsafe { Program::embedded().unwrap().open(renderer) }
}

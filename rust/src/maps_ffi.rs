//! Pass the same borrowed file through validation and hashing. Only
//! the standalone inspection tool asks for callbacks for individual actors.
#[cfg(not(feature = "module-tests"))]
pub(crate) mod chooser;
#[cfg(feature = "module-tests")]
use crate::maps::inspect;
use crate::{maps::inspect::Input, stdio::Stream};
#[cfg(feature = "module-tests")]
use core::ffi::{c_char, c_void};

impl Input for Stream<'_> {
    fn read(&mut self, data: &mut [u8]) -> bool {
        self.read(data)
    }
    fn length(&mut self) -> Option<i64> {
        self.length()
    }
    fn rewind(&mut self) -> bool {
        self.seek(0)
    }
}

#[cfg(feature = "module-tests")]
fn problem(result: Option<inspect::Result>) -> *const c_char {
    match result {
        None => c"EXPECTED A COMPILED PC MISSION.".as_ptr(),
        Some(Ok(())) => core::ptr::null(),
        Some(Err(message)) => message.as_ptr(),
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_custom_problem(file: *mut c_void) -> *const c_char {
    // SAFETY: the picker keeps its stream open through a synchronous check.
    problem(unsafe { Stream::borrow(file, |f| inspect::assault(f)) })
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_visit_mission_actors(
    file: *mut c_void,
    visit: Option<unsafe extern "C" fn(*mut c_void, i32, u32, u8) -> i32>,
    ctx: *mut c_void,
) -> *const c_char {
    let Some(call) = visit else {
        return c"MISSING MISSION ACTOR VISITOR.".as_ptr();
    };
    // SAFETY: the indexer owns the file and visitor state during the call.
    // The visitor receives only copied fields and its own context.
    problem(unsafe {
        Stream::borrow(file, |file| {
            inspect::actors(file, |template, id, class| {
                call(ctx, template.into(), id, class) == 0
            })
        })
    })
}

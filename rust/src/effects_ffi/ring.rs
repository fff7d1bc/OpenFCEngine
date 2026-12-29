//! Ring dispatch shares the weapon damage implementation. Each recipient
//! samples the current origin, since earlier hits can overwrite the anchor.
use super::Host;
#[cfg(feature = "module-tests")]
use super::{enter, world};
use crate::{damage::area::Blast, effects::ring};

impl ring::Events for Host<'_> {
    fn strike(&self, center: u32, blast: Blast) {
        #[cfg(not(feature = "module-tests"))]
        crate::actors_ffi::damage::send(self.0, blast, || crate::contacts::vector(self.0, center));
        #[cfg(feature = "module-tests")]
        crate::module_tests::effects::wave(self.0, center, blast);
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_check_create_ring(def: u32) -> u32 {
    // SAFETY: the definition stays mapped throughout construction.
    unsafe { enter(|r| world(r).create_ring(def)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_check_update_rings(first: u32, elapsed: u32) {
    // SAFETY: the current mission owns the list and any nested hits.
    unsafe { enter(|r| world(r).update_rings(first, elapsed)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_check_create_dome(size: i16, mode: u8) -> u32 {
    // SAFETY: the fixture provided a mission arena.
    unsafe { enter(|r| world(r).create_dome(size, mode)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_check_release_dome(key: u32) {
    // SAFETY: the fixture releases only owned mesh allocations.
    unsafe { enter(|r| world(r).release_dome(key)) }
}

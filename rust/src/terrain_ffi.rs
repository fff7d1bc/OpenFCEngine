//! Queries take packed copies. Input and output can share storage in a
//! mission record. No borrow of a C buffer escapes the query.
pub(crate) mod level;
#[cfg(feature = "module-tests")]
use crate::actors::Actor;
use crate::geometry::Vec3;
use crate::records::Records;
#[cfg(feature = "module-tests")]
use crate::records::enter;
use crate::terrain::{self, Footprint, Hit};

// SAFETY for the four entry points below: the simulation thread owns
// the record directory. Each input names a full packed point, and each
// non-null output has space for the indicated value. Unaligned scalar
// accesses are intentional, including on 64-bit hosts.
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_floor_height(
    point: *const Vec3,
    normal: *mut Vec3,
    material: *mut u32,
    support: *mut u32,
) -> i32 {
    unsafe {
        if !material.is_null() {
            material.write_unaligned(0);
        }
        let point = point.read_unaligned();
        let Some(sample) =
            enter(|r| terrain::floor(r, point, !normal.is_null(), !support.is_null()))
        else {
            return 0;
        };
        if sample.support.is_some() && !normal.is_null() {
            normal.write_unaligned(sample.normal);
        }
        if !support.is_null() {
            support.write_unaligned(sample.support.map_or(0, Actor::key));
        }
        if !material.is_null() {
            material.write_unaligned(sample.material);
        }
        if sample.support.is_none() && !normal.is_null() {
            normal.write_unaligned(sample.normal);
        }
        sample.height
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_ranked_floor(point: *const Vec3, rank: i32) -> i32 {
    if !(-2..=2).contains(&rank) {
        return 0;
    }
    unsafe { enter(|r| ranked(r, point.read_unaligned(), rank)) }
}

#[cfg(feature = "module-tests")]
unsafe fn report(result: Option<Hit>, hit: *mut Vec3, height: *mut i32) -> u32 {
    let Some(result) = result else {
        return 0;
    };
    // SAFETY: the caller checked the lifetime and size of the two buffers.
    unsafe {
        if !height.is_null() {
            height.write_unaligned(result.top);
        }
        if !hit.is_null() {
            hit.write_unaligned(result.point);
        }
    }
    result.surface
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_cast_ray(
    start: *const Vec3,
    end: *const Vec3,
    hit: *mut Vec3,
    height: *mut i32,
    mode: u32,
) -> u32 {
    unsafe {
        let result =
            enter(|r| terrain::cast(r, start.read_unaligned(), end.read_unaligned(), mode != 0));
        report(result, hit, height)
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_cast_player_beam(
    start: *const Vec3,
    end: *const Vec3,
    hit: *mut Vec3,
) -> u32 {
    unsafe {
        let result = enter(|r| terrain::beam(r, start.read_unaligned(), end.read_unaligned()));
        report(result, hit, core::ptr::null_mut())
    }
}

/// Ribbon clipping needs the first world intersection, including floors.
pub fn intersection(r: Records<'_>, from: Vec3, to: Vec3) -> Option<Vec3> {
    let mut point = [0; 3];
    let surface = ray(r, from, to, true, Some(&mut point));
    (surface != 0).then_some(point)
}

/// Sight and ceiling queries need only the surface code. They share the
/// same grid walk as a projectile, without any output pointers.
pub fn surface(r: Records<'_>, start: Vec3, end: Vec3, floors: bool) -> u32 {
    ray(r, start, end, floors, None)
}

/// A camera also needs the point of impact for a reverse test.
pub fn ray(r: Records<'_>, start: Vec3, end: Vec3, floors: bool, hit: Option<&mut Vec3>) -> u32 {
    #[cfg(feature = "module-tests")]
    if let Some(callback) = probes::get().ray {
        return callback(
            &start,
            &end,
            hit.map_or(core::ptr::null_mut(), |p| p),
            core::ptr::null_mut(),
            u32::from(floors),
        );
    }
    let Some(result) = terrain::cast(r, start, end, floors) else {
        return 0;
    };
    if let Some(point) = hit {
        *point = result.point;
    }
    result.surface
}

pub fn query(
    r: Records<'_>,
    point: Vec3,
    normal: bool,
    material: bool,
    support: bool,
) -> Option<terrain::Sample> {
    #[cfg(feature = "module-tests")]
    if let Some(callback) = probes::get().floor {
        // Height zero is a valid floor. A miss leaves the requested
        // normal and support untouched and clears the material.
        let mut up = [i32::MIN; 3];
        let mut tag = 0;
        let mut deck = u32::MAX;
        let height = callback(
            &point,
            if normal {
                &raw mut up
            } else {
                core::ptr::null_mut()
            },
            if material {
                &raw mut tag
            } else {
                core::ptr::null_mut()
            },
            if support {
                &raw mut deck
            } else {
                core::ptr::null_mut()
            },
        );
        if height == 0 && deck == u32::MAX && up == [i32::MIN; 3] && tag == 0 {
            return None;
        }
        let support = if deck == u32::MAX {
            None
        } else {
            Actor::at(deck)
        };
        let normal = if up == [i32::MIN; 3] { [0; 3] } else { up };
        return Some(terrain::Sample {
            height,
            normal,
            material: tag,
            support,
        });
    }
    let mut sample = terrain::floor(r, point, normal, support)?;
    if !material {
        sample.material = 0;
    }
    Some(sample)
}

pub fn ranked(r: Records<'_>, point: Vec3, rank: i32) -> i32 {
    #[cfg(feature = "module-tests")]
    if let Some(callback) = probes::get().ranked {
        return callback(&point, rank);
    }
    terrain::ranked(r, point, rank)
}

pub fn edge(r: Records<'_>, walls: &mut Footprint, start: Vec3, end: Vec3) -> Option<Hit> {
    #[cfg(feature = "module-tests")]
    if let Some(callback) = probes::get().edge {
        let mut point = [0; 3];
        let surface = callback(walls, &start, &end, &mut point);
        return (surface != 0).then_some(Hit {
            point,
            top: 0,
            surface,
        });
    }
    walls.trace(r, start, end, false)
}

#[cfg(feature = "module-tests")]
mod probes {
    use super::*;
    use crate::mission::State;
    type Floor = extern "C" fn(*const Vec3, *mut Vec3, *mut u32, *mut u32) -> i32;
    type Ranked = extern "C" fn(*const Vec3, i32) -> i32;
    type Ray = extern "C" fn(*const Vec3, *const Vec3, *mut Vec3, *mut i32, u32) -> u32;
    type Edge = extern "C" fn(*mut Footprint, *const Vec3, *const Vec3, *mut Vec3) -> u32;
    #[derive(Copy, Clone)]
    pub(super) struct Probes {
        pub floor: Option<Floor>,
        pub ranked: Option<Ranked>,
        pub ray: Option<Ray>,
        pub edge: Option<Edge>,
    }
    static PROBES: State<Probes> = State::new(Probes {
        floor: None,
        ranked: None,
        ray: None,
        edge: None,
    });
    pub(super) fn get() -> Probes {
        PROBES.try_with(|p| *p).unwrap()
    }
    #[unsafe(no_mangle)]
    extern "C" fn fc_test_terrain(
        floor: Option<Floor>,
        ranked: Option<Ranked>,
        ray: Option<Ray>,
        edge: Option<Edge>,
    ) {
        PROBES
            .try_with(|p| {
                *p = Probes {
                    floor,
                    ranked,
                    ray,
                    edge,
                }
            })
            .unwrap();
    }
    #[unsafe(no_mangle)]
    unsafe extern "C" fn fc_cast_footprint(
        walls: *mut Footprint,
        start: *const Vec3,
        end: *const Vec3,
        hit: *mut Vec3,
    ) -> u32 {
        // SAFETY: a test owns this one-edge query and its selection limit.
        unsafe {
            let result =
                enter(|r| (*walls).trace(r, start.read_unaligned(), end.read_unaligned(), false));
            report(result, hit, core::ptr::null_mut())
        }
    }
}

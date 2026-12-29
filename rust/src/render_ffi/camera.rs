//! The decoder and rewind cache store stable pointers until the end of
//! the current display call. Convert just the advertised live spans,
//! including a camera with no textures or no correction to packet order.
use crate::render::camera::{Camera, TEXTURES, View};
use core::slice;

const MAX_DRAWS: u32 = 8192;

/// SAFETY: for nonzero counts the owner keeps the checked span readable
/// and unchanged throughout the borrow. Counts are bounded at each caller.
pub(super) unsafe fn array<'a, T>(addr: *const T, count: u32) -> Option<&'a [T]> {
    if count == 0 {
        return Some(&[]);
    }
    if addr.is_null() || !addr.is_aligned() {
        return None;
    }
    // SAFETY: all elements belong to one allocation supplied by the owner.
    Some(unsafe { slice::from_raw_parts(addr, count as usize) })
}

/// SAFETY: this camera is a completed decode or a live replay snapshot.
/// The owner preserves every array and page for the returned lifetime.
pub(crate) unsafe fn borrow(camera: &Camera) -> Option<View<'_>> {
    let v = camera;
    if v.draw_count > MAX_DRAWS
        || v.vertex_count > MAX_DRAWS * 6
        || v.texture_count > TEXTURES as u32
        || v.caster_count > 96
        || v.lamp_count > 12
    {
        return None;
    }
    // SAFETY: the limits agree with the decoder. A null order means
    // packet order. A null wall table means no light occlusion.
    let view = unsafe {
        View {
            info: v,
            vertices: array(v.vertices, v.vertex_count)?,
            draws: array(v.draws, v.draw_count)?,
            order: array(v.order, if v.order.is_null() { 0 } else { v.draw_count })?,
            textures: array(v.textures, v.texture_count)?,
            casters: array(v.casters, v.caster_count)?,
            lamps: array(v.lamps, v.lamp_count)?,
            walls: array(v.walls, u32::from(!v.walls.is_null()))?.first(),
        }
    };
    if view.order.iter().any(|&i| u32::from(i) >= v.draw_count)
        || view.draws.iter().any(|d| {
            d.first > v.vertex_count
                || d.count > v.vertex_count - d.first
                || (d.shade != 0 && d.tex >= v.texture_count)
        })
    {
        return None;
    }
    Some(view)
}

#[cfg(test)]
#[test]
fn validate_only_the_active_camera_spans() {
    use crate::render::camera::{Draw, Vertex};
    let vertices = [Vertex::default(); 3];
    let commands = [Draw {
        count: 3,
        ..Draw::default()
    }];
    let order = [0u16];
    let mut camera = Camera {
        vertices: vertices.as_ptr(),
        vertex_count: 3,
        draws: commands.as_ptr(),
        draw_count: 1,
        order: order.as_ptr(),
        ..Camera::default()
    };
    // SAFETY: local arrays stay live. The invalid cases describe fewer
    // vertices, an invalid order entry or a null lamp list, never a short buffer.
    unsafe {
        let v = borrow(&camera).unwrap();
        assert_eq!(v.info.vertex_count, 3);
        assert_eq!(v.vertices.len(), 3);
        assert_eq!(v.draws.len(), 1);
        assert_eq!(v.order, &[0]);
        assert!(v.textures.is_empty() && v.casters.is_empty() && v.lamps.is_empty());
        assert!(v.walls.is_none());
        camera.vertex_count = 2;
        assert!(borrow(&camera).is_none());
        camera.vertex_count = 3;
        let invalid = [1u16];
        camera.order = invalid.as_ptr();
        assert!(borrow(&camera).is_none());
        camera.order = core::ptr::null();
        assert!(borrow(&camera).unwrap().order.is_empty());
        camera.lamp_count = 1;
        assert!(borrow(&camera).is_none());
    }
}

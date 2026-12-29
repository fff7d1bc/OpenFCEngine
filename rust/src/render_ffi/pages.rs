//! Borrow original art while a renderer prepares a texture page.
#[cfg(not(test))]
use super::camera::array;
#[cfg(test)]
use crate::camera_test::array;
use crate::render::{
    atlas::{self, Page, scale::Art},
    camera::Texture,
};

/// SAFETY: the owner keeps all three complete original sheet views
/// readable through this borrow. Missing source data selects indexed art.
pub(crate) unsafe fn page(p: &Page) -> Option<Art<'_>> {
    // SAFETY: the input pointers are fixed-size page views and no
    // mutable access occurs until the preparation pass has returned.
    unsafe { art(p.source, p.indices, p.neutral) }
}

/// SAFETY: the caller holds a complete, stable decode for this pass.
/// Replay snapshots may have a serial but no retained original colours.
pub(crate) unsafe fn original(t: &Texture) -> Option<Art<'_>> {
    if t.original.is_null() || t.palette.is_null() || t.rows != atlas::ROWS as u32 {
        return None;
    }
    // SAFETY: a full bank contains the complete neutral palette row.
    unsafe {
        art(
            t.original,
            t.indices,
            t.palette.cast::<u8>().add(atlas::NEUTRAL),
        )
    }
}

unsafe fn art<'a>(pixels: *const u16, indices: *const u8, neutral: *const u8) -> Option<Art<'a>> {
    // SAFETY: the caller supplies the original 256-square, matching
    // software indices and the 256-entry neutral row for this lifetime.
    unsafe {
        Some(Art {
            source: array(pixels, atlas::PIXELS as u32)?.try_into().ok()?,
            indices: array(indices, atlas::PIXELS as u32)?.try_into().ok()?,
            neutral: array(neutral, atlas::ROW as u32)?.try_into().ok()?,
        })
    }
}

#[cfg(test)]
#[test]
fn original_and_prepared_views_share_the_neutral_palette() {
    let source = vec![0x315e; atlas::PIXELS];
    let indices = vec![0x27; atlas::PIXELS];
    let mut palette = vec![0u16; atlas::PALETTE / 2];
    palette[atlas::NEUTRAL / 2] = 0x1234;
    let prepared = Page {
        serial: 4,
        source: source.as_ptr(),
        indices: indices.as_ptr(),
        neutral: palette[atlas::NEUTRAL / 2..].as_ptr().cast(),
    };
    let mut decoded = Texture {
        original: source.as_ptr(),
        indices: indices.as_ptr(),
        palette: palette.as_ptr(),
        serial: 4,
        rows: atlas::ROWS as u32,
        ..Texture::default()
    };
    // SAFETY: all buffers stay readable across both views and the
    // missing/short cases only remove information from the descriptor.
    unsafe {
        let live = page(&prepared).unwrap();
        let held = original(&decoded).unwrap();
        assert_eq!(live.neutral, held.neutral);
        assert_eq!(&held.neutral[..2], &[0x34, 0x12]);
        assert_eq!(held.source[0], 0x315e);
        assert_eq!(held.indices[0], 0x27);
        decoded.rows = 1;
        assert!(original(&decoded).is_none());
        decoded.rows = atlas::ROWS as u32;
        decoded.original = core::ptr::null();
        assert!(original(&decoded).is_none());
        assert!(page(&Page::default()).is_none());
    }
}

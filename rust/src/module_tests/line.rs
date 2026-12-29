//! The reticle lends two possibly unaligned fields. Read both before
//! publishing either clipped endpoint so overlapping points are safe.
use crate::render::line;

#[unsafe(no_mangle)]
unsafe extern "C" fn fc_clip_packed_line(
    first: *mut [i16; 2],
    second: *mut [i16; 2],
    split: u8,
) -> i32 {
    // SAFETY: the display owns the two four-byte fields for this call.
    unsafe {
        let mut a = first.read_unaligned();
        let mut b = second.read_unaligned();
        let accepted = line::clip(&mut a, &mut b, split != 0);
        first.write_unaligned(a);
        second.write_unaligned(b);
        accepted.into()
    }
}

#[unsafe(no_mangle)]
extern "C" fn fc_check_crossings(x: i32, y: i32, dx: i32, dy: i32, single: i32) -> line::Crossings {
    if single != 0 {
        line::crossings::<true>(x, y, dx, dy)
    } else {
        line::crossings::<false>(x, y, dx, dy)
    }
}

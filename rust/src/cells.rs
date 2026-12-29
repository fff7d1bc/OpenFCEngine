//! Props and sprites share the horizontal world grid. X selects a row and Z a column.
#![forbid(unsafe_code)]
pub fn cell_index(x: i32, z: i32, columns: u32) -> u32 {
    ((x >> 17) as u32)
        .wrapping_mul(columns)
        .wrapping_add_signed(z >> 17)
}

/// Each grid square covers four rows of four subcells. An endpoint
/// outside the square extends the span to the corresponding edge.
pub fn mask(x: u32, z: u32, half_x: u32, half_z: u32) -> u16 {
    fn span(center: u32, half: u32) -> core::ops::RangeInclusive<u32> {
        let subcell = |edge: u32, fallback: u32| {
            if (edge ^ center) >> 17 != 0 {
                fallback
            } else {
                (edge >> 15) & 3
            }
        };
        subcell(center.wrapping_sub(half), 0)..=subcell(center.wrapping_add(half), 3)
    }
    let mut bits = 0;
    for row in span(x, half_x) {
        for column in span(z, half_z) {
            bits |= 0x8000 >> (row * 4 + column);
        }
    }
    bits
}

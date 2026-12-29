//! English sound resources 154 through 162. Each row gives the source
//! byte offset, destination offset and sample count. No media is embedded.
use core::ffi::CStr;
pub const SOURCE_SIZE: i64 = 672256;
pub const BYTES: usize = 19347;
pub const IDENTITY: &CStr = c"319164a8b104331e9334e5943bd27bd0a33d7494595b9586d20f819c0a7bf68e";
pub const DIGEST: &CStr = c"f696a33885602b79f311604ee25f9f20db865674ec4c11befb2aef6ab4b9fac3";
pub const READS: [(u32, usize, usize); 9] = [
    (0x9f314, 0, 669),
    (0x9f5e0, 669, 1751),
    (0x9fce4, 2420, 989),
    (0xa00f0, 3409, 2936),
    (0xa0c94, 6345, 1821),
    (0xa13e0, 8166, 2085),
    (0xa1c34, 10251, 2397),
    (0xa25c0, 12648, 896),
    (0xa296c, 13544, 5803),
];

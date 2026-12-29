//! CRC-32/ISO-HDLC over the exact stored bytes. Profile headers include
//! a cleared checksum word. Replay lines exclude the prefix and newline.
#![forbid(unsafe_code)]
const fn table() -> [u32; 256] {
    let mut result = [0; 256];
    let mut i = 0;
    while i < 256 {
        let mut v = i as u32;
        let mut step = 0;
        while step < 8 {
            v = (v >> 1) ^ if v & 1 != 0 { 0xedb8_8320 } else { 0 };
            step += 1;
        }
        result[i] = v;
        i += 1;
    }
    result
}
pub fn crc32(bytes: &[u8]) -> u32 {
    const STEP: [u32; 256] = table();
    !bytes.iter().fold(!0u32, |crc, &byte| {
        (crc >> 8) ^ STEP[((crc as u8) ^ byte) as usize]
    })
}
#[cfg(test)]
mod tests {
    #[test]
    fn published_check_value() {
        assert_eq!(super::crc32(b"123456789"), 0xcbf4_3926);
        assert_eq!(super::crc32(b""), 0);
    }
}

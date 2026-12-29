//! V1 records a sample of the original 640 by 480 back buffer on the
//! first input and every fifteenth input. HD output never feeds this hash.
#![forbid(unsafe_code)]
use crate::{
    records::Records,
    stream::portrait::{FRAME, HEADER, RADIO_FRAME, RADIO_STREAM},
};
use core::fmt;

const ROW: usize = 2 * 640;
pub type Pixels = [u8; ROW * 480];

fn digest(pixels: &Pixels) -> u32 {
    pixels
        .as_chunks::<ROW>()
        .0
        .iter()
        .step_by(2)
        .flat_map(|row| row.as_chunks::<4>().0.iter())
        .map(|pair| u16::from_le_bytes([pair[0], pair[1]]) as u32)
        .fold(2_166_136_261, super::mix)
}

/// Use the published portrait. Asking for an updated frame could start a
/// voice. V1 accepts counts through 256 here, independently of upload limits.
fn published(r: Records<'_>, image: u32) -> Option<i32> {
    let frame = r.u32(RADIO_FRAME);
    if frame == 0 || !r.readable(image, 4) {
        return None;
    }
    let data = r.u32(image);
    if !r.readable(data, 4) {
        return None;
    }
    let count = r.u32(data);
    let at = frame.checked_sub(data.checked_add(HEADER)?)?;
    let index = at / FRAME;
    ((1..=256).contains(&count) && at.is_multiple_of(FRAME) && index < count)
        .then_some(index as i32)
}

pub struct Picture {
    pub tick: u32,
    pub us: u32,
    hash: u32,
    stream: u32,
    frame: i32,
    origin: u32,
    flags: u8,
}

impl Picture {
    pub fn read(
        r: Records<'_>,
        tick: u32,
        us: u32,
        pixels: &Pixels,
        media: (u32, u32, u8),
    ) -> Self {
        let (image, origin, flags) = media;
        Self {
            tick,
            us,
            hash: digest(pixels),
            stream: r.u32(RADIO_STREAM),
            frame: published(r, image).unwrap_or(-1),
            origin,
            flags,
        }
    }
}

impl fmt::Display for Picture {
    fn fmt(&self, out: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(
            out,
            "tick={} hash={:08x} us={} media_id={} media_frame={} media_origin={} media_flags={}",
            self.tick, self.hash, self.us, self.stream, self.frame, self.origin, self.flags
        )
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    #[test]
    fn writer_samples_original_even_rows_and_even_pixels_in_little_endian_order() {
        let mut bytes: Box<Pixels> = vec![0; ROW * 480].into_boxed_slice().try_into().unwrap();
        bytes[0..4].copy_from_slice(&[0x01, 0x02, 0xff, 0xff]);
        bytes[ROW] = 12;
        bytes[ROW * 478 + 1276] = 35;
        let expected = (1..(320 * 240 - 1))
            .fold(super::super::mix(2_166_136_261, 0x0201), |h, _| {
                super::super::mix(h, 0)
            });
        assert_eq!(digest(&bytes), super::super::mix(expected, 35));
    }
    #[test]
    fn index_requires_a_published_frame_on_a_boundary_in_the_same_clip() {
        fixture(0x500000, 0x20000, |r| {
            let image = 0x502070;
            let data = image + 48;
            r.set_u32(image, data);
            r.set_u32(data, 3);
            r.set_u32(RADIO_STREAM, 42);
            for (offset, expected) in [
                (0, Some(0)),
                (2 * FRAME, Some(2)),
                (3 * FRAME, None),
                (1, None),
            ] {
                r.set_u32(RADIO_FRAME, data + HEADER + offset);
                assert_eq!(published(r, image), expected);
            }
            r.set_u32(RADIO_FRAME, data + HEADER);
            assert_eq!(published(r, 0), None);
            for n in [0, 257] {
                r.set_u32(data, n);
                assert_eq!(published(r, image), None);
            }
            let bytes: Box<Pixels> = vec![0; ROW * 480].into_boxed_slice().try_into().unwrap();
            let picture = Picture::read(r, 1, 123, &bytes, (image, 84, 5));
            assert_eq!(
                picture.to_string(),
                "tick=1 hash=6ad58dc5 us=123 media_id=42 media_frame=-1 media_origin=84 media_flags=5"
            );
        })
    }
}

//! The radio and world screens share an indexed portrait. Keep the same
//! frame origin until a newly playable line actually starts its device.
use super::speech::{FINISHED, IMAGE, PLAYING, PORTRAIT, READY};
use super::{Device, PAUSED, Records, Session, Stream, VOICE};
use crate::actors::{Actor, ActorIdentity, CLOCK};

pub(crate) const RADIO_FRAME: u32 = 0x50e8ec;
pub(crate) const RADIO_STREAM: u32 = 0x50e8f0;
pub(crate) const PENDING: u32 = 0x511f8c;
pub(crate) const HEADER: u32 = 4 + 256 * 2;
pub(crate) const FRAME: u32 = 64 * 48;
use crate::render::{INKS, RENDERER, RGB565};
const INTERVAL: u32 = 30;

/// Keep the recipient with the published picture. A camera may still
/// draw it after the mixer has bound the next line, even for the same key.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub(crate) enum Destination {
    /// A frame supplied directly, without a request in the stream queue.
    Unassigned,
    Hud,
    Screen(ActorIdentity),
}

impl Destination {
    pub(crate) fn on_hud(self, r: Records<'_>) -> bool {
        // A screen can close before a repeated clip reaches the player.
        self == Self::Hud || r.u32(super::SCREENS) == 0
    }

    pub(crate) fn on_screen(self, r: Records<'_>, body: Actor) -> bool {
        match self {
            Self::Unassigned => true,
            Self::Hud => false,
            // Compare against the live drawing actor. The original slot
            // can already be gone by the time the second camera draws.
            Self::Screen(owner) => body.identity(r) == owner,
        }
    }
}

pub fn radio_index(elapsed: u32) -> i32 {
    elapsed as i32 / INTERVAL as i32 - 1
}

fn colour(rgb: u16) -> u16 {
    ((rgb & 0xffe0) << 1) | (rgb & 31)
}

fn convert(r: Records<'_>, resource: u32) {
    if r.u32(RENDERER) != 0 || r.u8(RGB565) == 0 {
        return;
    }
    let palette = r.u32(resource) + 4;
    for i in 0..256 {
        let at = palette + 2 * i;
        let rgb = r.u16(at);
        r.set_u16(at, colour(rgb) | ((rgb >> 10) & 32));
    }
}

impl Stream {
    pub(crate) fn published_destination(&self) -> Destination {
        self.speech.published_destination
    }

    pub fn colours(&mut self, r: Records<'_>) {
        if core::mem::replace(&mut self.converted, true) {
            return;
        }
        if r.u8(RGB565) != 0 && r.u32(RENDERER) == 0 {
            for i in 0..16 {
                let at = INKS + 2 * i;
                r.set_u16(at, colour(r.u16(at)));
            }
        }
    }

    pub fn palette(&self, r: Records<'_>) -> u32 {
        r.u32(self.buffers.image) + 4
    }
    pub fn frame_start(&self) -> u32 {
        self.speech.origin
    }

    fn frame(&mut self, r: Records<'_>) -> u32 {
        if self.speech.flags & IMAGE == 0 {
            return 0;
        }
        let data = r.u32(self.buffers.image);
        let elapsed = r.u32(CLOCK).wrapping_sub(self.speech.origin);
        // The first complete interval selects frame zero. Before a
        // scheduled start, division of a negative delay rounds to zero.
        let index = radio_index(elapsed);
        if index >= r.u32(data) as i32 {
            self.speech.release(PORTRAIT);
            return 0;
        }
        (data + HEADER).wrapping_add((index as u32).wrapping_mul(FRAME))
    }
}

impl Session {
    pub fn finish_media(&self, r: Records<'_>, host: &impl Device, resource: u32, kind: u32) {
        if kind != VOICE {
            convert(r, resource);
            return;
        }
        self.with(Stream::ready);
        if r.u32(PAUSED) == 0 {
            self.with(|s| s.reader.stopped = true);
            self.resume(host, true);
        }
    }

    pub fn radio_frame(&self, r: Records<'_>, host: &impl Device) -> u32 {
        let flags = self.with(|s| s.speech.flags);
        if flags & (READY | FINISHED) != READY {
            return 0;
        }
        if flags & PLAYING == 0 {
            let (key, voice) = self.with(|s| {
                s.speech.flags |= PLAYING;
                (s.speech.key, r.u32(s.buffers.speech))
            });
            host.play(key, r.u32(voice), voice + 4);
            self.with(|s| {
                if s.speech.flags & IMAGE != 0 {
                    s.speech.origin = r.u32(CLOCK).wrapping_sub(INTERVAL);
                } else {
                    // The mixer can release the sound inside play(). With
                    // no picture left, that also completes the whole line.
                    s.speech.release(PORTRAIT);
                }
            });
        }
        self.with(|s| {
            let frame = s.frame(r);
            s.speech.published_destination = s.speech.playing_destination;
            frame
        })
    }
}

pub(crate) const IMAGE_BYTES: u32 = 0x34a54;

/// Both a world screen and the HUD can display the previously published
/// frame. Identify an image by its owner and offsets, since ordinary
/// texture sheets also use slot 13. Only the image has fewer than 256 rows.
pub(crate) fn texture_rows(
    r: Records<'_>,
    image: u32,
    palette: u32,
    pixels: u32,
    style: u8,
    format: u8,
    slot: u8,
) -> Option<u32> {
    page_rows(image, palette, pixels, style, format, slot, || {
        r.readable(image, RESOURCE + 4)
            .then(|| [r.u32(image), r.u32(image + RESOURCE as u32)])
    })
    .filter(|&rows| rows == 0 || r.readable(pixels, FRAME as usize))
}

pub(crate) const RESOURCE: usize = 48;

/// HD reads from a supplied packet image, software from game records.
/// Defer the header read until one address touches the portrait allocation.
pub(crate) fn page_rows(
    image: u32,
    palette: u32,
    pixels: u32,
    style: u8,
    format: u8,
    slot: u8,
    header: impl FnOnce() -> Option<[u32; 2]>,
) -> Option<u32> {
    const CAPACITY: u32 = (IMAGE_BYTES - RESOURCE as u32 - HEADER) / FRAME;
    if image == 0
        || (palette.wrapping_sub(image) >= IMAGE_BYTES && pixels.wrapping_sub(image) >= IMAGE_BYTES)
    {
        return Some(0);
    }
    let [base, count] = header()?;
    image.checked_add(IMAGE_BYTES)?;
    let data = image + RESOURCE as u32;
    let offset = pixels.checked_sub(data + HEADER)?;
    if base != data
        || !(1..=CAPACITY).contains(&count)
        || palette != data + 4
        || !matches!(style, 0x84 | 0x85)
        || format != 7
        || slot != 13
        || !offset.is_multiple_of(FRAME)
        || offset / FRAME >= count
    {
        return None;
    }
    Some(FRAME / 256)
}

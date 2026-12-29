//! Four incoming packets, four pending returns, one device consumer.
//! Source packets stay in the archive block until the device acknowledges.
use super::reader::{CHUNK, Queue};
use super::{Device, Records, Session, Stream};

const MUSIC: u32 = u32::from_be_bytes(*b"MSIC");
const PREFILL: u32 = 2;
const HEADER: u32 = 28;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub(super) enum Phase {
    Off,
    Playing,
    Speech,
    Priming,
    Resuming,
}

pub(super) struct Music {
    pub phase: Phase,
    track_size: u32,
    offset: u32,
    sequence: u32,
    primed: u32,
    incoming: Queue,
    returned: Queue,
}

impl Music {
    pub const fn new() -> Self {
        Self {
            phase: Phase::Off,
            track_size: 0,
            offset: 0,
            sequence: 0,
            primed: 0,
            incoming: Queue::empty(),
            returned: Queue::empty(),
        }
    }
    pub fn reset_track(&mut self) {
        self.track_size = 0;
        self.offset = 0;
    }
}

impl Stream {
    pub fn return_packet(&mut self, r: Records<'_>, packet: u32) {
        if !self.music.returned.offer(packet) {
            self.reader.release(r, packet);
        }
    }

    pub(super) fn reap(&mut self, r: Records<'_>) {
        while let Some(packet) = self.music.returned.take() {
            self.reader.release(r, packet);
        }
    }

    pub(super) fn drain(&mut self, r: Records<'_>) {
        while let Some(packet) = self.music.incoming.take() {
            self.return_packet(r, packet);
        }
    }

    /// The consumer wraps on an overshoot. Restarting a stopped read
    /// below requires an exact end-of-track marker.
    pub fn take_packet(&mut self, r: Records<'_>) -> Option<(u32, u32, u32)> {
        let packet = self.music.incoming.take()?;
        let next = u32::from(r.u16(packet + 22)) + 1;
        self.music.sequence = if next >= u32::from(r.u16(packet + 20)) {
            0
        } else {
            next
        };
        Some((
            packet + HEADER,
            r.u32(packet + 4).wrapping_sub(HEADER),
            packet,
        ))
    }

    pub fn release_music(&mut self, r: Records<'_>) {
        if self.music.phase == Phase::Off {
            return;
        }
        if !self.speech.loading() {
            self.reader.stopped = true;
        }
        self.drain(r);
        self.music.phase = Phase::Off;
    }

    fn resume(&mut self) {
        if !self.reader.stopped || self.speech.loading() {
            return;
        }
        self.music.phase = if self.music.phase == Phase::Off {
            self.music.primed = 0;
            Phase::Priming
        } else {
            Phase::Resuming
        };
        self.reader.resource = u32::MAX;
        self.reader.stopped = false;
        self.reader.position = self
            .reader
            .data_base
            .wrapping_add(self.music.sequence.wrapping_mul(CHUNK))
            .wrapping_add(self.music.offset);
    }

    fn offer(&mut self, r: Records<'_>, owner: u32, packet: u32) -> Option<bool> {
        if r.u32(packet) != MUSIC {
            if self.total == u16::MAX {
                let base = r.u32(packet + 20);
                self.total = (base / CHUNK) as u16;
                self.music.track_size = r.u32(packet + 12);
                self.music.offset = r.u32(packet + 16);
                self.reader.data_base = base;
            }
            return None;
        }
        if matches!(self.music.phase, Phase::Off | Phase::Speech)
            || !self.music.incoming.offer(packet)
        {
            return None;
        }
        self.reader.retain(r, owner, packet);
        if self.music.phase == Phase::Priming {
            self.music.primed = self.music.primed.wrapping_add(1);
            Some(self.music.primed >= PREFILL)
        } else {
            self.music.phase = Phase::Playing;
            Some(false)
        }
    }

    fn restart(&mut self, r: Records<'_>, packet: u32) {
        if self.music.phase != Phase::Off
            && u32::from(r.u16(packet + 22)) + 1 == u32::from(r.u16(packet + 20))
            && self.reader.stopped
        {
            self.reader.stopped = false;
            self.reader.position = self.reader.data_base.wrapping_add(self.music.offset);
        }
    }
}

impl Session {
    pub fn resume(&self, host: &impl Device, check_volume: bool) {
        if self.with(|s| s.music.track_size == 0) || (check_volume && host.music_volume() == 0) {
            return;
        }
        self.with(Stream::resume);
    }

    pub fn packet(&self, r: Records<'_>, host: &impl Device, owner: u32, packet: u32) {
        let Some(start) = self.with(|s| s.offer(r, owner, packet)) else {
            return;
        };
        if start {
            // The device may take both prefilled packets during this call.
            if host.music_start() {
                self.with(|s| s.music.phase = Phase::Playing);
            } else {
                self.with(|s| s.release_music(r));
            }
        }
        self.with(|s| s.restart(r, packet));
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    #[test]
    fn exact_end_restarts_but_only_the_consumer_wraps_on_overshoot() {
        fixture(0x490000, 0x10000, |r| {
            let mut s = Stream::new();
            s.music.phase = Phase::Playing;
            s.music.offset = 22;
            s.reader.data_base = 52;
            let packet = 0x491000;
            for index in 0..=u16::MAX {
                let next = u32::from(index) + 1;
                r.set_u16(packet + 22, index);
                r.set_u32(packet + 4, next);
                for count in [index, next as u16, index.wrapping_add(2)] {
                    r.set_u16(packet + 20, count);
                    assert!(s.music.incoming.offer(packet));
                    let (_, bytes, _) = s.take_packet(r).unwrap();
                    assert_eq!(bytes, next.wrapping_sub(28));
                    assert_eq!(
                        s.music.sequence,
                        if next < u32::from(count) { next } else { 0 }
                    );
                    s.reader.stopped = true;
                    s.reader.position = 0;
                    s.restart(r, packet);
                    if next == u32::from(count) {
                        assert!(!s.reader.stopped);
                        assert_eq!(s.reader.position, 74);
                    } else {
                        assert!(s.reader.stopped);
                        assert_eq!(s.reader.position, 0);
                    }
                }
            }
        });
    }
}

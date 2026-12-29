//! The installed profile is a set of fixed-size records. CRC covers
//! all 104 bytes. The timestamp is part of the identity used for rollback.
use super::{Error, Result};
use crate::file_crc::crc32;
use core::ffi::CStr;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u32)]
pub enum Kind {
    Progress = 1,
    Display,
    Audio,
    Recording,
    Scene,
    Presentation,
    Window,
    Controller,
    Upscaling,
    Details,
    Mix,
    Visuals,
    Camera,
}
impl Kind {
    pub const fn bit(self) -> u32 {
        1 << self as u32
    }
    pub const fn path(self) -> &'static CStr {
        match self {
            Self::Progress => unreachable!(),
            Self::Display => c"display.fcp",
            Self::Audio => c"audio.fcp",
            Self::Recording => c"recording.fcp",
            Self::Scene => c"scene.fcp",
            Self::Presentation => c"presentation.fcp",
            Self::Window => c"window.fcp",
            Self::Controller => c"controller.fcp",
            Self::Upscaling => c"upscaling.fcp",
            Self::Details => c"details.fcp",
            Self::Mix => c"mix.fcp",
            Self::Visuals => c"visuals.fcp",
            Self::Camera => c"camera.fcp",
        }
    }
    fn length(self) -> Option<usize> {
        Some(match self {
            Self::Progress => 68,
            Self::Display => 3,
            Self::Audio | Self::Mix | Self::Scene | Self::Presentation => 2,
            Self::Camera => 8,
            Self::Window => 24,
            Self::Visuals => 4,
            Self::Recording | Self::Upscaling | Self::Details => 1,
            Self::Controller => return None,
        })
    }
}

const MAGIC: &[u8; 8] = b"OFCPREV\0";
const DATA: usize = 36;
const VERSION: u32 = 1;
const LAST_UTC_SECOND: u64 = 253_402_300_799;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Record(pub [u8; 104]);

impl Record {
    pub fn encode(kind: Kind, slot: u32, time: u64, bytes: &[u8]) -> Self {
        let mut data = [0u8; 104];
        data[..8].copy_from_slice(MAGIC);
        data[8..12].copy_from_slice(&VERSION.to_le_bytes());
        data[12..16].copy_from_slice(&(kind as u32).to_le_bytes());
        data[16..20].copy_from_slice(&(bytes.len() as u32).to_le_bytes());
        data[20..24].copy_from_slice(&slot.to_le_bytes());
        data[24..32].copy_from_slice(&time.to_le_bytes());
        data[DATA..DATA + bytes.len()].copy_from_slice(bytes);
        let crc = crc32(&data);
        data[32..36].copy_from_slice(&crc.to_le_bytes());
        Self(data)
    }

    pub fn decode(&self, kind: Kind, slot: u32) -> Result<(u64, &[u8])> {
        let data = &self.0;
        let word = |i: usize| u32::from_le_bytes(data[i..i + 4].try_into().unwrap());
        let mut span = *data;
        span[32..36].fill(0);
        if &data[..8] != MAGIC || word(32) != crc32(&span) {
            return Err(Error::Corrupt);
        }
        let length = word(16) as usize;
        if word(8) != VERSION
            || word(12) != kind as u32
            || kind.length().is_some_and(|n| n != length)
        {
            return Err(Error::Unsupported);
        }
        let time = u64::from_le_bytes(data[24..32].try_into().unwrap());
        if word(20) != slot || time > LAST_UTC_SECOND {
            return Err(Error::Corrupt);
        }
        let body = &data[DATA..];
        let (payload, tail) = body.split_at_checked(length).ok_or(Error::Unsupported)?;
        // These four readers historically ignored unused bytes. Keep
        // accepting existing records without extending the other formats.
        if !matches!(
            kind,
            Kind::Controller | Kind::Recording | Kind::Scene | Kind::Presentation
        ) && tail.iter().any(|&v| v != 0)
        {
            return Err(Error::Unsupported);
        }
        Ok((time, payload))
    }
}

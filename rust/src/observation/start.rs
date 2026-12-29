//! Progress is captured before a mission. Carry words are captured later,
//! when its archive opens. Scripts can tell these two instants apart.
#![forbid(unsafe_code)]
use crate::mission::loadout::{self, FUSION, PLASMA};
use crate::{
    actors::{PLAYER_COUNT, SESSION},
    profile::{
        progress::{self, Progress},
        settings::Camera,
    },
    records::Records,
    replay::Recording,
};
use core::fmt;

pub const PROGRESS: u32 = 0x511e00;
pub(crate) const CARRY: [u32; 8] = [25, 26, 27, 28, 40, 41, 42, 43];

/// A new recording can start between changing maps and publishing the
/// menu's selection to the save. Playback preserves the original bytes.
pub fn snapshot(r: Records<'_>, replaying: bool) -> Progress {
    let mut p = core::array::from_fn(|i| r.u8(PROGRESS + i as u32));
    if !replaying {
        let session = r.u32(SESSION);
        let gear = (session != 0).then(|| [0, 1].map(|seat| loadout::weapons(r, session, seat)));
        progress::capture(&mut p, r.u32(PLAYER_COUNT), gear);
    }
    p
}

pub fn restore(r: Records<'_>, record: &Recording) {
    r.write_bytes(PROGRESS, &record.progress);
    if record.custom != 0 {
        // In the PA menu each group occupies five slots. These two rows
        // are the hidden heavy and special weapons on a custom map.
        r.set_u8(PLASMA, 1);
        r.set_u8(FUSION, 1);
    }
}

#[derive(Debug, PartialEq, Eq)]
pub enum Error {
    MissingSession,
    ChangedProgress,
    ChangedWord(u32),
}

/// A delayed PA grant can depend on word 25. Several other words survive
/// even a switch to Crime War. Recreate them only on an isolated start.
/// A linked replay must observe what the preceding visit actually left.
fn carry(
    r: Records<'_>,
    source: Option<&Recording>,
    linked: bool,
) -> Result<Option<[u32; 8]>, Error> {
    if source.is_some_and(|s| s.has_carry == 0) {
        return Ok(None);
    }
    let session = r.u32(SESSION);
    if session == 0 {
        if source.is_some() {
            return Err(Error::MissingSession);
        }
        crate::log!("recording without prior mission words");
        return Ok(None);
    }
    let mut words = [0; 8];
    for (i, word) in CARRY.into_iter().enumerate() {
        let key = session + 4 * word;
        if let Some(record) = source {
            if linked {
                if r.u32(key) != record.carry[i] {
                    return Err(Error::ChangedWord(word));
                }
            } else {
                r.set_u32(key, record.carry[i]);
            }
        }
        words[i] = r.u32(key);
    }
    Ok(Some(words))
}

#[repr(C)]
pub struct Start {
    pub progress: Progress,
    pub cameras: [Camera; 2],
    pub assisted: u8,
    pub custom: u8,
    pub linked: u8,
}

/// Freeze all fields at archive admission. Setup can publish a different
/// loadout before the live writer starts, even on a direct retry.
#[derive(Debug, PartialEq, Eq)]
pub struct Header {
    progress: Progress,
    carry: Option<[u32; 8]>,
    cameras: Option<[Camera; 2]>,
    assisted: bool,
    custom: bool,
    pub pads: bool,
    pub spawns: bool,
    pub debris: bool,
    pub ballot: bool,
}

impl Start {
    pub fn header(&self, r: Records<'_>, source: Option<&Recording>) -> Result<Header, Error> {
        if self.linked != 0 && source.is_some_and(|s| self.progress != s.progress) {
            return Err(Error::ChangedProgress);
        }
        let include = source.map_or(self.cameras != [Camera::ORIGINAL; 2], |s| {
            s.has_cameras != 0
        });
        Ok(Header {
            progress: self.progress,
            carry: carry(r, source, self.linked != 0)?,
            cameras: include.then_some(self.cameras),
            assisted: source.map_or(self.assisted != 0, |s| s.assisted != 0),
            custom: self.custom != 0,
            pads: source.map_or(self.progress[progress::MODE] == 0, |s| s.pads != 0),
            spawns: source.is_none_or(|s| s.spawns != 0),
            debris: source.is_none_or(|s| s.debris != 0),
            ballot: source.is_some_and(|s| s.ballot != 0),
        })
    }
}

/// Both the opening header and a paused edit save the two camera choices.
pub struct CameraPair(pub [Camera; 2]);

impl fmt::Display for CameraPair {
    fn fmt(&self, out: &mut fmt::Formatter<'_>) -> fmt::Result {
        out.write_str(" cameras=")?;
        for c in self.0 {
            write!(
                out,
                "{:02x}{:02x}{:02x}{:02x}",
                c.start, c.cycle, c.mission, c.last
            )?
        }
        Ok(())
    }
}

impl fmt::Display for Header {
    fn fmt(&self, out: &mut fmt::Formatter<'_>) -> fmt::Result {
        out.write_str("progress=")?;
        for byte in self.progress {
            write!(out, "{byte:02x}")?
        }
        if self.assisted {
            out.write_str(" assisted=1")?
        }
        if let Some(words) = self.carry {
            out.write_str(" carry=")?;
            for word in words {
                write!(out, "{word:08x}")?
            }
        }
        if self.pads {
            out.write_str(" pads=1")?
        }
        if self.custom {
            out.write_str(" custom=1")?
        }
        if self.spawns {
            out.write_str(" spawns=1")?
        }
        if self.debris {
            out.write_str(" debris=1")?
        }
        if self.ballot {
            out.write_str(" ballot=1")?
        }
        if let Some(cameras) = self.cameras {
            write!(out, "{}", CameraPair(cameras))?;
        }
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::mission::phase::LOADOUT;
    use crate::records::fixture;
    fn start() -> Start {
        Start {
            progress: [0; 68],
            cameras: [Camera::ORIGINAL; 2],
            assisted: 0,
            custom: 0,
            linked: 0,
        }
    }

    #[test]
    fn replay_and_live_loadouts_use_the_same_save_without_editing_it() {
        fixture(0x480000, 0xa0000, |r| {
            let world = 0x490080;
            r.set_u32(SESSION, world);
            r.set_u32(PLAYER_COUNT, 2);
            let mut record = Recording::empty();
            record.progress[19] = 1;
            record.progress[22..28].copy_from_slice(&[0, 5, 16, 21, 32, 34]);
            record.custom = 1;
            restore(r, &record);
            assert_eq!(r.u8(0x48761c), 1);
            assert_eq!(r.u8(0x487618), 1);
            for (i, value) in [3, 18, 36, 0x100, 16, 32].into_iter().enumerate() {
                r.set_u32(world + 40 + 4 * i as u32, value);
            }
            let captured = snapshot(r, false);
            assert_eq!(captured[19], 2);
            assert_eq!(&captured[22..28], &[3, 5, 18, 21, 36, 34]);
            assert_eq!(snapshot(r, true), record.progress);
            r.set_u32(world + 52, 1);
            let mut two = record.progress;
            two[19] = 2;
            two[22..28].copy_from_slice(&[3, 1, 18, 16, 36, 32]);
            assert_eq!(snapshot(r, false), two);
            assert_eq!(snapshot(r, true), record.progress);
            r.set_u32(PLAYER_COUNT, 3);
            r.set_u32(SESSION, 0);
            assert_eq!(snapshot(r, false), record.progress);
        });
    }

    #[test]
    fn direct_retry_preserves_progress_before_reset_and_carry_at_archive_open() {
        fixture(0x480000, 0xb0000, |r| {
            let session = 0x490080;
            r.set_u32(SESSION, session);
            r.set_u32(PLAYER_COUNT, 2);
            for (i, id) in [3, 18, 36, 1, 21, 33].into_iter().enumerate() {
                r.set_u32(session + LOADOUT + 4 * i as u32, id);
            }
            // On a direct retry the visit starts before its archive opens.
            let initial = snapshot(r, false);
            crate::mission::flow::reset(r);
            let word = session + 4 * CARRY[0];
            r.set_u32(word, 91);
            let header = {
                let mut launch = start();
                launch.progress = initial;
                launch.cameras[1].start = 4;
                launch.header(r, None).unwrap()
            };
            // The writer can start later without consulting the world again.
            r.set_u32(word, 98);
            r.set_u32(PLAYER_COUNT, 1);
            r.set_u32(session + LOADOUT, 5);
            assert_eq!(header.progress[progress::PLAYERS], 2);
            assert_eq!(&header.progress[22..28], &[3, 1, 18, 21, 36, 33]);
            assert_eq!(header.carry.unwrap()[0], 91);
            assert_eq!(header.cameras.unwrap()[1].start, 4);
        });
    }

    #[test]
    fn continuation_compares_without_repairing_even_one_changed_word() {
        fixture(0x510000, 65536, |r| {
            let mut s = start();
            let mut source = Recording::empty();
            source.has_carry = 1;
            source.carry = [1, 2, 3, 4, 5, 6, 7, 8];
            assert_eq!(s.header(r, Some(&source)), Err(Error::MissingSession));
            let world = 0x514000;
            r.set_u32(SESSION, world);
            assert_eq!(
                s.header(r, Some(&source)).unwrap().carry,
                Some(source.carry)
            );
            s.linked = 1;
            assert!(s.header(r, Some(&source)).is_ok());
            r.set_u32(world + 41 * 4, 99);
            assert_eq!(s.header(r, Some(&source)), Err(Error::ChangedWord(41)));
            assert_eq!(r.u32(world + 41 * 4), 99);
            source.progress[67] = 1;
            assert_eq!(s.header(r, Some(&source)), Err(Error::ChangedProgress));
        });
    }

    #[test]
    fn replay_keeps_the_results_rule_that_recorded_the_match() {
        fixture(0x510000, 65536, |r| {
            let mut s = start();
            s.progress[progress::PLAYERS] = 2;
            let mut source = Recording::empty();
            source.progress = s.progress;
            let old = s.header(r, Some(&source)).unwrap().to_string();
            source.ballot = 1;
            let voted = s.header(r, Some(&source)).unwrap().to_string();
            assert_eq!(voted, format!("{old} ballot=1"));
        });
    }

    #[test]
    fn legacy_header_omissions_survive_a_round_trip() {
        fixture(0x510000, 65536, |r| {
            let mut s = start();
            s.cameras[1].cycle = 3;
            s.assisted = 1;
            s.custom = 1;
            let source = Recording::empty();
            let progress = format!("progress={}", "00".repeat(68));
            assert_eq!(
                s.header(r, Some(&source)).unwrap().to_string(),
                format!("{progress} custom=1")
            );
            assert_eq!(
                s.header(r, None).unwrap().to_string(),
                format!(
                    "{progress} assisted=1 pads=1 custom=1 spawns=1 debris=1 cameras=007f010000030100"
                )
            );
        });
    }
}

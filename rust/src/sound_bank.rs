//! The installed executable is a data source for nine menu effects. Read
//! the declared ranges only. No sample is published until the whole bank
//! has been validated, and every new attempt revokes the previous bank.
#![forbid(unsafe_code)]
pub mod layout;
use layout::{BYTES, READS, SOURCE_SIZE};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(i32)]
pub enum Status {
    Ready,
    Mismatch,
    Unreadable,
    CheckFailed,
}

pub struct Bank([u8; BYTES]);

impl Bank {
    pub fn load(
        length: i64,
        mut read: impl FnMut(u32, &mut [u8]) -> bool,
        verify: impl FnOnce(&mut [u8]) -> Status,
    ) -> Result<Self, Status> {
        if length < 0 {
            return Err(Status::Unreadable);
        }
        if length != SOURCE_SIZE {
            return Err(Status::Mismatch);
        }
        let mut data = [0; BYTES];
        let mut cursor = 0;
        for (start, offset, count) in READS {
            if offset != cursor || count > data.len() - cursor {
                return Err(Status::CheckFailed);
            }
            let destination = &mut data[cursor..cursor + count];
            if !read(start, destination) {
                return Err(Status::Unreadable);
            }
            cursor += count;
        }
        if cursor != BYTES {
            return Err(Status::CheckFailed);
        }
        match verify(&mut data) {
            Status::Ready => Ok(Self(data)),
            status => Err(status),
        }
    }

    pub fn sample(&self, id: u32) -> Option<&[u8]> {
        let index = id.checked_sub(154)? as usize;
        let &(_, offset, count) = READS.get(index)?;
        self.0.get(offset..offset + count)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn read_only_bounded_sample_ranges_in_sound_order() {
        assert_eq!(layout::IDENTITY.to_bytes().len(), 64);
        assert_eq!(layout::DIGEST.to_bytes().len(), 64);
        let mut n = 0;
        let bank = Bank::load(
            SOURCE_SIZE,
            |offset, out| {
                let (start, _, len) = READS[n];
                assert_eq!(offset, start);
                assert_eq!(out.len(), len);
                out.fill(n as u8 + 1);
                n += 1;
                true
            },
            |bytes| {
                assert_eq!(bytes.len(), BYTES);
                Status::Ready
            },
        )
        .unwrap();
        assert_eq!(n, 9);
        for id in 154..=162 {
            let sound = bank.sample(id).unwrap();
            assert!(sound.iter().all(|&b| u32::from(b) == id - 153));
        }
        for id in [0, 153, 163, u32::MAX] {
            assert!(bank.sample(id).is_none());
        }
    }

    #[test]
    fn incomplete_reads_cannot_reach_the_verifier() {
        assert_eq!(
            Bank::load(-1, |_, _| panic!(), |_| panic!()).err(),
            Some(Status::Unreadable)
        );
        assert_eq!(
            Bank::load(SOURCE_SIZE - 1, |_, _| panic!(), |_| panic!()).err(),
            Some(Status::Mismatch)
        );
        for (stop, _, _) in READS {
            let result = Bank::load(SOURCE_SIZE, |offset, _| offset != stop, |_| panic!());
            assert_eq!(result.err(), Some(Status::Unreadable));
        }
        for rejected in [Status::Mismatch, Status::CheckFailed] {
            assert_eq!(
                Bank::load(SOURCE_SIZE, |_, _| true, |_| rejected).err(),
                Some(rejected)
            );
        }
    }
}

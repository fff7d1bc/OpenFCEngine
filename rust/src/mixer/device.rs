//! Keep one output clock across split requests, movies and replay seeks.
use super::BLOCK;

pub type Frame = [i16; 2];
const FRAME_BYTES: usize = size_of::<Frame>();

pub trait Output {
    fn mix(&mut self, first: usize, pcm: &mut [Frame], reset: bool);
    /// Replace the mix with converted movie samples. Zero the unused bytes.
    fn replace(&self, pcm: &mut [Frame]) -> usize;
    fn silent(&self) -> bool;
    fn submit(&mut self, pcm: &[Frame]) -> bool;
}

pub struct Device {
    pcm: [Frame; BLOCK],
    reset: bool,
    previous: u64,
}

impl Device {
    pub const fn new() -> Self {
        Self {
            pcm: [[0; 2]; BLOCK],
            reset: true,
            previous: 0,
        }
    }

    pub fn start(&mut self) {
        self.reset = true;
        self.previous = 0;
    }

    pub fn gap(&mut self, now: u64) -> Option<i32> {
        let then = core::mem::replace(&mut self.previous, now);
        (then != 0).then(|| now.wrapping_sub(then).min(i32::MAX as u64) as i32)
    }

    /// SDL asks for bytes. Round the last block up to a whole stereo frame.
    /// Always advance the game cursors even if another source is audible.
    /// Count complete frames read from the movie converter, including those
    /// later silenced or rejected by the output stream.
    pub fn supply(&mut self, bytes: i32, movie: bool, out: &mut impl Output) -> u32 {
        let frames = (bytes.max(0) as usize).div_ceil(FRAME_BYTES);
        let mut movie_frames_read = 0;
        for first in (0..frames).step_by(BLOCK) {
            let pcm = &mut self.pcm[..BLOCK.min(frames - first)];
            out.mix(first, pcm, self.reset);
            if movie {
                movie_frames_read += out.replace(pcm) as u32;
            }
            let silent = out.silent();
            if silent {
                pcm.fill([0; 2]);
            }
            // Drop the limiter tail after a hidden block, even on a failed write.
            self.reset = silent || movie;
            if !out.submit(pcm) {
                break;
            }
        }
        movie_frames_read
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use alloc::vec::Vec;

    #[derive(Default)]
    struct Sink {
        calls: Vec<(usize, usize, bool)>,
        heard: Vec<Frame>,
        silent: bool,
        fail: bool,
    }
    impl Output for Sink {
        fn mix(&mut self, first: usize, pcm: &mut [Frame], reset: bool) {
            self.calls.push((first, pcm.len(), reset));
            pcm.fill([1, 2]);
        }
        fn replace(&self, pcm: &mut [Frame]) -> usize {
            pcm[0] = [3, 4];
            pcm[1..].fill([0; 2]);
            1
        }
        fn silent(&self) -> bool {
            self.silent
        }
        fn submit(&mut self, pcm: &[Frame]) -> bool {
            self.heard.extend_from_slice(pcm);
            !self.fail
        }
    }

    #[test]
    fn both_hidden_sources_advance_the_game_without_leaking_the_tail() {
        let mut d = Device::new();
        let mut s = Sink::default();
        for n in [-1, 0] {
            assert_eq!(d.supply(n, false, &mut s), 0);
        }
        d.supply((BLOCK * 8 + 9) as i32, false, &mut s);
        assert_eq!(
            s.calls,
            [
                (0, BLOCK, true),
                (BLOCK, BLOCK, false),
                (BLOCK * 2, 3, false)
            ]
        );
        assert!(s.heard.iter().all(|&pair| pair == [1, 2]));
        s.heard.clear();
        s.calls.clear();
        assert_eq!(d.supply(8, true, &mut s), 1);
        s.silent = true;
        assert_eq!(d.supply(4, true, &mut s), 1);
        d.supply(4, false, &mut s);
        s.silent = false;
        d.supply(4, false, &mut s);
        d.supply(4, false, &mut s);
        assert_eq!(
            s.calls,
            [
                (0, 2, false),
                (0, 1, true),
                (0, 1, true),
                (0, 1, true),
                (0, 1, false)
            ]
        );
        assert_eq!(s.heard, [[3, 4], [0; 2], [0; 2], [0; 2], [1, 2], [1, 2]]);
        s.fail = true;
        assert_eq!(d.supply(i32::MAX, true, &mut s), 1);
        assert_eq!(s.calls.len(), 6);
    }

    #[test]
    fn a_reopen_starts_a_fresh_clock_and_cold_limiter() {
        let mut d = Device::new();
        let mut s = Sink::default();
        d.supply(1, false, &mut s);
        assert_eq!(d.gap(0), None);
        assert_eq!(d.gap(12), None);
        assert_eq!(d.gap(62), Some(50));
        assert_eq!(d.gap(u64::MAX), Some(i32::MAX));
        d.start();
        assert_eq!(d.gap(400), None);
        d.supply(2, false, &mut s);
        assert_eq!(s.calls, [(0, 1, true); 2]);
    }
}

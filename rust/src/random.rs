//! One pair of streams serves both players. Rendering an effect can draw
//! between two world decisions. A replay therefore needs the full state,
//! including each ring's cursor, even when the last draw is known.
#![forbid(unsafe_code)]
use crate::mission::State;
use core::mem::{align_of, offset_of, size_of};

const WORDS: usize = 20;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Stream {
    Primary,
    Secondary,
}

#[repr(C)]
#[derive(Clone, Copy, Default, Debug, Eq, PartialEq)]
pub struct Ring {
    words: [u32; WORDS],
    cursor: u32,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
#[repr(C)]
pub struct Streams {
    rings: [Ring; 2],
    scalar: u32,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
#[repr(C)]
pub struct Draw {
    pub slot: u32,
    pub previous: u32,
    pub addend: u32,
    pub value: u32,
}

const _: () = {
    assert!(size_of::<Ring>() == 84 && align_of::<Ring>() == 4);
    assert!(offset_of!(Ring, cursor) == 80);
    assert!(size_of::<Streams>() == 172 && offset_of!(Streams, scalar) == 168);
    assert!(size_of::<Draw>() == 16 && offset_of!(Draw, value) == 12);
};

// Only borrow the live rings for one operation. In particular, a target
// search can resume its walk immediately after a draw.
#[cfg(not(test))]
static GAME: State<Streams> = State::new(Streams::INITIAL);

// Each concurrent Rust fixture owns a game. Its callers still share
// both streams and the same check for reentrant draws.
#[cfg(test)]
std::thread_local! {
    static GAME: State<Streams> = const { State::new(Streams::INITIAL) };
}

fn access<T>(f: impl FnOnce(&mut Streams) -> T) -> T {
    let borrow = |game: &State<Streams>| game.try_with(f);
    #[cfg(not(test))]
    let result = borrow(&GAME);
    #[cfg(test)]
    let result = GAME.with(borrow);
    result.expect("nested access to game randomness")
}

pub fn seed(seed: u32) {
    access(|game| *game = Streams::from_seed(seed));
}

pub fn primary() -> u32 {
    access(|game| game.take(Stream::Primary))
}

pub fn secondary() -> u32 {
    access(|game| game.take(Stream::Secondary))
}

pub fn snapshot() -> Streams {
    access(|game| *game)
}

/// This split multiply treats the high half as signed. A different fold
/// or a normal modulo changes the sequence for seeds with bit 31 set.
fn next(seed: u32) -> u32 {
    let high = ((seed as i32) >> 16) * 16807;
    let low = (seed & 0xffff) * 16807;
    let folded = low
        .wrapping_add(((high as u32) & 0x7fff) << 16)
        .wrapping_add((high >> 15) as u32);
    if folded >> 31 != 0 {
        folded - 0x7fff_ffff
    } else {
        folded
    }
}

impl Streams {
    /// Read-only v1 recording evidence. Avoid exposing the live streams.
    pub fn rings(&self) -> [(&[u32; WORDS], u32); 2] {
        self.rings.each_ref().map(|ring| (&ring.words, ring.cursor))
    }

    pub const INITIAL: Self = Self {
        rings: [Ring {
            words: [0; WORDS],
            cursor: 0,
        }; 2],
        scalar: 0x8969_6798,
    };

    pub fn from_seed(seed: u32) -> Self {
        let mut state = Self::INITIAL;
        state.scalar = seed;
        // The second ring starts at draw 21 of the *same* seed sequence.
        for ring in &mut state.rings {
            ring.cursor = WORDS as u32;
            for word in &mut ring.words {
                state.scalar = next(state.scalar);
                *word = state.scalar;
            }
        }
        state
    }

    pub fn take(&mut self, stream: Stream) -> u32 {
        self.rings[stream as usize].draw().value
    }
}

impl Ring {
    pub fn draw(&mut self) -> Draw {
        // Cursor 20 only appears right after seeding. Both 20 and 0
        // select the last slot on the next draw.
        let slot = if self.cursor == 0 {
            WORDS - 1
        } else {
            self.cursor as usize - 1
        };
        let previous = self.words[slot];
        let addend = self.words[(slot + 3) % WORDS];
        let value = previous.wrapping_add(addend);
        self.words[slot] = value;
        self.cursor = slot as u32;
        Draw {
            slot: self.cursor,
            previous,
            addend,
            value,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use Stream::{Primary, Secondary};

    #[test]
    fn game_draws_advance_only_the_requested_ring() {
        seed(1111);
        let mut expected = Streams::from_seed(1111);
        assert_eq!(primary(), expected.take(Primary));
        assert_eq!(snapshot(), expected);
        assert_eq!(secondary(), expected.take(Secondary));
        assert_eq!(snapshot(), expected);
    }

    #[test]
    fn split_players_and_rendering_advance_the_same_rings() {
        let mut streams = Streams::from_seed(1111);
        assert_eq!(streams.scalar, 1913973096);
        for (stream, expected) in [
            (Primary, 1587503324),
            (Primary, 2390730442),
            (Secondary, 2672142657),
            (Secondary, 100972020),
            (Secondary, 2574763131),
            (Primary, 1205554320),
        ] {
            assert_eq!(streams.take(stream), expected);
        }
        assert_eq!(streams.rings.map(|s| s.cursor), [17, 17]);
        let mut replay = streams;
        for i in 0..200 {
            let stream = if i % 3 == 0 { Secondary } else { Primary };
            assert_eq!(replay.take(stream), streams.take(stream));
        }
        assert_eq!(replay, streams);
        assert_eq!(streams.scalar, 1913973096);
    }

    #[test]
    fn unseeded_draws_are_zero_and_reseeding_resets_both_cursors() {
        let mut game = Streams::INITIAL;
        assert_eq!(game.scalar, 0x89696798);
        assert_eq!(game.rings.map(|r| r.cursor), [0, 0]);
        for _ in 0..80 {
            assert_eq!(game.take(Primary), 0);
            assert_eq!(game.take(Secondary), 0);
        }
        for (seed, first, last) in [
            (0, 0, 0),
            (0x7fff_ffff, 0x7fff_ffff, 0x7fff_ffff),
            (0x8000_0000, 2147466842, 1324430690),
            (0x8000_1234, 78303813, 242379845),
            (u32::MAX, 2147466840, 1362924826),
        ] {
            game = Streams::from_seed(seed);
            assert_eq!(game.rings.map(|r| r.cursor), [20, 20]);
            assert_eq!((game.rings[0].words[0], game.scalar), (first, last));
            assert_eq!(game.rings[1].words[19], last);
        }
    }

    #[test]
    fn ring_wrap_includes_unsigned_overflow() {
        let mut reference = core::array::from_fn(|i| u32::MAX - i as u32);
        let mut ring = Ring {
            words: reference,
            cursor: 20,
        };
        for i in 0..100 {
            let slot = 19 - i % 20;
            let lag = if slot < 17 { slot + 3 } else { slot - 17 };
            reference[slot] = reference[slot].wrapping_add(reference[lag]);
            let draw = ring.draw();
            assert_eq!(draw.slot as usize, slot);
            assert_eq!(draw.value, reference[slot]);
            assert_eq!(ring.words, reference);
        }
    }
}

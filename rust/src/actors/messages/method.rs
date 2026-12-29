//! Shared actor responses. These are also the fallback when a class
//! handles only a subset of the messages delivered to it.
use crate::{
    contacts::{CENTER, VOLUME_RADIUS, vector},
    geometry::{distance3, heading},
    records::Records,
};
use core::array::from_fn;

/// An actor can receive any 32-bit selector. Only these values have a
/// standard meaning. Keep the original word when forwarding a call.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub(crate) enum Method {
    Size,
    Init,
    Draw,
    Death,
    Release,
    Tick,
    Idle,
    Packet,
    Query,
    Contact,
    Read,
    Nearest,
    Impact,
    Heading,
    Color,
    Unknown,
}

impl From<u32> for Method {
    fn from(word: u32) -> Self {
        match word {
            1 => Self::Size,
            2 => Self::Init,
            3 => Self::Draw,
            4 => Self::Death,
            5 => Self::Release,
            6 => Self::Tick,
            7 | 8 => Self::Idle,
            9 => Self::Packet,
            10 => Self::Query,
            11 => Self::Contact,
            12 => Self::Read,
            13 => Self::Nearest,
            14 => Self::Impact,
            15 => Self::Heading,
            16 => Self::Color,
            _ => Self::Unknown,
        }
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub(crate) enum Action {
    Return(u32),
    Initialize,
    Draw,
    End,
    Receive,
}

impl Method {
    pub fn common(self, r: Records<'_>, actor: u32, argument: u32) -> Action {
        Action::Return(match self {
            Self::Size => 160,
            Self::Init => return Action::Initialize,
            Self::Draw if r.u8(actor + 36) & 32 == 0 => return Action::Draw,
            Self::Death => return Action::End,
            Self::Packet | Self::Contact | Self::Impact => return Action::Receive,
            Self::Read => attribute(r, actor, argument),
            Self::Heading => {
                let x = r.u32(actor + 120) as i32;
                let z = r.u32(actor + 128) as i32;
                (heading(r, z, x) >> 12) as u32 & 4095
            }
            Self::Query | Self::Color => 1,
            Self::Draw | Self::Release | Self::Tick | Self::Idle | Self::Nearest => 0,
            Self::Unknown => u32::MAX,
        })
    }
}

/// Even a one-player mission uses both slot words. A zero slot reads the
/// corresponding low keys instead of skipping that distance calculation.
fn nearest(r: Records<'_>, actor: u32) -> u32 {
    use crate::actors::fields::MODEL;
    let center = vector(r, actor + MODEL + CENTER);
    let radius = r.u32(actor + MODEL + VOLUME_RADIUS) as i32;
    let mut best = i32::MAX;
    for slot in 0..2 {
        let model = r.player_key(slot) + MODEL;
        let other = vector(r, model + CENTER);
        let separation = distance3(from_fn(|i| center[i].wrapping_sub(other[i])));
        let gap = separation
            .wrapping_sub(radius)
            .wrapping_sub(r.u32(model + VOLUME_RADIUS) as i32);
        best = best.min(gap);
    }
    best.max(0) as u32
}

fn attribute(r: Records<'_>, key: u32, field: u32) -> u32 {
    match field {
        0 => i32::from(r.u16(key + 28) as i16) as u32,
        1..=3 => r.u32(key + 80 + 4 * (field - 1)),
        4 => r.u32(key + 132),
        5 => nearest(r, key),
        7 => r.u8(key + 23).into(),
        8 => r.u8(key + 24).into(),
        _ => 0,
    }
}

#[cfg(test)]
mod tests {
    use super::super::Method;
    use super::{Action, attribute};
    use crate::records::fixture;

    #[test]
    fn full_word_selectors_and_signed_health() {
        fixture(0x10000, 256, |r| {
            let actor = 0x10000;
            r.set_u16(actor + 28, (-234i16) as u16);
            let invoke = |code: u32, argument| Method::from(code).common(r, actor, argument);
            assert_eq!(invoke(0x1000a, 0), Action::Return(u32::MAX));
            assert_eq!(invoke(10, 0), Action::Return(1));
            assert_eq!(invoke(12, 0), Action::Return(-234i32 as u32));
            assert_eq!(invoke(12, 0x10000), Action::Return(0));
            assert_eq!(invoke(3, 0), Action::Draw);
            r.set_u8(actor + 36, 32);
            assert_eq!(invoke(3, 0), Action::Return(0));
            for method in [9, 11, 14] {
                assert_eq!(invoke(method, 0), Action::Receive);
            }
        });
    }

    #[test]
    fn both_slot_words_count_even_when_the_second_is_zero() {
        fixture(0, 0x512000, |r| {
            let actor = 0x10000;
            r.set_player(0, 0x20000);
            r.set_u32(actor + 92, 100);
            r.set_u32(actor + 104, 7);
            r.set_u32(0x20000 + 92, 600);
            r.set_u32(92, 12);
            r.set_u32(104, 6);
            assert_eq!(attribute(r, actor, 5), 75);
            r.set_u32(0x20000 + 92, 96);
            assert_eq!(attribute(r, actor, 5), 0);
        });
    }
}

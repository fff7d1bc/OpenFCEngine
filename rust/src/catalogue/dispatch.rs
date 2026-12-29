//! Control descriptors change the phase before the next queued item
//! can be relocated. Cnon deliberately leaves its allocation untouched.
use super::{chunks, descriptors};
use crate::mission::phase;
use crate::records::Records;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Destination {
    Actor,
    Audio,
    Bitmap,
    Effects,
    Font,
    Graph,
    Grid,
    Keep,
    Model,
    Pyramid,
    References,
    Release,
    Rules,
    Section,
    Sequence,
    Speech,
    Template,
}

pub fn route(r: Records<'_>, item: u32) -> Destination {
    use Destination::*;
    match &r.u32(item + descriptors::TAG).to_be_bytes() {
        b"Cnon" => Keep,
        b"Cctr" => {
            match r.u32(item + descriptors::ID) {
                0 => r.set_u32(phase::PHASE, phase::LOADING),
                1 => r.set_u32(phase::PHASE, phase::PLAY),
                _ => {}
            }
            Release
        }
        b"Cact" => Actor,
        b"Cbmp" => Bitmap,
        b"Cdcs" => Sequence,
        b"Cfnt" => Font,
        b"Cfun" => Rules,
        b"Cnet" => Graph,
        b"Cobj" => Model,
        b"Cptc" => Grid,
        b"Cpyr" => Pyramid,
        b"Csac" => Template,
        b"Csfx" => Effects,
        b"Catl" | b"Ctil" => Section,
        b"RPNS" => References,
        b"Cshd" | b"Cwav" => Audio,
        b"Ctos" => Speech,
        _ => Release,
    }
}

pub fn speech(r: Records<'_>, item: u32) -> u32 {
    descriptors::add(r, item);
    chunks::body(
        r,
        r.u32(item),
        r.u32(item + 32),
        u32::from_be_bytes(*b"tTOS"),
        r.u32(item + descriptors::ID),
    )
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;

    #[test]
    fn every_control_releases_its_own_descriptor_but_only_play_holds_the_tail() {
        fixture(0x510000, 0x10000, |r| {
            let item = 0x510000;
            let next = item + 64;
            for (id, phase) in [(0, 2), (1, 4), (2, 3), (u32::MAX, 3)] {
                let mut queue = crate::catalogue::queue::Queue::empty();
                r.set_u32(phase::PHASE, 3);
                r.set_u32(item + descriptors::TAG, u32::from_be_bytes(*b"Cctr"));
                r.set_u32(item + descriptors::ID, id);
                queue.append(r, item);
                queue.append(r, next);
                assert_eq!(queue.take(r), Some(item));
                assert_eq!(route(r, item), Destination::Release);
                assert_eq!(r.u32(phase::PHASE), phase);
                assert_eq!(queue.take(r), (phase != 4).then_some(next));
            }
        });
    }

    #[test]
    fn speech_publishes_the_descriptor_even_when_the_index_is_malformed() {
        fixture(0x4a0000, 0x10000, |r| {
            let item = 0x4a8000;
            let index = item + 48;
            r.set_u32(item, index);
            r.set_u32(item + descriptors::ID, 9);
            r.set_u32(item + 32, 20);
            r.set_u32(index, 0x74544f53);
            r.set_u32(index + 4, 20);
            r.set_u32(index + 8, 9);
            assert_eq!(speech(r, item), index + 12);
            let broken = item + 128;
            r.set_u32(broken, index);
            r.set_u32(broken + descriptors::ID, 9);
            r.set_u32(broken + 32, 19);
            assert_eq!(speech(r, broken), 0);
            assert_eq!(r.u32(item + descriptors::NEXT), broken);
            assert_eq!(r.u32(broken + descriptors::PREVIOUS), item);
        })
    }

    #[test]
    fn pairs_share_one_handler_and_unknown_records_are_released() {
        use Destination::*;
        fixture(0x510000, 0x10000, |r| {
            let item = 0x510000;
            for (tag, expected) in [
                (0x4361746c, Section),
                (0x4374696c, Section),
                (0x43736864, Audio),
                (0x43776176, Audio),
                (0x436e6f6e, Keep),
                (0x52504e53, References),
                (0, Release),
            ] {
                r.set_u32(item + descriptors::TAG, tag);
                assert_eq!(route(r, item), expected);
            }
        });
    }
}

//! A fatal hit publishes at most one death effect, even when the effect
//! itself delivers a second fatal hit before returning.
use super::Actor;
use crate::{actors::class, records::Records};

#[derive(Debug, PartialEq, Eq)]
pub struct Death {
    // A tagged id of zero is a lookup. An absent key is no lookup at all.
    pub source: Option<u32>,
}
impl Actor {
    pub fn begin_death(self, r: Records<'_>) -> Option<Death> {
        const GUARDED: u32 = 0x0100_0000;
        let flags = self.flags(r);
        if flags & GUARDED != 0 {
            return None;
        }
        let source = self.killer_id(r);
        self.set_flags(r, flags | GUARDED | 0x10);
        Some(Death { source })
    }

    pub fn death_placement(self, r: Records<'_>) -> Option<[u32; 19]> {
        if self.class(r) != class::SHOT {
            return None;
        }
        let mut placement = [0; 19];
        let key = self.key();
        // Existing impact packets carry a three-word direction, contact
        // damage and a placement selector in byte 73.
        for (i, word) in placement[1..4].iter_mut().enumerate() {
            *word = r.u32(key + 120 + 4 * i as u32);
        }
        placement[16] = r.u16(key + 26).into();
        placement[18] = 2 << 8;
        Some(placement)
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    #[test]
    fn initialized_guards_skip_even_when_the_extra_bit_is_clear() {
        fixture(0x410000, 1024, |r| {
            let actor = Actor::at(0x410010).unwrap();
            for high in 0..=255 {
                for low in [0, 0x10, 0x80, 0x90, 0xffffff] {
                    let flags = high << 24 | low;
                    actor.set_flags(r, flags);
                    assert_eq!(actor.begin_death(r).is_some(), high & 1 == 0);
                    let after = if high & 1 == 0 {
                        flags | 0x0100_0010
                    } else {
                        flags
                    };
                    assert_eq!(actor.flags(r), after);
                    assert_eq!(actor.begin_death(r), None);
                    assert_eq!(actor.flags(r), after);
                }
            }
        });
    }

    #[test]
    fn damage_tags_request_a_lookup_even_if_the_identity_is_zero() {
        fixture(0x410000, 1024, |r| {
            let actor = Actor::at(0x410020).unwrap();
            for tag in 0..4 {
                for id in [0, 1, 0x10000, 0x20000000, 0x3fff_ffff] {
                    actor.set_flags(r, 0);
                    r.set_u32(actor.key() + 140, tag << 30 | id);
                    let death = actor.begin_death(r).unwrap();
                    assert_eq!(death.source, (tag != 0 || id != 0).then_some(id));
                }
            }
            assert!(actor.death_placement(r).is_none());
        });
    }
}

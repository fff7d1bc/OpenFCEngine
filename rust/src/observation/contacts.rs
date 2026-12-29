//! A region hit is only a candidate until its program actually runs.
//! Pads report contact, request and insertion independently. None of these
//! observations is proof that the purchase succeeded.
#![forbid(unsafe_code)]
use crate::actors::fields;
use crate::{actors::Actor, records::Records, regions};

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Candidate {
    pub region: u32,
    pub script: u32,
    pub actor: Actor,
}

#[derive(Default)]
pub struct Contacts {
    candidate: Option<Candidate>,
    marker: Option<u32>,
}

impl Contacts {
    pub const NEW: Self = Self {
        candidate: None,
        marker: None,
    };

    pub fn encounter(&mut self, r: Records<'_>, region: u32, actor: Actor) {
        let script = r.u32(region + regions::SCRIPT);
        self.candidate = (script != 0).then_some(Candidate {
            region,
            script,
            actor,
        });
    }

    pub fn watching(&self, script: u32) -> bool {
        self.candidate.is_some_and(|c| c.script == script)
    }

    pub fn confirm(&mut self, script: u32) -> Option<Candidate> {
        if self.watching(script) {
            self.candidate.take()
        } else {
            None
        }
    }

    /// The original trace shares one last value across marker actors.
    pub fn marker(&mut self, flags: u32, occupied: bool) -> bool {
        occupied | (self.marker.replace(flags) != Some(flags))
    }
}

pub fn number(r: Records<'_>, a: Actor) -> u16 {
    a.number(r) & 32767
}

pub fn pad(r: Records<'_>, player: u32, device: u32, entrant: u32) -> Option<(u16, u16)> {
    let actor = Actor::at(entrant)?;
    let handle = Actor::at(device)?;
    (entrant == player
        && handle.class(r) == 14
        && r.u8(device + 160) & 2 != 0
        && r.u32(device + 148) != 0)
        .then(|| (number(r, handle), number(r, actor)))
}

/// Multiple live copies of the signal mean multiple queue insertions.
/// The first zero opcode terminates the queue, regardless of its argument.
pub fn insertions(r: Records<'_>, actor: Actor) -> usize {
    (0..4)
        .map(|i| r.u16(actor.key() + fields::INBOX + 2 * i))
        .take_while(|&pair| pair as u8 != 0)
        .filter(|&pair| pair == 0x017a)
        .count()
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    #[test]
    fn only_a_matching_script_consumes_the_latest_candidate() {
        fixture(0x10000, 65536, |r| {
            let actor = Actor::at(0x10200).unwrap();
            let mut observer = Contacts::NEW;
            r.set_u32(0x10018, 44);
            r.set_u32(0x10118, 72);
            observer.encounter(r, 0x10000, actor);
            observer.encounter(r, 0x10100, actor);
            assert_eq!(observer.confirm(44), None);
            assert_eq!(
                observer.confirm(72),
                Some(Candidate {
                    region: 0x10100,
                    script: 72,
                    actor
                })
            );
            assert_eq!(observer.confirm(72), None);
            observer.encounter(r, 0x10000, actor);
            observer.encounter(r, 0x10400, actor);
            assert_eq!(observer.confirm(44), None);
            assert_eq!(observer.confirm(0), None);
        });
    }

    #[test]
    fn pad_contact_requires_a_player_and_an_enabled_script() {
        fixture(0x10000, 65536, |r| {
            let (p, d) = (0x10100, 0x10200);
            r.set_u16(p + 20, 0x8001);
            r.set_u16(d + 20, 2);
            r.set_u8(d + 22, 14);
            r.set_u8(d + 160, 2);
            assert_eq!(pad(r, p, d, p), None);
            r.set_u32(d + 148, 1);
            assert_eq!(pad(r, p, d, p), Some((2, 1)));
            assert_eq!(pad(r, p, d, d), None);
            assert_eq!(pad(r, 0, d, p), None);
            r.set_u8(d + 160, 1);
            assert_eq!(pad(r, p, d, p), None);
        });
    }

    #[test]
    fn insertion_counts_end_at_the_first_unused_op_code() {
        fixture(0x10000, 65536, |r| {
            let actor = Actor::at(0x10000).unwrap();
            for (i, pair) in [0x17a, 0x17a, 0xff00, 0x17a].into_iter().enumerate() {
                r.set_u16(0x1000c + i as u32 * 2, pair);
            }
            assert_eq!(insertions(r, actor), 2);
            r.set_u16(0x10010, 0x27a);
            assert_eq!(insertions(r, actor), 3);
        });
    }

    #[test]
    fn pending_marker_commands_trigger_a_sample_even_when_flags_repeat() {
        let mut c = Contacts::NEW;
        assert!(c.marker(3, false));
        assert!(!c.marker(3, false));
        assert!(c.marker(4, true));
        assert!(!c.marker(4, false));
        assert!(c.marker(4, true));
    }
}

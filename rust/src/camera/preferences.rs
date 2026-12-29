//! Keep the local pair intact under a recording or a temporary match.
//! A manual change can still affect a respawn in the same visit.
use super::Options;

#[derive(Clone, Copy)]
pub(crate) struct Preferences {
    live: [Options; 2],
    visit: Option<[Options; 2]>,
    edits: bool,
}

impl Preferences {
    pub const NEW: Self = Self {
        live: [Options::ORIGINAL; 2],
        visit: None,
        edits: false,
    };

    pub fn pair(&self) -> [Options; 2] {
        self.visit.unwrap_or(self.live)
    }

    pub fn get(&self, player: u32) -> Options {
        self.pair()
            .get(player as usize)
            .copied()
            .unwrap_or(Options::ORIGINAL)
    }

    pub fn profile(&self, player: u32) -> Options {
        self.live
            .get(player as usize)
            .copied()
            .unwrap_or(Options::ORIGINAL)
    }

    pub fn set(&mut self, player: u32, choice: Options) {
        if self.temporary() || !choice.valid() {
            return;
        }
        if let Some(slot) = self.live.get_mut(player as usize) {
            self.edits |= *slot != choice;
            *slot = choice;
        }
    }

    pub fn watch(&mut self, pair: [Options; 2]) {
        self.visit = Some(pair);
        self.edits = false;
    }

    /// A replay header can arrive before the first archive open. A linked
    /// header or a recorded resume can replace both slots later.
    pub fn start_match(&mut self, pair: Option<[Options; 2]>) {
        if self.visit.is_none() {
            let pair = pair.unwrap_or(self.live);
            self.visit = Some(pair.map(|c| if c.valid() { c } else { Options::ORIGINAL }));
            self.edits = false;
        }
    }

    pub fn temporary(&self) -> bool {
        self.visit.is_some()
    }

    pub fn finish_visit(&mut self) -> bool {
        self.visit.take().is_some()
    }

    pub fn remember(&mut self, player: u8, mode: u8) {
        if mode >= Options::COUNT {
            return;
        }
        let active = self.visit.as_mut().unwrap_or(&mut self.live);
        if let Some(slot) = active.get_mut(player as usize)
            && slot.start == Options::REMEMBER
        {
            slot.last = mode;
        }
    }

    /// Manual camera changes are already present in the action stream.
    /// A resume row only needs an extension after editing the preferences.
    pub fn take_edits(&mut self) -> bool {
        core::mem::take(&mut self.edits)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    const REMEMBER: Options = Options {
        start: Options::REMEMBER,
        ..Options::ORIGINAL
    };
    #[test]
    fn only_a_saved_edit_extends_resume() {
        let mut p = Preferences::NEW;
        p.set(1, REMEMBER);
        assert!(p.take_edits());
        p.remember(1, 3);
        assert_eq!(p.get(1).last, 3);
        assert!(!p.take_edits());
        p.set(1, p.get(1));
        p.set(2, REMEMBER);
        p.set(
            1,
            Options {
                cycle: 0,
                ..REMEMBER
            },
        );
        p.remember(1, 7);
        p.remember(0, 4);
        assert_eq!(
            p.pair(),
            [
                Options::ORIGINAL,
                Options {
                    last: 3,
                    ..REMEMBER
                }
            ]
        );
        assert!(!p.take_edits());
    }
    #[test]
    fn remembered_replay_views_stay_in_the_viewer() {
        let mut p = Preferences::NEW;
        p.set(0, REMEMBER);
        p.remember(0, 2);
        p.watch([REMEMBER, REMEMBER]);
        assert_eq!(p.get(0).last, 0);
        p.remember(0, 4);
        p.set(1, Options::ORIGINAL);
        assert_eq!(p.get(0).last, 4);
        assert_eq!(p.get(1), REMEMBER);
        assert_eq!(p.live[0].last, 2);
        assert!(!p.take_edits());
        p.watch([Options::ORIGINAL; 2]);
        assert_eq!(p.get(0), Options::ORIGINAL);
    }

    #[test]
    fn a_temporary_match_cannot_edit_the_profile_or_override_a_linked_header() {
        let mut p = Preferences::NEW;
        p.set(0, REMEMBER);
        p.remember(0, 3);
        let saved = p.pair();
        let guest = Options {
            mission: 0,
            cycle: 0x14,
            last: 2,
            ..REMEMBER
        };
        p.start_match(Some([guest, REMEMBER]));
        assert_eq!(p.get(0), guest);
        p.remember(0, 4);
        p.remember(1, 6);
        p.set(0, Options::ORIGINAL);
        assert_eq!([p.get(0).last, p.get(1).last], [4, 6]);
        assert_eq!([p.profile(0), p.profile(1)], saved);
        assert!(!p.take_edits());
        assert!(p.finish_visit());
        assert_eq!(p.pair(), saved);
        p.start_match(None);
        assert_eq!(p.pair(), saved);
        p.remember(0, 1);
        assert!(p.finish_visit());
        // A linked transition installs the next header before opening
        // its archive. Even a recorded reset must win over the request.
        p.watch([REMEMBER, guest]);
        p.start_match(Some([guest, REMEMBER]));
        assert_eq!(p.pair(), [REMEMBER, guest]);
        p.watch([Options::ORIGINAL; 2]);
        assert_eq!(p.pair(), [Options::ORIGINAL; 2]);
        assert!(p.finish_visit());
        assert_eq!(p.pair(), saved);
        assert!(!p.finish_visit());
        p.start_match(Some([guest, Options::default()]));
        assert_eq!(p.pair(), [guest, Options::ORIGINAL]);
    }
}

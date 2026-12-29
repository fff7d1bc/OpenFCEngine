//! The two players can choose different cycles and different starting
//! views. A viewer gets its own pair. Remember Last during playback must
//! never be written back to the local profile.
use super::Options;

#[derive(Clone, Copy)]
pub(crate) struct Preferences {
    live: [Options; 2],
    recorded: Option<[Options; 2]>,
    edits: bool,
}

impl Preferences {
    pub const NEW: Self = Self {
        live: [Options::ORIGINAL; 2],
        recorded: None,
        edits: false,
    };

    pub fn pair(&self) -> [Options; 2] {
        self.recorded.unwrap_or(self.live)
    }

    pub fn get(&self, player: u32) -> Options {
        self.pair()
            .get(player as usize)
            .copied()
            .unwrap_or(Options::ORIGINAL)
    }

    pub fn set(&mut self, player: u32, choice: Options) {
        if self.recorded.is_some() || !choice.valid() {
            return;
        }
        if let Some(slot) = self.live.get_mut(player as usize) {
            self.edits |= *slot != choice;
            *slot = choice;
        }
    }

    pub fn watch(&mut self, pair: [Options; 2]) {
        self.recorded = Some(pair);
        self.edits = false;
    }

    pub fn remember(&mut self, player: u8, mode: u8) {
        if mode >= Options::COUNT {
            return;
        }
        let active = self.recorded.as_mut().unwrap_or(&mut self.live);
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
}

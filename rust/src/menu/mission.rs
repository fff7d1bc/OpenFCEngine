//! Launch, retry and completion share the live mission with both profiles.
//! A movie can change the selected slot, phase or display before returning.
use super::*;

const LAX: u32 = 0x499abc;
const LAX_CARD: u32 = 0x488c50;
const LAX_ARCHIVE: u32 = 0x488c5c;
const STATUS: u32 = 16;
const SUCCESS: u32 = 0;
const RETRY: u32 = 2;
const COMPLETED: i8 = LAST_DIFFICULTY + 1;

pub trait Briefing: Front {
    fn start_ok(&self, r: Records<'_>, continuation: bool) -> bool;
    fn path(&self, r: Records<'_>, name: u32) -> u32;
    fn load_card(&self, r: Records<'_>, name: u32) -> u32;
    fn show_card(&self, r: Records<'_>);
    fn setup(&self, r: Records<'_>, size: [u32; 2]);
    fn status(&self, r: Records<'_>) -> bool;
    fn exit(&self, r: Records<'_>);
}

fn size(r: Records<'_>) -> [u32; 2] {
    [r.u32(display::WIDTH), r.u32(display::HEIGHT)]
}

fn campaign_unlock(selected: i8, unlocked: i8) -> Option<(u8, Option<u8>)> {
    let count = count(true) as i8;
    if selected < unlocked || unlocked == count {
        None
    } else if unlocked >= count - 1 {
        Some((count as u8, None))
    } else {
        Some((
            (unlocked as u8).wrapping_add(1),
            Some((selected as u8).wrapping_add(1)),
        ))
    }
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
enum Step {
    Keep,
    Next,
    Finale,
}

fn assault_unlock(selected: i8, rank: i8) -> Step {
    // A completed map can replay its finale even from a lower selection.
    if selected < rank && rank != COMPLETED {
        Step::Keep
    } else if rank >= LAST_DIFFICULTY {
        Step::Finale
    } else {
        Step::Next
    }
}

impl<H: Briefing> Menu<'_, H> {
    pub fn resize(&self) {
        if size(self.r) != [640, 480] {
            self.host.setup(self.r, [640, 480]);
        }
    }

    fn loading_card(&self, mission: Option<u32>) {
        // LAX stage two is the sole card loaded before the display change.
        let name = if let Some(row) = mission {
            self.resize();
            self.r.u32(row + 16)
        } else {
            LAX_CARD
        };
        self.r
            .set_u32(crate::mainmenu::CARD, self.host.load_card(self.r, name));
        if mission.is_none() {
            self.resize();
        }
        self.host.show_card(self.r);
    }

    fn mission_path(&self, source: u32) {
        if source == 0 {
            self.r.set_u8(layout::PATH, 0);
            return;
        }
        let length = (0..self.r.remaining(source))
            .find(|&i| self.r.u8(source + i) == 0)
            .expect("unterminated mission path");
        self.r.copy(source, layout::PATH, length as usize + 1);
    }

    fn publish_players(&self) {
        let r = self.r;
        let players = r.u32(PLAYER_COUNT);
        r.set_u32(self.session() + VISIT_PLAYERS, players);
        r.set_u8(PLAYERS, players as u8);
        if r.u8(MODE) == 1 && players == 2 {
            let common = (r.u8(OPTIONS) as i8).max(r.u8(OPTIONS + 1) as i8);
            r.set_u8(OPTIONS + 1, common as u8);
            r.set_u8(OPTIONS, common as u8);
        }
        for (i, option) in VISIT_OPTIONS.into_iter().enumerate() {
            r.set_u32(
                self.session() + option,
                r.u8(OPTIONS + i as u32) as i8 as u32,
            );
        }
        if !self.campaign() && players == 1 {
            r.set_u32(
                self.session() + VISIT_LEVEL,
                r.u8(SELECTED.wrapping_add(self.assault_slot())) as i8 as u32,
            );
        }
    }

    fn launch(&self) {
        let mission = self.map(self.campaign());
        self.r.set_u8(RUNNING, 1);
        let path = self.host.path(self.r, self.r.u32(mission + 4));
        self.r.set_u8(LAX, 0);
        self.mission_path(path);
        if path != 0 {
            self.loading_card(Some(mission));
        }
        for player in 0..2 {
            self.commit_gear(player);
        }
        for player in 0..2 {
            self.read_difficulty(player);
        }
        self.publish_players();
    }

    pub fn action(&self, elapsed: u32) -> u32 {
        if self.r.u8(MENU_ACTIVE) == 0 {
            return self.r.u32(ACTION);
        }
        if self.r.u32(PHASE) == phase::LEAVE {
            return phase::LEAVE;
        }
        assert!(
            (self.r.u32(ROLE) as i32) < 0,
            "Unsupported network role in local menu"
        );
        self.tick(elapsed);
        let mut action = self.r.u32(ACTION);
        if action == phase::PLAY && !self.host.start_ok(self.r, false) {
            action = 0;
        }
        self.r.set_u32(ACTION, 0);
        if action == phase::PLAY {
            self.launch();
        }
        action
    }

    fn campaign_result(&self) -> bool {
        let r = self.r;
        if r.u32(self.session() + STATUS) == SUCCESS {
            if r.u8(MODE) == 1 && r.u8(slot(true)) == 6 && r.u8(LAX) == 0 {
                let path = if self.host.start_ok(self.r, true) {
                    self.host.path(self.r, LAX_ARCHIVE)
                } else {
                    0
                };
                self.mission_path(path);
                if path != 0 {
                    self.loading_card(None);
                }
                r.set_u8(LAX, 1);
                if r.u8(layout::PATH) == 0 {
                    return true;
                }
                if self.host.status(r) {
                    self.host.exit(r);
                }
                return false;
            }
            r.set_u8(LAX, 0);
            self.host.open(r, Request::Outro(self.map(true)));
            if let Some((unlocked, next)) =
                campaign_unlock(r.u8(slot(true)) as i8, r.u8(UNLOCKED) as i8)
            {
                r.set_u8(UNLOCKED, unlocked);
                if let Some(next) = next {
                    r.set_u8(slot(true), next);
                    self.highlight(true, next.into());
                }
            }
        }
        r.u32(self.session() + STATUS) != RETRY
    }

    fn finale(&self, finished: bool) -> bool {
        let r = self.r;
        let original = size(r);
        let mission = self.map(false);
        r.set_u8(RANK.wrapping_add(self.assault_slot()), COMPLETED as u8);
        r.set_u8(COMPLETE, 1);
        // Only the first five ranks participate, never the bonus map.
        if (0..5).any(|i| r.u8(RANK + i) as i8 <= LAST_DIFFICULTY) {
            r.set_u8(COMPLETE, 0);
        }
        if r.u32(render::RENDERER) as i32 > 0 {
            self.host.status(r);
        }
        self.resize();
        self.host.open(r, Request::Outro(mission));
        if r.u32(PHASE) == phase::RELOAD && u32::from(r.u8(slot(false))) == count(false) - 1 {
            r.set_u32(PHASE, phase::RESULT);
            return true;
        }
        if !finished {
            if original != [640, 480] {
                self.host.setup(r, original);
            }
            if r.u32(render::RENDERER) as i32 > 0 {
                self.host.status(r);
            }
        }
        false
    }

    fn assault_result(&self) -> bool {
        let r = self.r;
        let finished = r.u32(PHASE) != phase::RELOAD && r.u32(self.session() + STATUS) != RETRY;
        r.set_u32(ROLE, u32::MAX);
        let index = self.assault_slot();
        let selection = SELECTED.wrapping_add(index);
        let selected = r.u8(selection) as i8;
        let live = r.u32(self.session() + VISIT_LEVEL);
        if selected as u32 == live.wrapping_sub(1) && r.u32(PLAYER_COUNT) == 1 {
            let rank = RANK.wrapping_add(index);
            match assault_unlock(selected, r.u8(rank) as i8) {
                Step::Keep => {}
                Step::Finale => {
                    if self.finale(finished) {
                        return true;
                    }
                }
                Step::Next => {
                    r.set_u8(selection, (selected as u8).wrapping_add(1));
                    r.set_u8(rank, r.u8(rank).wrapping_add(1));
                    r.set_u32(self.session() + VISIT_LEVEL, r.u8(selection) as i8 as u32);
                }
            }
        }
        if r.u32(PHASE) == phase::RELOAD {
            self.loading_card(Some(self.map(self.campaign())));
        }
        finished
    }

    pub fn result(&self) -> bool {
        if self.campaign() {
            self.campaign_result()
        } else {
            self.assault_result()
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn all_signed_progress_boundaries() {
        for selected in i8::MIN..=i8::MAX {
            for high in i8::MIN..=i8::MAX {
                let next = campaign_unlock(selected, high);
                if high == 8 || selected < high {
                    assert_eq!(next, None);
                } else if high < 7 {
                    assert_eq!(
                        next,
                        Some((
                            high.wrapping_add(1) as u8,
                            Some(selected.wrapping_add(1) as u8)
                        ))
                    );
                } else {
                    assert_eq!(next, Some((8, None)));
                }
                let step = if high == 10 {
                    Step::Finale
                } else if high > selected {
                    Step::Keep
                } else if high < 9 {
                    Step::Next
                } else {
                    Step::Finale
                };
                assert_eq!(assault_unlock(selected, high), step);
            }
        }
    }
}

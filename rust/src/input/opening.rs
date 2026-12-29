//! A held opening key must not also dismiss a movie or choose a menu
//! item. A movie can consume the release itself. Therefore a fresh press
//! after the image always belongs to the new screen.
use super::device::Event;

const BUTTONS: usize = 4 + 256;

pub struct Opening {
    active: bool,
    pressed: bool,
    held: [bool; BUTTONS],
    count: usize,
}

#[derive(Default, Debug, Eq, PartialEq)]
pub struct Reply {
    pub consume: bool,
    pub detach: bool,
}

impl Opening {
    pub const fn idle() -> Self {
        Self {
            active: false,
            pressed: false,
            held: [false; BUTTONS],
            count: 0,
        }
    }
    pub fn begin(&mut self) {
        *self = Self {
            active: true,
            ..Self::idle()
        };
    }
    pub fn pressed(&self) -> bool {
        self.pressed
    }
    /// Return whether the filter can detach immediately.
    pub fn end(&mut self) -> bool {
        self.active = false;
        self.count == 0
    }
    pub fn filter(&mut self, event: Event, closing: bool) -> Reply {
        match event {
            Event::Key {
                scan,
                modifiers,
                down,
                repeat,
            } => match scan.opening_key() {
                Some(id) => self.edge(id, down, repeat, modifiers.modified(), closing),
                None => Reply::default(),
            },
            Event::Button { button, down } if (1..=255).contains(&button) => {
                self.edge(button + 4, down, false, false, closing)
            }
            _ => Reply::default(),
        }
    }
    fn edge(&mut self, id: u32, down: bool, repeat: bool, modified: bool, closing: bool) -> Reply {
        let mut reply = Reply::default();
        let id = id as usize;
        if id == 0 || id >= BUTTONS {
            return reply;
        }
        if self.held[id] {
            reply.consume = repeat || !down;
            if repeat {
                return reply;
            }
            self.held[id] = false;
            self.count -= 1;
            reply.detach = self.count == 0 && !self.active;
        }
        if self.active && down && !repeat && !modified && !closing {
            self.held[id] = true;
            self.count += 1;
            self.pressed = true;
            reply.consume = true;
        }
        reply
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn plain_enter_and_keypad_enter_have_independent_releases() {
        use crate::input::scan::{Modifiers, Scan};
        let key = |scan, down, mods| Event::Key {
            scan,
            down,
            repeat: false,
            modifiers: Modifiers(mods),
        };
        let mut image = Opening::idle();
        image.begin();
        for scan in [Scan::RETURN, Scan::KEYPAD_ENTER, Scan::ESCAPE, Scan::SPACE] {
            for mods in [0x40, 0x100, 0x400] {
                assert!(!image.filter(key(scan, true, mods), false).consume);
            }
            assert!(image.filter(key(scan, true, 0), false).consume);
        }
        assert!(!image.filter(key(Scan::F11, true, 0), false).consume);
        assert!(
            image
                .filter(
                    Event::Button {
                        button: 255,
                        down: true
                    },
                    false
                )
                .consume
        );
        assert!(
            !image
                .filter(
                    Event::Button {
                        button: 0,
                        down: true
                    },
                    false
                )
                .consume
        );
        assert!(!image.end());
        for scan in [Scan::RETURN, Scan::ESCAPE, Scan::SPACE, Scan::KEYPAD_ENTER] {
            assert_eq!(
                image.filter(key(scan, false, 0), false),
                Reply {
                    consume: true,
                    detach: false
                }
            );
        }
        assert_eq!(
            image.filter(
                Event::Button {
                    button: 255,
                    down: false
                },
                false
            ),
            Reply {
                consume: true,
                detach: true
            }
        );
    }
    #[test]
    fn only_a_new_press_dismisses_and_detach_waits_for_each_held_control() {
        let mut image = Opening::idle();
        assert!(!image.edge(1, true, false, false, false).consume);
        image.begin();
        for (id, repeat, modified, closing) in [
            (0, false, false, false),
            (260, false, false, false),
            (1, true, false, false),
            (2, false, true, false),
            (3, false, false, true),
        ] {
            assert_eq!(
                image.edge(id, true, repeat, modified, closing),
                Reply::default()
            );
        }
        assert!(!image.pressed());
        for id in [1, 259] {
            assert!(image.edge(id, true, false, false, false).consume);
        }
        assert!(image.pressed());
        assert!(!image.end());
        assert!(image.edge(1, true, true, false, false).consume);
        assert_eq!(
            image.edge(259, false, false, false, false),
            Reply {
                consume: true,
                detach: false
            }
        );
        assert_eq!(
            image.edge(1, true, false, false, false),
            Reply {
                consume: false,
                detach: true
            }
        );
        image.begin();
        assert!(!image.pressed());
        assert!(image.end());
    }
}

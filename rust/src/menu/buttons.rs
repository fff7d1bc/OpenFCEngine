//! A click can open another page. Finish the current panel before reading
//! the next pointer, and keep visiting buttons after the first handled hit.
use super::*;

const X: u32 = 0x499a90;
const Y: u32 = 0x499a94;
const HELD: u32 = 0x499a98;
const PREVIOUS: u32 = 16;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct Button {
    flags: u32,
    choice: i16,
    activate: bool,
}
impl Button {
    fn update(mut self, kind: u32, count: i16, over: bool, down: bool) -> Self {
        if kind <= 3 {
            if over {
                self.flags |= HOVER;
            } else {
                self.flags &= !(HOVER | DOWN);
            }
        }
        if !over {
            return self;
        }
        let held = self.flags & DOWN != 0;
        match (kind, down) {
            (0 | 3, false) => {
                self.activate = kind == 0 && held;
                self.flags &= !DOWN;
            }
            (0, true) => self.flags |= DOWN,
            (1 | 4, true) => {
                self.flags |= DOWN;
                self.activate = true;
            }
            (3, true) if !held => {
                // Button selectors test both signed bounds after increment.
                let next = self.choice.wrapping_add(1);
                self.choice = if next < 0 {
                    count.wrapping_sub(1)
                } else if next < count {
                    next
                } else {
                    0
                };
                self.flags |= DOWN;
                self.activate = true;
            }
            _ => {}
        }
        self
    }
}

fn inside(cursor: u32, origin: u32, size: u32) -> bool {
    (origin as i32..origin.wrapping_add(size) as i32).contains(&(cursor as i32))
}

impl<H: Front> Menu<'_, H> {
    fn update(&self, panel: u32, button: u32) -> bool {
        let r = self.r;
        let flags = r.u32(button + STATE);
        if flags & (DISABLED | INVISIBLE) != 0 || self.host.blocked(button) {
            return false;
        }
        let Some([width, height]) = self.button_size(button) else {
            return false;
        };
        let over = inside(r.u32(X), r.u32(button + 8), width)
            && inside(r.u32(Y), r.u32(button + 12), height);
        let down = r.u8(HELD) & 1 != 0;
        let row = button + BUTTON_ROW;
        let state = Button {
            flags,
            choice: self.choice(row),
            activate: false,
        }
        .update(r.u32(button + 4), r.u16(row + COUNT) as i16, over, down);
        r.set_u16(row + CHOICE, state.choice as u16);
        if flags != state.flags {
            r.set_u32(button + STATE, state.flags);
            if r.u8(button + BACKING) != 0 {
                if r.u32(button + COMMAND) == super::command::MAP
                    && r.u8(MODE) == 1
                    && self.map_index(true, r.u32(button)) as i32 > r.u8(UNLOCKED) as i8 as i32
                {
                    self.host.sound(155);
                    r.set_u32(button + STATE, 0);
                    // The enclosing page also treats this press as unhandled.
                    return false;
                }
                self.clear_buttons(panel);
                r.set_u32(button + STATE, state.flags);
            }
            self.draw_button(panel, button);
        }
        if state.activate {
            self.host.sound(154);
            self.activate(r.u32(button + COMMAND), r.u32(button));
        }
        over && down
    }

    fn scan(&self) -> bool {
        let mut accepted = false;
        for i in 0..4 {
            let panel = self.r.u32(self.page() + 4 * i);
            if panel != 0 {
                for button in self.buttons(panel) {
                    accepted |= self.update(panel, button);
                }
            }
        }
        accepted
    }

    pub fn motion(&self, x: i32, y: i32) {
        let r = self.r;
        if r.u32(X) == x as u32 && r.u32(Y) == y as u32 {
            return;
        }
        r.set_u32(X - PREVIOUS, r.u32(X));
        r.set_u32(Y - PREVIOUS, r.u32(Y));
        r.set_u32(X, x as u32);
        r.set_u32(Y, y as u32);
        self.scan();
    }

    pub fn button(&self, changed: u32, down: bool) {
        let old = self.r.u32(HELD);
        let held = if down { old | changed } else { old & !changed };
        if held == old {
            return;
        }
        self.r.set_u32(HELD - PREVIOUS, old);
        self.r.set_u32(HELD, held);
        if !self.scan() && down {
            self.host.sound(155);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn release_press_and_repeat_behaviour() {
        let initial = Button {
            flags: 0,
            choice: 0,
            activate: false,
        };
        let held = initial.update(0, 3, true, true);
        assert_eq!(held.flags, DOWN | HOVER);
        assert!(!held.activate);
        assert!(held.update(0, 3, true, false).activate);
        assert_eq!(held.update(0, 3, false, true), initial);
        assert_eq!(initial.update(1, 3, true, true).flags, DOWN | HOVER);
        assert_eq!(initial.update(2, 3, true, true).flags, HOVER);
        assert_eq!(initial.update(4, 3, true, true).flags, DOWN);
        assert_eq!(initial.update(7, 3, true, true), initial);
        let next = initial.update(3, 3, true, true);
        assert_eq!(next.choice, 1);
        assert!(next.activate);
        assert!(
            !Button {
                activate: false,
                ..next
            }
            .update(3, 3, true, true)
            .activate
        );
        for (start, count, want) in [(2, 3, 0), (i16::MAX, 6, 5), (-2, 0, -1), (-1, 4, 0)] {
            assert_eq!(
                Button {
                    choice: start,
                    ..initial
                }
                .update(3, count, true, true)
                .choice,
                want
            );
        }
        assert!(inside(u32::MAX, u32::MAX - 1, 2));
        assert!(!inside(0, u32::MAX - 1, 2));
    }
}

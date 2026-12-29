//! Route a single window event after the opening screen has had its turn.
//! A filter may call a modal menu and change its own registration. Do not
//! hold any desktop state through it, and use its status after the call.
use super::scan::{Modifiers, Scan};

#[derive(Clone, Copy, Debug)]
pub enum Event {
    Quit,
    Window {
        redraw: bool,
    },
    Key {
        scan: Scan,
        modifiers: Modifiers,
        down: bool,
        repeat: bool,
    },
    Motion,
    Button {
        button: u32,
        down: bool,
    },
    Wheel {
        steps: i32,
        flipped: bool,
    },
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Command {
    Done,
    Exit,
    Toggle,
    NextScale,
    Invalidate,
    Wheel(i32),
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Filter {
    Absent,
    Consumed,
    Passed,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Pointer {
    Move,
    Press,
    Release,
    Other,
}

pub trait Target {
    fn request_close(&self) -> bool;
    fn filter(&self, key: u8) -> Filter;
    fn key(&self, key: u8, down: bool);
    fn position(&self, action: Pointer) -> (i32, i32, bool);
    fn pointer(&self, code: u32, x: i32, y: i32);
}

fn key(
    target: &impl Target,
    scan: Scan,
    modifiers: Modifiers,
    down: bool,
    repeat: bool,
) -> Command {
    let binding = scan.binding();
    let filter = target.filter(binding);
    if filter == Filter::Consumed {
        return Command::Done;
    }
    if down && modifiers.ctrl() && modifiers.gui() && scan.control_or_gui() {
        return Command::Done;
    }
    // With a session filter, an ordinary Return release still belongs to
    // its original hold even if Alt was added later. Keypad Enter never
    // triggers the display shortcut.
    let shortcut = scan == Scan::RETURN && modifiers.alt() && (down || filter == Filter::Absent);
    if shortcut || scan == Scan::F11 {
        if down && !repeat {
            return Command::Toggle;
        }
    } else if scan == Scan::F12 {
        if down && !repeat {
            return Command::NextScale;
        }
    } else if binding != 0 {
        target.key(binding, down);
    }
    Command::Done
}

fn button(target: &impl Target, button: u32, down: bool) {
    const LEFT: u32 = 1;
    const MIDDLE: u32 = 2;
    const RIGHT: u32 = 3;
    if button == LEFT && target.filter(0) == Filter::Consumed {
        return;
    }
    let action = match (button, down) {
        (LEFT, true) => Pointer::Press,
        (LEFT, false) => Pointer::Release,
        _ => Pointer::Other,
    };
    let (x, y, handled) = target.position(action);
    if !handled {
        // Extra buttons act like left clicks only after filtering.
        let press = match button {
            RIGHT => 0x204,
            MIDDLE => 0x207,
            _ => 0x201,
        };
        target.pointer(press + u32::from(!down), x, y);
    }
}

pub fn route(target: &impl Target, event: Event) -> Command {
    match event {
        Event::Quit => {
            if !target.request_close() {
                return Command::Exit;
            }
        }
        Event::Window { redraw } => {
            if target.filter(0) != Filter::Consumed && redraw {
                return Command::Invalidate;
            }
        }
        Event::Key {
            scan,
            modifiers,
            down,
            repeat,
        } => return key(target, scan, modifiers, down, repeat),
        Event::Motion => {
            // A menu can translate motion but never suppress its publication.
            let (x, y, _) = target.position(Pointer::Move);
            target.pointer(0x200, x, y);
        }
        Event::Button { button: id, down } => button(target, id, down),
        Event::Wheel { steps, flipped } => {
            if steps != 0 {
                return Command::Wheel(if flipped { steps.wrapping_neg() } else { steps });
            }
        }
    }
    Command::Done
}

#[cfg(test)]
mod tests;

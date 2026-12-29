//! A session may post a close before SDL is polled. Modal menus may
//! enqueue input during delivery, so pop one event and release the queue
//! before calling out. Only an empty queue after a pump ends a poll.
use super::desktop::Event;
use crate::records::Records;

pub const FOCUS: u32 = 0x4c9874;
pub(crate) const MENU_ACTIVE: u32 = 0x499a9c;
pub(crate) const DISPLAY: u32 = 0x48c890;

pub trait Events {
    fn session(&self);
    fn next(&self) -> Option<Event>;
    fn pump(&self);
    fn close(&self);
    fn motion(&self, x: i32, y: i32);
    fn button(&self, button: u32, down: bool);
    fn redraw(&self);
    fn exit(&self);
}

pub fn poll(r: Records<'_>, host: &impl Events) -> bool {
    host.session();
    let mut pumped = false;
    loop {
        match host.next() {
            None if pumped => return false,
            None => {
                host.pump();
                pumped = true;
                continue;
            }
            Some(Event::Close) => {
                host.close();
                r.set_u8(FOCUS, 0);
                return true;
            }
            Some(Event::Motion { x, y }) => {
                if r.u8(MENU_ACTIVE) != 0 {
                    host.motion(x, y);
                }
            }
            Some(Event::Button { button, down, .. }) => {
                if r.u8(MENU_ACTIVE) != 0 {
                    host.button(button, down);
                }
            }
            Some(Event::Redraw) => host.redraw(),
        }
        pumped = false;
    }
}

pub fn process(r: Records<'_>, host: &impl Events) {
    if poll(r, host) {
        host.exit();
    }
}

pub trait Splash: Events {
    fn draw(&self);
    fn ticks(&self) -> u64;
    fn begin(&self) -> bool;
    fn pressed(&self) -> bool;
    fn wait(&self);
    fn end(&self);
}

pub fn opening(r: Records<'_>, host: &impl Splash, duration_ms: u32) {
    let previous = r.u8(MENU_ACTIVE);
    r.set_u8(MENU_ACTIVE, 0);
    r.set_u32(DISPLAY, 0);
    host.draw();
    let start = host.ticks();
    // Discard launch input before arming the opening image. Time spent
    // draining it still counts against the requested duration.
    process(r, host);
    let active = host.begin();
    let remaining = || host.ticks().wrapping_sub(start) < u64::from(duration_ms);
    while remaining() {
        process(r, host);
        if active && host.pressed() {
            break;
        }
        if remaining() {
            host.wait();
        }
    }
    if active {
        host.end();
    }
    r.set_u32(DISPLAY, u32::MAX);
    r.set_u8(MENU_ACTIVE, previous);
}

#[cfg(test)]
mod tests;

//! Only an explicit Paste reads the clipboard. Parsing and editing are
//! local. A name lookup starts only after the player selects Join Lobby.
use crate::{
    dialogs::{Dialog, Page},
    input::scan::Scan,
    input_ffi::closing,
    lan::address::{Host, LIMIT, accepts, parse, recall, remember},
    panel::REVERSE,
    panel_ffi::{Updating, modal_live},
    sdl_ffi::{events::Event, runtime},
};
use alloc::string::String;
use core::ffi::CStr;

const HELP: &str = "BACKSPACE TO ERASE     DELETE TO CLEAR";
const KEYS: [&[u8]; 16] = [
    b"1", b"2", b"3", b"ERASE", b"4", b"5", b"6", b"CLEAR", b"7", b"8", b"9", b"BACK", b".", b"0",
    b":", b"JOIN",
];

pub(super) fn save(text: &str) {
    if let Some(record) = remember(text)
        && super::store(false, |s| s.remember_host(&record)).is_err()
    {
        crate::log!("lan address could not be saved");
    }
}

fn clipboard() -> Option<String> {
    // SAFETY: this modal runs on the SDL main thread. The returned string
    // belongs to us until SDL_free, even when SDL returns an empty string.
    unsafe {
        let p = runtime::SDL_GetClipboardText();
        if p.is_null() {
            return None;
        }
        let bytes = CStr::from_ptr(p).to_bytes().trim_ascii();
        let value = if bytes.len() <= LIMIT {
            core::str::from_utf8(bytes)
                .ok()
                .filter(|s| parse(s).is_some())
                .map(String::from)
        } else {
            None
        };
        runtime::SDL_free(p.cast());
        value
    }
}

struct Address {
    text: String,
    hint: &'static str,
    replace: bool,
    keypad: bool,
}

impl Address {
    fn paste(&mut self) {
        self.replace = false;
        if let Some(value) = clipboard() {
            self.text = value;
            self.hint = HELP;
        } else {
            self.text.clear();
            self.hint = "PASTE A HOST NAME OR LOCAL IP WITHOUT A PORT.";
        }
    }

    fn insert(&mut self, bytes: &[u8]) {
        if core::mem::take(&mut self.replace) {
            self.text.clear();
        }
        // Never silently accept a valid prefix of an invalid destination.
        // A single visible marker blocks Join until erased or replaced.
        if self.text.ends_with('?') {
            return;
        }
        if bytes.len() <= LIMIT.saturating_sub(self.text.len()) && accepts(bytes) {
            self.text.extend(bytes.iter().copied().map(char::from));
            self.hint = HELP;
        } else {
            self.text.push('?');
            self.hint = "INVALID OR TOO LONG. BACKSPACE TO FIX.";
        }
    }

    fn erase(&mut self, all: bool) {
        if all {
            self.text.clear();
        } else {
            self.text.pop();
        }
        self.replace = false;
        self.hint = HELP;
    }
}

impl Updating for Address {
    fn typing(&self) -> bool {
        true
    }

    fn edit(&mut self, event: &Event) -> bool {
        // SAFETY: consume composed text before the next SDL event pump.
        if let Some(bytes) = unsafe { event.text() } {
            self.insert(bytes);
        } else if let Some((key, mods, repeat)) = event.key_press() {
            match key {
                Scan::BACKSPACE => self.erase(false),
                Scan::DELETE => self.erase(true),
                Scan::SPACE => {} // Its text event owns the space.
                _ if key.binding() == b'V' && (mods.ctrl() || mods.gui()) => {
                    if !repeat {
                        self.paste();
                    }
                }
                _ => return false,
            }
        } else {
            return false;
        }
        true
    }

    fn view(&self) -> Dialog<'_> {
        let mut d = Dialog {
            title: b"JOIN BY ADDRESS",
            body: b"ENTER A HOST NAME, IPV4 OR IPV6 ADDRESS.",
            page: Page::Join(self.text.as_bytes()),
            rows: 4,
            ..Dialog::default()
        };
        if self.keypad {
            d.page = Page::Keypad(self.text.as_bytes());
            d.rows = KEYS.len() as i32;
            d.labels[..KEYS.len()].copy_from_slice(&KEYS);
        } else {
            d.labels[..4].copy_from_slice(&[b"JOIN LOBBY", b"IP KEYPAD", b"PASTE", b"CANCEL"]);
        }
        d.values[0] = Some(self.hint.as_bytes());
        d
    }
}

pub(super) fn address(retry: Option<String>) -> Option<(Host, String)> {
    let text = retry
        .or_else(|| {
            let record = super::store(false, |s| s.lan_host()).ok()?;
            recall(&record).map(String::from)
        })
        .unwrap_or_default();
    let replace = !text.is_empty();
    let mut field = Address {
        text,
        replace,
        keypad: false,
        hint: if replace {
            "JOIN AGAIN OR TYPE TO REPLACE"
        } else {
            HELP
        },
    };
    let mut focus = 0;
    loop {
        let choice = modal_live(&mut field, &mut focus);
        if closing() {
            return None;
        }
        match (field.keypad, choice) {
            (_, REVERSE..) => continue,
            (false, 0) | (true, 15) => {
                if let Some(ip) = parse(&field.text) {
                    return Some((ip, field.text));
                }
                field.hint = "USE A LOCAL IP OR A NAME LIKE PILOT.LOCAL";
            }
            (false, 1) => {
                field.keypad = true;
                focus = 0;
            }
            (false, 2) => {
                field.paste();
                focus = 0;
            }
            (false, _) => return None,
            (true, 3) => field.erase(false),
            (true, 7) => field.erase(true),
            (true, 11 | ..0) => {
                field.keypad = false;
                focus = 0;
            }
            (true, i) => {
                if let Some(bytes) = KEYS.get(i as usize) {
                    field.insert(bytes);
                }
            }
        }
    }
}

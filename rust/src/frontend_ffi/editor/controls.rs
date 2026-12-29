//! Read a fresh device snapshot between paints. The monitor owns no SDL
//! handle, so closing the last active controller can safely rescan it.
use super::*;
use crate::{
    actors::PLAYER_COUNT,
    dialogs::{
        BUTTON, Control, Controls, Device, Keys, REMAP_BACK, UNMAP,
        controls::{action_name, stick_name},
    },
    frontend::{
        controls::{Keyboard, UNUSED},
        preferences::button_preset,
    },
    input::{
        controller::layout::{OFF, TILT},
        scan::Scan,
    },
    menu::PLAYERS as SAVE_PLAYERS,
    panel_ffi::Updating,
    profile::settings::Pad,
    sdl_ffi::gamepad::Controller,
};

const BACK_TO_CONTROLS: &[u8] = b"BACK TO CONTROLS";

fn split() -> bool {
    records(|r| r.u32(PLAYER_COUNT) == 2)
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
extern "C" fn fc_gameplay_uses_f8(split: i32) -> i32 {
    records(|r| Keyboard::read(r, split != 0).reserved().into())
}

fn keyboard(split: bool) {
    let table = records(|r| Keyboard::read(r, split));
    let bindings = table.names();
    let names = bindings.each_ref().map(|keys| keys.each_ref().map(value));
    let (shared, count) = table.shared();
    let players = table.players as u32;
    if prefs::settings().probe {
        let label = |p: usize, i: usize| ascii(names[p][i]);
        crate::console::fragment(format_args!(
            "keyboard guide forward={} turn-left={} action={} map={} players={players} shared={count}",
            label(0, 0),
            label(0, 3),
            label(0, 5),
            label(0, 8)
        ));
        if split {
            crate::log!(
                " p2-forward={} p2-gun={} p2-target={}",
                label(1, 0),
                label(1, 4),
                label(1, 13)
            );
        } else {
            crate::log!("");
        }
    }
    let body = table.caption(crate::config_ffi::sources());
    let controls = Controls {
        page: Control::Keyboard,
        keys: Keys {
            names,
            players,
            shared,
        },
        report_f9: table.reserved(),
        ..Controls::default()
    };
    modal(
        &dialog(
            b"KEYBOARD",
            value(&body),
            &[BACK_TO_CONTROLS],
            Page::Control(controls),
        ),
        &mut 0,
    );
}

fn controls(page: Control, layout: Pad, direct: bool) -> Controls<'static> {
    Controls {
        page,
        direct,
        bindings: layout.binding,
        left: layout.left,
        right: layout.right,
        deadzone: layout.deadzone,
        ..Controls::default()
    }
}

pub(in crate::frontend_ffi) fn pause() {
    let layout = pad::layout();
    let mut view = controls(Control::Pause, layout, pad::direct());
    view.report_shortcut = pad::report_shortcut();
    view.report_f9 = pad::report_key() == Scan::F9;
    let body = Text::<80>::new(format_args!(
        "KEYBOARD ACTIVE    /    GAMEPAD {}",
        if !pad::enabled() {
            "OFF"
        } else if view.direct {
            layout_name(layout)
        } else {
            "LEGACY KEYS"
        }
    ));
    let d = dialog(
        b"CONTROLS",
        value(&body),
        &[b"KEYBOARD", b"BACK TO PAUSE"],
        Page::Control(view),
    );
    let mut focus = 0;
    while modal(&d, &mut focus) == 0 {
        keyboard(records(|r| r.u8(SAVE_PLAYERS) == 2));
    }
}

fn preset(layout: &mut Pad) {
    let d = dialog(
        b"BUTTON PRESET",
        b"PREVIEW THE BUTTONS BEFORE CHOOSING A LAYOUT.",
        &[b"DEFAULT", b"CLASSIC", b"KEEP CURRENT BUTTONS"],
        Page::Control(controls(Control::Preset, *layout, true)),
    );
    let choice = modal(&d, &mut (button_preset(*layout) as i32));
    if let Some(preset) = Pad::PRESETS.get(choice as usize) {
        layout.binding = preset.binding;
    }
}

pub(super) fn sticks(layout: &mut Pad) {
    let mut focus = 0;
    loop {
        let old = layout.binding[TILT];
        let right = if old == UNUSED {
            stick_name(layout.right)
        } else {
            action_name(old)
        };
        let d = dialog(
            b"STICK MOVEMENT",
            b"SET EACH STICK FOR PLAY. CHANGE L3 AND R3 CLICKS IN REMAP BUTTONS.",
            &[stick_name(layout.left), right, BACK_TO_CONTROLS],
            Page::Control(controls(Control::Sticks, *layout, true)),
        );
        let next = modal(&d, &mut focus);
        if next == BACK || next == 2 {
            return;
        }
        let (row, dir) = setting(next);
        focus = row;
        if row == 1 && old != UNUSED {
            let warning = Text::<128>::new(format_args!(
                "LEFT AND RIGHT BOTH TRIGGER {}.\nCLEAR THAT BINDING TO CHANGE MOVEMENT?",
                ascii(action_name(old))
            ));
            if !prompt(c"REPLACE STICK TILT?", warning.as_c_str(), c"CLEAR TILT") {
                continue;
            }
            layout.binding[TILT] = UNUSED;
        }
        let role = if row == 0 {
            &mut layout.left
        } else {
            &mut layout.right
        };
        *role = (i32::from(*role) + dir).rem_euclid(i32::from(OFF) + 1) as u8;
    }
}

fn action(id: u8) -> &'static str {
    ascii(action_name(id))
}
fn preview(line: &mut Text<56>, extra: &str) {
    let s = text(line.as_c_str());
    if s.len() + extra.len() + 2 < 56 {
        *line = Text::new(format_args!("{s}  {extra}"))
    }
}

pub(super) fn remap(layout: &mut Pad, device: u32) {
    let (mut current, mut focus, mut result) = (None, 0, Text::<56>::EMPTY);
    loop {
        let info = pad::preview(device, layout.deadzone.into());
        let message;
        let hint: Line<'_> = if current.is_some() {
            if !info.connected {
                b"PICK A SECOND ROW TO SWAP BUTTONS. ESC CANCELS."
            } else if info.count == 1 {
                b"PRESS A BUTTON, CLICK A STICK OR CHOOSE A ROW TO SWAP."
            } else {
                message = Text::<96>::new(format_args!(
                    "PAD {}   {:.30}   /   PRESS A BUTTON OR PICK A ROW TO SWAP.",
                    info.ordinal,
                    text(info.name())
                ));
                value(&message)
            }
        } else if !value(&result).is_empty() {
            value(&result)
        } else if info.count > 1 && device == 0 && pad::enabled() && pad::choice() == 0 {
            b"USE THE D-PAD TO SWITCH PADS. SELECT AN ACTION TO ASSIGN A BUTTON."
        } else {
            b"SELECT AN ACTION TO ASSIGN A BUTTON. SET DIRECTIONS IN STICK MOVEMENT."
        };
        let labels: [Text<36>; 10] = core::array::from_fn(|i| {
            let id = i as u8;
            Text::new(format_args!(
                "{} {:<13}     {:<11}",
                if current == Some(id) { '>' } else { ' ' },
                action(id),
                layout.label(id)
            ))
        });
        let page = Controls {
            page: Control::Remap,
            listening: current.is_some(),
            ..Controls::default()
        };
        let mut d = dialog(
            b"REMAP BUTTONS",
            hint,
            &labels.each_ref().map(value),
            Page::Control(page),
        );
        d.labels[REMAP_BACK as usize] = if current.is_some() {
            b"CANCEL"
        } else {
            BACK_TO_CONTROLS
        };
        d.rows = UNMAP + labels.len() as i32;
        for i in 0..labels.len() {
            let row = UNMAP as usize + i;
            d.labels[row] = b"UNMAP";
            if layout.button(i as u8).is_none() || current.is_some_and(|id| id != i as u8) {
                d.inactive |= 1 << row;
            }
        }
        let next = if current.is_some() && info.connected {
            panel_ffi::bind(&d, focus, info.instance)
        } else {
            modal(&d, &mut focus)
        };
        if next == BACK || next == REMAP_BACK {
            if current.take().is_none() {
                return;
            }
            result = Text::EMPTY;
            continue;
        }
        if (UNMAP..d.rows).contains(&next) {
            focus = next - UNMAP;
            if !layout.unbind(focus as u8) {
                return;
            }
            result = Text::new(format_args!("{}  UNMAPPED", action(focus as u8)));
            crate::log!("controller draft action={focus} control=none via=unmap");
            current = None;
            continue;
        }
        let Some(first) = current.take() else {
            focus = next;
            current = Some(next as u8);
            continue;
        };
        let other = if next >= BUTTON {
            let Some(other) = layout.assign(first, (next - BUTTON) as usize) else {
                return;
            };
            other
        } else {
            if !layout.swap(first, next as u8) {
                return;
            }
            next as u8
        };
        result = Text::new(format_args!("{}  {}", action(first), layout.label(first)));
        let control = layout.button(first).map_or(-1, |i| i as i32);
        if other != UNUSED && other != first {
            preview(&mut result, "/");
            preview(&mut result, action(other));
            preview(&mut result, layout.label(other));
        } else if other == UNUSED && matches!(control, 10 | 11) {
            preview(
                &mut result,
                if fc_gameplay_uses_f8(split().into()) != 0 {
                    "/ F9 FOR FRAME REPORTS"
                } else {
                    "/ F8 FOR FRAME REPORTS"
                },
            );
        }
        crate::log!(
            "controller draft action={first} control={control} via={}",
            if next >= BUTTON { "press" } else { "swap" }
        );
    }
}

#[derive(PartialEq, Eq)]
enum Screen {
    Home,
    Options,
    Test,
}

struct Monitor {
    screen: Screen,
    draft: Options,
    available: bool,
    info: pad::Info,
    meter: pad::Meter,
    device: Text<48>,
    body: Text<240>,
    options: Text<220>,
    preset: Text<40>,
    zone: Text<44>,
}

impl Monitor {
    fn new(draft: Options, screen: Screen) -> Self {
        let mut monitor = Self {
            screen,
            draft,
            available: pad::scan_begin(),
            info: pad::Info::disconnected(0),
            meter: pad::Meter::default(),
            device: Text::EMPTY,
            body: Text::EMPTY,
            options: Text::EMPTY,
            preset: Text::new(format_args!(
                "BUTTONS   {}",
                if draft.direct != 0 {
                    layout_name(draft.layout)
                } else {
                    "LEGACY KEYS"
                }
            )),
            zone: Text::new(format_args!("{}%", draft.layout.deadzone)),
        };
        monitor.refresh();
        monitor
    }
    fn auto(&self) -> bool {
        self.draft.device == 0
            && (self.draft.pad != 0 || prefs::forced())
            && pad::enabled()
            && pad::choice() == 0
    }
    fn test(mut self) {
        if !self.available || (!self.info.connected && self.draft.device != 0) {
            notice(
                c"TEST GAMEPAD",
                c"CONNECT A PAD OR CHOOSE AUTO IN GAMEPAD OPTIONS.",
            );
            return;
        }
        self.screen = Screen::Test;
        if self.refresh() >= 0 {
            panel_ffi::modal_live(&mut self, &mut 0);
        }
    }
    fn describe(&mut self, info: &pad::Info) -> Text<240> {
        let o = self.draft;
        let name = if !self.available {
            Text::<70>::new(format_args!("CONTROLLER SEARCH UNAVAILABLE"))
        } else if info.connected && info.count == 1 {
            Text::new(format_args!("{}", text(info.name())))
        } else if info.connected {
            Text::new(format_args!(
                "PAD {} OF {}   {}",
                info.ordinal,
                info.count,
                text(info.name())
            ))
        } else if o.device == 0 {
            Text::new(format_args!("NO GAMEPAD DETECTED"))
        } else {
            Text::new(format_args!("PAD DISCONNECTED"))
        };
        self.device = if o.device == 0 {
            Text::new(format_args!("AUTO"))
        } else if !info.connected {
            Text::new(format_args!("OFFLINE"))
        } else {
            Text::new(format_args!("PAD {}", info.ordinal))
        };
        let method = if o.direct != 0 {
            layout_name(o.layout)
        } else {
            "LEGACY KEYS"
        };
        let status = if self.screen == Screen::Test {
            method
        } else if prefs::forced() && o.pad == 0 {
            "ON FOR THIS SESSION"
        } else if o.pad == 0 {
            "KEYBOARD ONLY"
        } else if o.direct == 0 {
            "PAD SENDS KEYS"
        } else if info.connected {
            "GAMEPAD AND KEYBOARD"
        } else {
            "KEYBOARD ACTIVE"
        };
        let name = text(name.as_c_str());
        self.options = Text::new(format_args!(
            "{name:.55}\n{}\n{}",
            if !info.connected {
                "CONNECT A PAD OR USE A STEAM GAMEPAD LAYOUT."
            } else if o.device != 0 {
                "DEVICE CHOICE LASTS UNTIL QUIT."
            } else if self.auto() {
                "AUTO FOLLOWS THE PAD YOU USE."
            } else if o.pad != 0 {
                "SAVE CHANGES TO USE AUTO."
            } else {
                "TURN GAMEPAD ON TO USE AUTO."
            },
            if o.direct != 0 {
                "KEYBOARD AND GAMEPAD WORK TOGETHER."
            } else {
                "LEGACY MODE SENDS FIXED KEYS VIA CONTROLS.TXT."
            }
        ));
        Text::new(format_args!("{name:.48}    /    {status}"))
    }
}
impl Updating for Monitor {
    fn refresh(&mut self) -> i32 {
        let o = self.draft;
        let testing = self.screen == Screen::Test;
        let (zone, right) = if o.direct != 0 {
            (o.layout.deadzone, o.layout.right)
        } else {
            (25, OFF)
        };
        let info = pad::monitor(
            o.device,
            zone.into(),
            right.into(),
            testing.then_some(&mut self.meter),
        );
        if testing {
            if info.instance != self.info.instance {
                // A deliberate switch with both devices present keeps
                // the meter open. Unplugging its device exits the page.
                if self.info.connected && !Controller::still_connected(self.info.instance) {
                    return -1;
                }
            } else if info.start_held && !self.info.start_held {
                panel::click();
                return -1;
            }
        }
        let body = self.describe(&info);
        let old = &self.info;
        let redraw = value(&body) != value(&self.body)
            || old.instance != info.instance
            || (testing
                && (old.held != info.held
                    || old.buttons != info.buttons
                    || old.stick_active != info.stick_active
                    || old.right_stick_active != info.right_stick_active
                    || old.percent != info.percent
                    || old.input() != info.input()));
        self.info = info;
        self.body = body;
        redraw.into()
    }
    fn view(&self) -> Dialog<'_> {
        let o = self.draft;
        if self.screen == Screen::Options {
            let mut d = dialog(
                b"GAMEPAD OPTIONS",
                value(&self.options),
                &[
                    b"DEVICE",
                    b"STICK DEAD ZONE",
                    b"LEGACY KEYS",
                    b"RESET LAYOUT",
                    BACK_TO_CONTROLS,
                ],
                Page::Rows,
            );
            d.inactive = if o.direct == 0 { 2 } else { 0 };
            d.cells = "PAD 2147483647".len() as i32;
            d.values[0] = Some(value(&self.device));
            d.values[1] = Some(value(&self.zone));
            d.values[2] = Some(toggle(o.direct == 0));
            return d;
        }
        let testing = self.screen == Screen::Test;
        let mut c = controls(
            if testing {
                Control::Test
            } else {
                Control::Home
            },
            o.layout,
            o.direct != 0,
        );
        let i = &self.info;
        c.info = Device {
            instance: i.instance,
            count: i.count,
            connected: i.connected,
            start: i.start_held,
            held: i.held,
            buttons: i.buttons,
            stick: i.stick_active,
            right_stick: i.right_stick_active,
            percent: i.percent,
            input: i.input().to_bytes(),
        };
        c.follow_auto = self.auto();
        if testing {
            dialog(
                b"TEST GAMEPAD",
                value(&self.body),
                &[BACK_TO_CONTROLS],
                Page::Control(c),
            )
        } else {
            let enabled: Line<'_> = match (prefs::forced(), o.pad != 0) {
                (true, true) => b"GAMEPAD DEFAULT   ON",
                (true, false) => b"GAMEPAD DEFAULT   OFF",
                (false, true) => b"GAMEPAD   ON",
                (false, false) => b"GAMEPAD   OFF",
            };
            dialog(
                b"CONTROLS",
                value(&self.body),
                &[
                    enabled,
                    value(&self.preset),
                    b"REMAP BUTTONS",
                    b"TEST GAMEPAD",
                    b"STICK MOVEMENT",
                    b"GAMEPAD OPTIONS",
                    b"KEYBOARD",
                    BACK_TO_PREFS,
                ],
                Page::Control(c),
            )
        }
    }
}

pub(super) fn options(o: &mut Options) {
    let mut focus = 0;
    loop {
        let next = panel_ffi::modal_live(&mut Monitor::new(*o, Screen::Options), &mut focus);
        if next == BACK || next == 4 {
            return;
        }
        let (row, dir) = setting(next);
        focus = row;
        match row {
            0 => o.device = pad::cycle(o.device, dir),
            1 => {
                o.layout.deadzone = match i32::from(o.layout.deadzone) + dir * 5 {
                    n if n > 40 => 10,
                    n if n < 10 => 40,
                    n => n as u8,
                }
            }
            2 => o.direct ^= 1,
            _ if next == 3
                && prompt(
                    c"RESET LAYOUT",
                    c"RESTORE DEFAULT BUTTONS, STICK MOVEMENT\nAND THE 25% DEAD ZONE?",
                    c"RESET",
                ) =>
            {
                o.layout = Pad::PRESETS[0];
                o.direct = 1;
            }
            _ => {}
        }
    }
}

pub(super) fn edit(o: &mut Options) {
    let mut focus = 0;
    loop {
        let mut controller = Monitor::new(*o, Screen::Home);
        match panel_ffi::modal_live(&mut controller, &mut focus) {
            BACK | 7 => return,
            0 => {
                o.pad ^= 1;
                // Keep both forms of navigation until Save or Discard.
                if o.pad != 0 && !pad::enabled() {
                    pad::request(true);
                    if prefs::initialize() < 0 {
                        notice(c"CONTROLS", c"COULD NOT START GAMEPAD INPUT.");
                    }
                }
            }
            choice @ (1 | 2 | 4) => {
                if o.direct == 0 {
                    if choose(Panel::new(c"LEGACY KEYS",c"USE GAMEPAD BUTTONS INSTEAD OF SENDING KEYS?\nYOUR KEYBOARD WILL KEEP WORKING.",
                        &[c"USE GAMEPAD BUTTONS",c"CANCEL"]))!=0{continue;}
                    o.direct = 1;
                }
                match choice {
                    1 => preset(&mut o.layout),
                    2 => remap(&mut o.layout, o.device),
                    _ => sticks(&mut o.layout),
                }
            }
            3 => controller.test(),
            5 => options(o),
            6 => keyboard(split()),
            _ => {}
        }
    }
}

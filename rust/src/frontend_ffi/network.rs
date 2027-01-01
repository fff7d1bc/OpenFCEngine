//! One menu visit owns the pending game. Both screens show red on the
//! left and blue on the right, even when the host changes team. The lobby
//! keeps servicing the connection while a map or weapon picker is open.
#![forbid(unsafe_code)]
use super::{address, notice, records, slots};
use crate::{
    dialogs::{self, Dialog, Page},
    input_ffi::closing,
    lan::{
        Failure, Result,
        address::PORT,
        lobby::{Choice, Edit, NORMAL, View, quality::Reading},
        setup::Kit,
    },
    lan_ffi::{lobby::Lobby, reserve},
    mainmenu::{district, layout::choice_caption},
    maps::chooser::Digest,
    maps_ffi::chooser::LanMap,
    observation::start,
    panel::{PER_PAGE, REVERSE, Text},
    panel_ffi::{Updating, modal, try_modal_live},
    profile::progress,
};
use alloc::string::String;

const CHOICES: [Choice; 5] = [
    Choice::Map,
    Choice::Seat,
    Choice::Gun,
    Choice::Heavy,
    Choice::Special,
];

fn primary_kit() -> Kit {
    let p = records(|r| start::snapshot(r, false));
    let kit = Kit {
        weapons: progress::weapons(&p, 0),
        difficulty: NORMAL,
    };
    if p[progress::MODE] == 0 && kit.valid() {
        kit
    } else {
        Kit::default()
    }
}

fn caption(choice: Choice, index: u8) -> &'static [u8] {
    match choice {
        Choice::Map => district::label(false, index.into()).to_bytes(),
        Choice::Seat if index == 0 => b"RED",
        Choice::Seat => b"BLUE",
        _ => choice
            .group()
            .and_then(|i| choice_caption(i, index.into()))
            .unwrap_or(c"?")
            .to_bytes(),
    }
}

fn weapons(kit: Kit) -> [&'static [u8]; 3] {
    let Ok(rows) = kit.rows() else {
        return [b"?"; 3];
    };
    core::array::from_fn(|i| caption(CHOICES[2 + i], rows[i]))
}

fn status(v: View, host: bool) -> &'static [u8] {
    if !v.joined {
        return if !host {
            b"CONNECTING TO THE HOST..."
        } else if !v.stock[v.pilot as usize] {
            b"ORIGINAL MAP MISSING OR CHANGED. CHOOSE ANOTHER."
        } else {
            b"WAITING FOR A GUEST TO JOIN."
        };
    }
    if v.settings.custom.is_some() && v.stock != [true; 2] {
        return if v.stock[v.pilot as usize] {
            b"WAITING FOR THE OTHER PILOT TO MATCH THE CUSTOM MAP."
        } else {
            b"CUSTOM MAP MISSING OR DIFFERENT. INSTALL AND REJOIN."
        };
    }
    match v.stock {
        [false, false] => b"MAP MISSING OR CHANGED ON BOTH SIDES. TRY ANOTHER.",
        [false, true] => b"P1 MAP MISSING OR CHANGED. HOST CAN CHANGE MAP.",
        [true, false] => b"P2 MAP MISSING OR CHANGED. HOST CAN CHANGE MAP.",
        _ if v.ready == [true; 2] => b"BOTH PILOTS READY. STARTING MATCH...",
        _ if v.ready[v.pilot as usize] => b"WAITING FOR THE OTHER PILOT.",
        _ if v.ready.contains(&true) => b"THE OTHER PILOT IS READY. SELECT READY TO START.",
        _ => b"CHOOSE YOUR WEAPONS, THEN SELECT READY.",
    }
}

#[derive(Clone, Copy)]
enum Picker {
    Choice(Choice),
    Custom(usize),
    BuildReview,
}

fn name(map: &LanMap) -> &str {
    // Picker labels are printable ASCII, even for native filenames.
    core::ffi::CStr::from_bytes_until_nul(&map.label)
        .ok()
        .and_then(|s| s.to_str().ok())
        .unwrap_or("?")
}

fn map_id(key: &Digest) -> &str {
    core::str::from_utf8(&key.0[..8]).unwrap_or("?")
}

struct Screen {
    lobby: Lobby,
    host: bool,
    ip: usize,
    shown: View,
    offer_changed: bool,
    changed: Option<&'static [u8]>,
    destination: Option<String>,
    address: Text<68>,
    ping: Option<Reading>,
    delay: Text<20>,
    picking: Option<Picker>,
    custom: Text<56>,
    page: Text<128>,
    names: [Text<34>; PER_PAGE],
    finished: Option<Result<bool>>,
}

impl Screen {
    // The warning hides the loadout. If an offer changes, return to the
    // lobby so Play Anyway cannot vote for choices the pilot hasn't seen.
    fn stale_review(&self) -> bool {
        self.offer_changed && matches!(self.picking, Some(Picker::BuildReview))
    }

    fn describe(&mut self, v: View) {
        if v.joined
            && let Some(text) = self.destination.take()
        {
            address::save(&text);
        }
        // The partner may vote between our mouse-down and mouse-up.
        // Only a replacement offer invalidates that pending click.
        self.offer_changed = self.shown.revisions != v.revisions;
        if self.offer_changed {
            self.changed = if self.shown.joined && !v.joined {
                Some(b"GUEST LEFT. WAITING FOR A NEW PILOT.")
            } else if v.peer_cleared_vote(&self.shown) {
                Some(b"LOBBY CHANGED. CHECK YOUR SETUP AND READY AGAIN.")
            } else {
                None
            };
        } else if v.ready != self.shown.ready {
            self.changed = None;
        }
        if self.address.as_c_str().is_empty() || self.shown != v {
            crate::log!(
                "lan room seat={} map={} joined={} stock={:?} ready={:?}",
                v.pilot,
                v.settings.map,
                v.joined,
                v.stock,
                v.ready
            );
            let settings = v.settings;
            if let Some(key) = settings.custom {
                let local = self.lobby.maps.iter().find(|m| m.digest == key).map(name);
                self.custom = dialogs::Lobby::custom_map(local, map_id(&key));
            }
            crate::log!(
                "lan selection custom={}",
                u8::from(settings.custom.is_some())
            );
        }
        let count = self.lobby.addresses.len();
        self.address = match self.lobby.addresses.get(self.ip) {
            Some(addr) if count > 1 => Text::new(format_args!(
                "HOST IP  {}  {}/{} >",
                addr.ip,
                self.ip + 1,
                count
            )),
            Some(addr) => Text::new(format_args!("HOST IP  {}", addr.ip)),
            None if self.host => Text::new(format_args!("NO LAN ADDRESS FOUND")),
            None => Text::new(format_args!("WAITING FOR HOST")),
        };
        self.shown = v;
    }

    fn picker(&self, choice: Choice) -> Dialog<'_> {
        let title: &[u8] = match choice {
            Choice::Map => b"CHOOSE MAP",
            Choice::Seat => b"YOUR TEAM",
            Choice::Gun => b"GUN WEAPON",
            Choice::Heavy => b"HEAVY WEAPON",
            Choice::Special => b"SPECIAL WEAPON",
        };
        let mut d = Dialog {
            title,
            body: match choice {
                Choice::Map => b"PRECINCT ASSAULT",
                Choice::Seat => b"THE GUEST TAKES THE OTHER TEAM",
                _ if self.shown.pilot == 0 => b"P1 RED",
                _ => b"P2 BLUE",
            },
            ..Dialog::default()
        };
        let current = self.shown.current(choice).ok();
        for index in choice.options() {
            if current == Some(index) {
                d.page = Page::Picker(d.rows);
            }
            d.labels[d.rows as usize] = caption(choice, index);
            d.rows += 1;
        }
        if choice == Choice::Map {
            if self.shown.settings.custom.is_some() {
                d.page = Page::Picker(d.rows);
            }
            d.labels[d.rows as usize] = b"CUSTOM MAPS  >";
            d.rows += 1;
        }
        d.labels[d.rows as usize] = b"BACK";
        d.rows += 1;
        d
    }

    fn custom_page(&mut self, first: usize) {
        let maps = &self.lobby.maps;
        let pages = maps.len().div_ceil(PER_PAGE);
        self.page = if maps.is_empty() {
            Text::new(format_args!(
                "NO PA MAPS FOUND IN MODS/CUSTOM_MISSIONS.\nINSTALL THE SAME MAP ON BOTH MACHINES AND REOPEN LAN."
            ))
        } else if pages <= 1 {
            Text::new(format_args!("BOTH PILOTS NEED THE SAME MAP FILE."))
        } else {
            Text::new(format_args!(
                "BOTH PILOTS NEED THE SAME MAP FILE.\nPAGE {} OF {}",
                first / PER_PAGE + 1,
                pages
            ))
        };
        for (i, map) in maps.iter().skip(first).take(PER_PAGE).enumerate() {
            let label = name(map);
            // Leave room for the check mark on the selected row.
            self.names[i] = if label.contains('?') || label.len() > 28 {
                Text::new(format_args!("{label:.18}  {}", map_id(&map.digest)))
            } else {
                Text::new(format_args!("{label}"))
            };
        }
        self.picking = Some(Picker::Custom(first));
    }

    fn catalogue(&self, first: usize) -> Dialog<'_> {
        let mut d = Dialog {
            title: b"CUSTOM PA MAPS",
            body: self.page.as_c_str().to_bytes(),
            ..Dialog::default()
        };
        let maps = &self.lobby.maps;
        for (i, map) in maps.iter().skip(first).take(PER_PAGE).enumerate() {
            if self.shown.settings.custom == Some(map.digest) {
                d.page = Page::Picker(d.rows);
            }
            d.labels[i] = self.names[i].as_c_str().to_bytes();
            d.rows += 1;
        }
        if maps.len() > PER_PAGE {
            if first == 0 {
                d.inactive |= 1 << d.rows;
            }
            d.labels[d.rows as usize] = b"PREVIOUS PAGE";
            d.rows += 1;
            if first + PER_PAGE >= maps.len() {
                d.inactive |= 1 << d.rows;
            }
            d.labels[d.rows as usize] = b"NEXT PAGE";
            d.rows += 1;
        }
        d.labels[d.rows as usize] = b"BACK";
        d.rows += 1;
        d
    }

    fn pick(&mut self, picker: Picker, hit: i32, focus: &mut i32) -> Result<()> {
        match picker {
            Picker::BuildReview => {
                if hit == 0 {
                    self.lobby.play_anyway()?;
                }
            }
            Picker::Choice(choice) => {
                if let Ok(index) = usize::try_from(hit) {
                    if let Some(row) = choice.options().nth(index) {
                        self.lobby.edit(choice, Edit::Select(row))?;
                    } else if choice == Choice::Map && index == choice.options().count() {
                        let current = self
                            .lobby
                            .maps
                            .iter()
                            .position(|m| self.shown.settings.custom == Some(m.digest))
                            .unwrap_or(0);
                        self.custom_page(current / PER_PAGE * PER_PAGE);
                        *focus = (current % PER_PAGE) as i32;
                    }
                }
            }
            Picker::Custom(first) => {
                let count = self.lobby.maps.len().saturating_sub(first).min(PER_PAGE);
                match usize::try_from(hit).ok() {
                    Some(i) if i < count => {
                        let map = &self.lobby.maps[first + i];
                        self.lobby.custom(map.digest)?;
                    }
                    Some(i) if i == count && first >= PER_PAGE => {
                        self.custom_page(first - PER_PAGE);
                        *focus = 0;
                    }
                    Some(i) if i == count + 1 && first + PER_PAGE < self.lobby.maps.len() => {
                        self.custom_page(first + PER_PAGE);
                        *focus = 0;
                    }
                    _ => {
                        self.picking = Some(Picker::Choice(Choice::Map));
                        *focus = Choice::Map.options().count() as i32;
                    }
                }
            }
        }
        Ok(())
    }

    fn run(&mut self) -> Result<bool> {
        let mut focus = 0;
        let mut picker_focus = 0;
        while !closing() {
            // A second vote must go out before launch, even if the player
            // confirmed just before the panel's next scheduled refresh.
            if self.lobby.poll()? {
                return Ok(true);
            }
            self.describe(self.lobby.snapshot());
            let cursor = if self.picking.is_some() {
                &mut picker_focus
            } else {
                &mut focus
            };
            // An edit can arrive between panels or during a live refresh.
            let hit = if self.stale_review() {
                None
            } else {
                try_modal_live(self, cursor)
            };
            if closing() {
                break;
            }
            if let Some(result) = self.finished.take() {
                return result;
            }
            if self.stale_review() {
                self.picking = None;
                // Ready may now be disabled. Advancing past it would give
                // the next Enter or A press to Leave Lobby.
                focus = 0;
                continue;
            }
            let Some(hit) = hit else { break };
            if let Some(picker) = self.picking.take() {
                self.pick(picker, hit, &mut picker_focus)?;
                continue;
            }
            let d = self.view();
            let ready = d.rows - 2;
            if hit < 0 || hit == ready + 1 {
                break;
            }
            let row = hit % REVERSE;
            if !d.enabled(row) {
                continue;
            }
            let reverse = hit / REVERSE == 1;
            if let Some(&choice) = CHOICES.get(row as usize) {
                if hit == row {
                    let current = self.shown.current(choice)?;
                    picker_focus = choice
                        .options()
                        .position(|v| v == current)
                        .ok_or(Failure::Invalid)? as i32;
                    if choice == Choice::Map && self.shown.settings.custom.is_some() {
                        picker_focus = choice.options().count() as i32;
                    }
                    self.picking = Some(Picker::Choice(choice));
                } else {
                    self.lobby.edit(choice, Edit::Cycle(reverse))?;
                }
            } else if row < ready {
                let count = self.lobby.addresses.len();
                self.ip = (self.ip + if reverse { count - 1 } else { 1 }) % count;
            } else if hit == ready && self.shown.ready != [true; 2] {
                if self.lobby.needs_build_review() {
                    self.picking = Some(Picker::BuildReview);
                    picker_focus = 1;
                } else {
                    self.lobby.ready()?;
                }
            }
        }
        Ok(false)
    }
}

impl Updating for Screen {
    // The usual 50 ms refresh on each side would swamp a LAN ping.
    fn refresh_ms(&self) -> u32 {
        3
    }

    fn reset_press_on_refresh(&self) -> bool {
        self.offer_changed
    }

    fn refresh(&mut self) -> i32 {
        match self.lobby.poll() {
            Ok(false) => {
                let next = self.lobby.snapshot();
                let offer = self.shown != next;
                let ping = self.lobby.ping().filter(|_| next.joined);
                if offer {
                    self.describe(next);
                    if self.stale_review() {
                        return -1;
                    }
                } else {
                    self.offer_changed = false;
                }
                let changed = self.ping != ping;
                if changed {
                    self.ping = ping;
                    if let Some(ping) = ping {
                        self.delay = Text::new(format_args!("PING  {} MS", ping.ms));
                        let grade = core::str::from_utf8(ping.label()).unwrap_or_default();
                        crate::log!("lan ping ms={} grade={grade}", ping.ms);
                    }
                }
                i32::from(offer || (changed && self.picking.is_none()))
            }
            result => {
                self.finished = Some(result);
                -1
            }
        }
    }

    fn view(&self) -> Dialog<'_> {
        let v = self.shown;
        if let Some(picker) = self.picking {
            return match picker {
                Picker::Choice(choice) => self.picker(choice),
                Picker::Custom(first) => self.catalogue(first),
                Picker::BuildReview => dialogs::Lobby::build_review(),
            };
        }
        dialogs::Lobby {
            host: self.host,
            pilot: v.pilot as usize,
            joined: v.joined,
            ready: v.ready,
            map: if v.settings.custom.is_some() {
                self.custom.as_c_str().to_bytes()
            } else {
                caption(Choice::Map, v.settings.map)
            },
            team: caption(Choice::Seat, v.pilot as u8),
            compatible: v.stock == [true; 2],
            weapons: v.settings.kits.map(weapons),
            address: self.address.as_c_str().to_bytes(),
            multiple_ips: self.lobby.addresses.len() > 1,
            ping: v.joined.then(|| match self.ping {
                Some(p) => dialogs::LobbyPing {
                    time: self.delay.as_c_str().to_bytes(),
                    grade: p.label(),
                    warning: p.warning(),
                },
                None => dialogs::LobbyPing {
                    time: b"PING  --",
                    grade: b"",
                    warning: false,
                },
            }),
            status: if v.joined && v.stock == [true; 2] && self.lobby.needs_build_review() {
                b"DIFFERENT BUILDS. SELECT READY TO REVIEW."
            } else {
                self.changed
                    .filter(|_| !v.joined || v.stock == [true; 2])
                    .unwrap_or_else(|| status(v, self.host))
            },
        }
        .dialog()
    }
}

fn visit(
    lobby: Lobby,
    destination: Option<String>,
    changed: Option<&'static [u8]>,
) -> Result<bool> {
    let host = lobby.hosting();
    let mut screen = Screen {
        host,
        ip: 0,
        shown: lobby.snapshot(),
        offer_changed: false,
        changed,
        destination,
        lobby,
        address: Text::EMPTY,
        ping: None,
        delay: Text::EMPTY,
        picking: None,
        custom: Text::EMPTY,
        page: Text::EMPTY,
        names: [Text::EMPTY; PER_PAGE],
        finished: None,
    };
    match screen.run() {
        Ok(true) if !closing() => {
            screen
                .lobby
                .into_match()
                .and_then(|(peer, settings)| reserve(peer, settings))?;
            Ok(true)
        }
        outcome => {
            screen.lobby.leave();
            outcome
        }
    }
}

fn lobby_failure(error: Failure) {
    // Failure contains only enum values. Keep the entered name or IP private.
    crate::log!("lan lobby failed reason={error:?}");
    notice(c"NETWORK PLAY", error.message());
}

pub(crate) fn resume(lobby: Lobby, issue: Option<Failure>) {
    let message: Option<&[u8]> = if lobby.hosting() && !lobby.snapshot().joined {
        let (reason, note): (_, &[u8]) = match issue {
            Some(Failure::Timeout) => ("Timeout", b"GUEST TIMED OUT. WAITING FOR A NEW PILOT."),
            Some(Failure::Cancelled) => ("Cancelled", b"MATCH ENDED. WAITING FOR A NEW PILOT."),
            Some(_) => (
                "Disconnected",
                b"GUEST DISCONNECTED. WAITING FOR A NEW PILOT.",
            ),
            None => ("Leave", b"GUEST LEFT. WAITING FOR A NEW PILOT."),
        };
        crate::log!("lan lobby waiting host=1 reason={reason}");
        Some(note)
    } else {
        None
    };
    if let Err(e) = visit(lobby, None, message)
        && !closing()
    {
        lobby_failure(e);
    }
}

pub(super) fn open() {
    let description = Text::<64>::new(format_args!(
        "PRECINCT ASSAULT    TRUSTED LAN ONLY    UDP {PORT}"
    ));
    let mut menu = Dialog {
        title: b"NETWORK PLAY",
        body: description.as_c_str().to_bytes(),
        page: Page::Network,
        rows: 3,
        ..Dialog::default()
    };
    menu.labels[..3].copy_from_slice(&[b"HOST LOBBY", b"JOIN LOBBY", b"BACK"]);
    let mut focus = 0;
    let mut retry = None;
    while !closing() {
        let action = if retry.is_some() {
            1
        } else {
            modal(&menu, &mut focus)
        };
        let (remote, text) = match action {
            0 => (None, None),
            1 => match address::address(retry.take()) {
                Some((ip, text)) => (Some(ip), Some(text)),
                None => continue,
            },
            _ => break,
        };
        if !slots::network_record() {
            continue;
        }
        if closing() {
            break;
        }
        match Lobby::open(remote, primary_kit()).and_then(|lobby| visit(lobby, text.clone(), None))
        {
            Ok(true) => break,
            Ok(false) => {}
            Err(error) if !closing() => {
                lobby_failure(error);
                if matches!(
                    error,
                    Failure::Lookup
                        | Failure::Route
                        | Failure::Timeout
                        | Failure::Disconnected
                        | Failure::NoBuildReply
                ) {
                    retry = text;
                }
            }
            Err(_) => break,
        }
    }
}

//! The browser scans a stream in blocks. Playback reads one row per command
//! or observation. Both check every row number, but only T advances the input
//! tick. Map and menu clocks are timing commands encoded as E rows.
use super::{Details, LINE, MAX_FILE, NOTE, Recording, Timeline};
use crate::{
    developer::Command,
    file_crc::crc32,
    profile::{progress, settings::Camera},
};
use alloc::vec::Vec;

pub struct Lines<F> {
    read: F,
    block: [u8; 8192],
    at: usize,
    end: usize,
    unread: usize,
    next_ordinal: u32,
}

pub struct Row<'a> {
    pub kind: u8,
    pub fields: &'a str,
}

impl<F: FnMut(&mut [u8]) -> bool> Lines<F> {
    pub fn new(read: F, length: usize) -> Option<Self> {
        (1..=MAX_FILE).contains(&length).then_some(Self {
            read,
            block: [0; 8192],
            at: 0,
            end: 0,
            unread: length,
            next_ordinal: 0,
        })
    }

    pub fn more(&self) -> bool {
        self.at != self.end || self.unread != 0
    }

    pub fn read<'a>(&mut self, line: &'a mut [u8; LINE]) -> Option<Row<'a>> {
        let mut used = 0;
        loop {
            if self.at == self.end {
                self.end = self.unread.min(self.block.len());
                if self.end == 0 || !(self.read)(&mut self.block[..self.end]) {
                    return None;
                }
                self.at = 0;
                self.unread -= self.end;
            }
            let available = &self.block[self.at..self.end];
            let newline = available.iter().position(|&b| b == b'\n');
            let n = newline.unwrap_or(available.len());
            // The original line buffer also reserves a newline and terminator.
            if used + n + 2 > LINE {
                return None;
            }
            line[used..used + n].copy_from_slice(&available[..n]);
            self.at += n;
            used += n;
            if newline.is_some() {
                self.at += 1;
                return decode_next(&line[..used], &mut self.next_ordinal);
            }
        }
    }
}

fn nibble(x: u8) -> Option<u8> {
    match x {
        b'0'..=b'9' => Some(x - b'0'),
        b'a'..=b'f' => Some(x - b'a' + 10),
        _ => None,
    }
}

fn hex_word(word: &[u8]) -> Option<u32> {
    let word: &[u8; 8] = word.try_into().ok()?;
    word.iter()
        .try_fold(0, |v, &b| Some((v << 4) | u32::from(nibble(b)?)))
}

fn hex_bytes(text: &str, out: &mut [u8]) -> Option<()> {
    if text.len() != 2 * out.len() {
        return None;
    }
    for (pair, b) in text.as_bytes().as_chunks::<2>().0.iter().zip(out) {
        *b = (nibble(pair[0])? << 4) | nibble(pair[1])?;
    }
    Some(())
}

// Some v1 fields allow zero padding. Restrict signs even where Rust's
// unsigned parser would accept a leading plus.
fn decimal(s: &str) -> Option<u32> {
    if !s.as_bytes().first()?.is_ascii_digit() {
        return None;
    }
    s.parse().ok()
}

fn canonical(s: &str) -> Option<u32> {
    if s.len() > 1 && s.starts_with('0') {
        return None;
    }
    decimal(s)
}

/// The CRC covers the kind, decimal ordinal and fields, excluding LF.
/// A catalogue tail probe sees only the footer and cannot check its position.
pub fn decode(line: &[u8]) -> Option<(u32, Row<'_>)> {
    if line.len() < 15
        || line[8] != b' '
        || !line.is_ascii()
        || line.contains(&0)
        || hex_word(&line[..8])? != crc32(&line[9..])
    {
        return None;
    }
    let body = core::str::from_utf8(&line[10..]).ok()?;
    let (ordinal, fields) = body.strip_prefix(" n=")?.split_once(' ')?;
    Some((
        canonical(ordinal)?,
        Row {
            kind: line[9],
            fields,
        },
    ))
}

pub(super) fn decode_next<'a>(line: &'a [u8], ordinal: &mut u32) -> Option<Row<'a>> {
    let (index, row) = decode(line)?;
    if index != *ordinal {
        return None;
    }
    *ordinal += 1;
    Some(row)
}

fn digest(text: &str, target: &mut [u8; 65]) -> Option<()> {
    if text.len() != 64 || !text.bytes().all(|b| nibble(b).is_some()) {
        return None;
    }
    target[..64].copy_from_slice(text.as_bytes());
    Some(())
}

pub fn cameras(text: &str) -> Option<[Camera; 2]> {
    let mut raw = [0; 8];
    hex_bytes(text, &mut raw)?;
    let choices = raw.as_chunks::<4>().0;
    let pair = core::array::from_fn(|i| {
        let [start, cycle, mission, last] = choices[i];
        Camera {
            start,
            cycle,
            mission,
            last,
        }
    });
    pair.iter().all(|c| c.valid()).then_some(pair)
}

fn set_once(value: &mut u8) -> Option<()> {
    if *value != 0 {
        return None;
    }
    *value = 1;
    Some(())
}

fn header(row: Row<'_>) -> Option<Recording> {
    if row.kind != b'H' {
        return None;
    }
    let mut r = Recording::empty();
    let mut fields = row.fields.split(' ');
    if fields.next()? != "version=1" {
        return None;
    }
    digest(fields.next()?.strip_prefix("exe=")?, &mut r.exe)?;
    let name = fields.next()?.strip_prefix("archive=")?;
    if name.is_empty()
        || name.len() >= r.archive.len()
        || !name.bytes().all(|b| b.is_ascii_alphanumeric())
    {
        return None;
    }
    r.archive[..name.len()].copy_from_slice(name.as_bytes());
    digest(fields.next()?.strip_prefix("sha=")?, &mut r.sha)?;
    hex_bytes(fields.next()?.strip_prefix("progress=")?, &mut r.progress)?;
    if !progress::supported(&r.progress) {
        return None;
    }
    // Omitted extensions retain the v1 defaults. Each may appear once,
    // in any order. An unknown option could change playback.
    for ext in fields {
        match ext {
            "assisted=1" => set_once(&mut r.assisted)?,
            "custom=1" => set_once(&mut r.custom)?,
            "pads=1" => set_once(&mut r.pads)?,
            "spawns=1" => set_once(&mut r.spawns)?,
            "debris=1" => set_once(&mut r.debris)?,
            "ballot=1" if r.progress[progress::MODE] == 0 && r.progress[progress::PLAYERS] == 2 => {
                set_once(&mut r.ballot)?;
            }
            s if s.starts_with("cameras=") => {
                set_once(&mut r.has_cameras)?;
                r.cameras = cameras(&s[8..])?;
            }
            s if s.starts_with("carry=") => {
                set_once(&mut r.has_carry)?;
                let words = s.strip_prefix("carry=")?.as_bytes();
                if words.len() != 8 * r.carry.len() {
                    return None;
                }
                for (v, w) in r.carry.iter_mut().zip(words.as_chunks::<8>().0) {
                    *v = hex_word(w)?;
                }
            }
            _ => return None,
        }
    }
    if r.custom != 0 && !progress::custom_source(&r.progress, name) {
        return None;
    }
    Some(r)
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
#[repr(C)]
pub struct Input {
    pub tick: u32,
    pub clock: u32,
    pub delta: u32,
    pub actions: [u32; 2],
    /// The v1 other= field carries the real clock alongside the mission clock.
    pub other: u32,
}

impl Input {
    pub(super) fn parse_next(fields: &str, previous_tick: u32) -> Option<Self> {
        let mut words = fields.split(' ');
        let mut num = |key: &str| decimal(words.next()?.strip_prefix(key)?);
        let sample = Self {
            tick: num("tick=")?,
            clock: num("clock=")?,
            delta: num("delta=")?,
            actions: [num("a=")?, num("b=")?],
            other: num("other=")?,
        };
        (sample.delta <= 60 && sample.tick == previous_tick + 1).then_some(sample)
    }
}

pub enum Dialog {
    Leave,
    Resume(Option<[Camera; 2]>),
}

pub fn dialog(fields: &str, tick: u32) -> Option<Dialog> {
    let (n, action) = fields.strip_prefix("tick=")?.split_once(" action=")?;
    // Earlier recordings sometimes padded the tick with leading zeros.
    if decimal(n)? != tick {
        return None;
    }
    Some(match action {
        "leave" => Dialog::Leave,
        "resume" => Dialog::Resume(None),
        a => Dialog::Resume(Some(cameras(a.strip_prefix("resume cameras=")?)?)),
    })
}

pub fn note_char(c: u8) -> bool {
    c.is_ascii_uppercase() || c.is_ascii_digit() || b" -.:?/!,<>'%+_|".contains(&c)
}

fn after_tick<'a>(s: &'a str, tick: u32, separator: &str) -> Option<&'a str> {
    let (n, tail) = s.strip_prefix("tick=")?.split_once(separator)?;
    (canonical(n)? == tick).then_some(tail)
}

pub fn note(fields: &str, tick: u32) -> Option<[u8; NOTE + 1]> {
    let mut text = [0; NOTE + 1];
    let suffix = after_tick(fields, tick, " kind=bookmark")?;
    if !suffix.is_empty() {
        let encoded = suffix.strip_prefix(" text=")?;
        if encoded.is_empty() || encoded.len() > 2 * NOTE {
            return None;
        }
        let chars = &mut text[..encoded.len() / 2];
        hex_bytes(encoded, chars)?;
        if !chars.iter().copied().all(note_char) {
            return None;
        }
    }
    Some(text)
}

pub fn map_clock(fields: &str, tick: u32) -> Option<u32> {
    if tick == 0 {
        return None;
    }
    canonical(after_tick(fields, tick, " kind=map-clock clock=")?)
}

pub fn is_menu_clock(fields: &str) -> bool {
    fields.starts_with("kind=menu-clock") || fields.contains(" kind=menu-clock")
}

pub fn menu_clock(fields: &str, tick: u32) -> Option<u32> {
    if tick == 0 {
        return None;
    }
    canonical(after_tick(fields, tick, " kind=menu-clock clock=")?)
}

/// A window close in Pause has no dialog command. Older files can have a
/// real Resume followed by a normal exit on that same tick.
pub fn ending(fields: &str) -> Option<(u32, &str, bool)> {
    let (n, tail) = fields.strip_prefix("tick=")?.split_once(" reason=")?;
    let tick = canonical(n)?;
    let (reason, paused) = match tail {
        "window-close pause=1" => ("window-close", true),
        other => (other, false),
    };
    (tick > 0
        && (1..=31).contains(&reason.len())
        && reason.bytes().all(|c| c.is_ascii_lowercase() || c == b'-'))
    .then_some((tick, reason, paused))
}

#[derive(Default)]
struct Sequence {
    seeded: bool,
    marked: bool,
    last_map_clock_tick: u32,
    last_dialog_tick: u32,
    previous_was_dialog: bool,
    last_menu_clock_tick: u32,
    // A pilot can have no shortcut. A K for pilot 1 closes both slots.
    next_listener: u8,
    // A dialog (even Resume) or an assist ends the shortcut window for this tick.
    past_listeners: bool,
    leaving: bool,
    ended: bool,
}

pub fn seed(fields: &str) -> Option<u32> {
    decimal(fields.strip_prefix("seed=")?.split(' ').next()?)
}

pub fn assist(fields: &str, tick: u32) -> Option<u32> {
    let (n, digits) = fields.strip_prefix("tick=")?.split_once(" action=")?;
    let id = canonical(digits)?;
    (decimal(n)? == tick && Command::from_id(id).is_some()).then_some(id)
}

/// K always runs just after this pilot's listener update. The original
/// accumulator is retained across successful confirmations, including F5 repeats.
pub fn shortcut(fields: &str, tick: u32) -> Option<(u8, u32)> {
    let (player, code) = after_tick(fields, tick, " player=")?.split_once(" code=")?;
    let player = match player {
        "0" => 0,
        "1" => 1,
        _ => return None,
    };
    if tick == 0 {
        return None;
    }
    let digits = hex_word(code.as_bytes())?;
    crate::mission::codes::recognized(digits).then_some((player, digits))
}

/// Two bits per input through the last K. A T takes over 40 bytes, so
/// even a MAX_FILE stream needs less than 2 MiB of entries. Ordinary
/// recordings allocate nothing. The command itself stays in the stream.
#[derive(Default)]
pub(crate) struct Shortcuts(Vec<u8>);

impl Shortcuts {
    fn add(&mut self, tick: u32, player: u8) -> Option<()> {
        let i = tick as usize / 4;
        if i >= self.0.len() {
            self.0.try_reserve(i + 1 - self.0.len()).ok()?;
            self.0.resize(i + 1, 0);
        }
        self.0[i] |= 1 << (2 * (tick % 4) + u32::from(player));
        Some(())
    }

    #[cfg(any(test, not(feature = "module-tests")))]
    pub(crate) fn due(&self, tick: u32, player: u32) -> bool {
        self.0
            .get(tick as usize / 4)
            .is_some_and(|bits| bits & (1 << (2 * (tick % 4) + player)) != 0)
    }
}

fn observed(fields: &str) -> Option<u32> {
    decimal(fields.strip_prefix("tick=")?.split(' ').next()?)
}

impl Sequence {
    fn observe(
        &mut self,
        fields: &str,
        r: &mut Recording,
        details: Option<&mut Details>,
    ) -> Option<()> {
        // Preserve even a mark-like extension from a future recorder when
        // evaluating automatic retention. This can only protect a file.
        self.marked |= fields.contains(" kind=mark") || fields.contains(" kind=bookmark");
        if fields.contains(" kind=map-clock") {
            map_clock(fields, r.ticks)?;
            if self.last_map_clock_tick == r.ticks
                || self.last_menu_clock_tick == r.ticks
                || self.next_listener != 0
            {
                return None;
            }
            self.last_map_clock_tick = r.ticks;
            r.map_clocks += 1;
        }
        let text = if fields.contains(" kind=bookmark") {
            note(fields, r.ticks)?
        } else if fields
            .split_once(" kind=")
            .is_some_and(|(_, v)| v == "mark")
        {
            if observed(fields)? != r.ticks {
                return None;
            }
            [0; NOTE + 1]
        } else {
            return Some(());
        };
        // Check even the notes beyond the display limit.
        if let Some(d) = details {
            d.remember(r.ticks, text);
        }
        Some(())
    }

    fn advance(
        &mut self,
        row: Row<'_>,
        r: &mut Recording,
        details: Option<&mut Details>,
        timeline: Option<&mut Timeline>,
        shortcuts: Option<&mut Shortcuts>,
    ) -> Option<()> {
        let fields = row.fields;
        let tick = r.ticks;
        if self.ended || (self.leaving && matches!(row.kind, b'T' | b'D' | b'A')) {
            return None;
        }
        match row.kind {
            b'B' if tick == 0 => {
                let [blocks @ b'1'..=b'4'] = fields.strip_prefix("blocks=")?.as_bytes() else {
                    return None;
                };
                *r.batches.get_mut(r.batch_count as usize)? = blocks - b'0';
                r.batch_count += 1;
            }
            b'S' => {
                seed(fields)?;
                self.seeded = true;
            }
            b'T' if self.seeded => {
                let sample = Input::parse_next(fields, tick)?;
                r.ticks = sample.tick;
                self.next_listener = 0;
                self.past_listeners = false;
                if let Some(d) = details {
                    d.elapsed += u64::from(sample.delta);
                }
                if let Some(t) = timeline {
                    t.advance(sample.tick, sample.delta);
                }
            }
            b'P' if tick != 0 && self.next_listener == 0 && observed(fields)? == tick => {
                r.states += 1
            }
            b'K' if !self.past_listeners => {
                let (player, _) = shortcut(fields, tick)?;
                if player < self.next_listener || player >= r.progress[progress::PLAYERS] {
                    return None;
                }
                self.next_listener = player + 1;
                if let Some(index) = shortcuts {
                    index.add(tick, player)?;
                }
            }
            // Both Resume and Leave sample the play clock. The optional
            // reading must immediately follow its own dialog command.
            b'E' if is_menu_clock(fields) => {
                if !self.previous_was_dialog || self.last_menu_clock_tick == tick {
                    return None;
                }
                menu_clock(fields, tick)?;
                self.last_menu_clock_tick = tick;
            }
            b'E' => self.observe(fields, r, details)?,
            b'D' => {
                self.past_listeners = true;
                self.leaving = matches!(dialog(fields, tick)?, Dialog::Leave);
                self.last_dialog_tick = tick;
            }
            b'A' => {
                self.past_listeners = true;
                assist(fields, tick)?;
            }
            b'F' => (),
            b'Z' => self.finish(fields, r)?,
            _ => return None,
        }
        self.previous_was_dialog = row.kind == b'D';
        Some(())
    }

    fn finish(&mut self, fields: &str, recording: &mut Recording) -> Option<()> {
        let (tick, reason, paused) = ending(fields)?;
        if tick != recording.ticks
            || (self.leaving && reason != "leave")
            || (paused && self.last_dialog_tick == tick)
        {
            return None;
        }
        if matches!(reason, "window-close" | "exit") {
            if recording.states == 0 {
                return None;
            }
            recording.close_tick = tick;
            recording.close_in_pause = paused.into();
            recording.close_reason[..reason.len()].copy_from_slice(reason.as_bytes());
        }
        // A valid footer ends the scan. Automatic cleanup also excludes
        // marked files and nonterminal outcomes such as a retry.
        recording.complete = (recording.states != 0
            && !self.marked
            && matches!(
                reason,
                "leave" | "success" | "defeat" | "pa-win" | "pa-loss" | "frontend" | "window-close"
            ))
        .into();
        self.ended = true;
        Some(())
    }
}

pub(crate) fn scan(
    mut lines: Lines<impl FnMut(&mut [u8]) -> bool>,
    header_only: bool,
    mut details: Option<&mut Details>,
    mut timeline: Option<&mut Timeline>,
    mut shortcuts: Option<&mut Shortcuts>,
) -> Option<Recording> {
    let mut buf = [0; LINE];
    let mut r = header(lines.read(&mut buf)?)?;
    if let Some(keys) = shortcuts.as_deref_mut() {
        keys.0.clear();
    }
    if header_only {
        return Some(r);
    }
    let mut seq = Sequence::default();
    while lines.more() {
        let row = lines.read(&mut buf)?;
        seq.advance(
            row,
            &mut r,
            details.as_deref_mut(),
            timeline.as_deref_mut(),
            shortcuts.as_deref_mut(),
        )?;
    }
    if !seq.ended {
        return None;
    }
    if let Some(d) = details {
        d.ticks = r.ticks;
    }
    if let Some(t) = timeline {
        t.finish()?;
    }
    Some(r)
}

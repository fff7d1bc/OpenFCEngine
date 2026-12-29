//! Replay review uses the same controls as the rest of Preferences.
//! The timeline is independent of the menu's keyboard focus.
use super::{Desktop, owner_check, review_time};
use crate::{
    panel::{self, Panel, REVERSE, Replay, Track, Values},
    replay::{
        Details, MARKS, TRACK,
        pause::{Choice, Menu},
        transport::Speed,
    },
};
use core::ffi::CStr;

const RESUME: i32 = 0;
const MARK: i32 = 1;
const NOTE: i32 = 2;
const FRAME: i32 = 3;
const SPEED: i32 = 4;
const BACK: i32 = 5;
const COMPARE: i32 = 6;
const NEXT: i32 = 7;
const STOP: i32 = 8;
const SEEK: i32 = 9;

pub(super) fn choose_rate(action: i32, speed: Speed) -> Speed {
    if action >= REVERSE {
        return speed.advance(action / REVERSE == 1);
    }
    let mut menu = Panel::new(c"PLAYBACK SPEED", c"SOUND PLAYS AT NORMAL SPEED ONLY.", &[]);
    for item in Speed::ALL {
        menu.push(item.label());
    }
    menu.push(c"CANCEL");
    menu.focus = speed as i32;
    let mut values = Values::picker(menu.focus);
    let pick = panel::settings(&mut menu, &mut values, Some(owner_check));
    Speed::from_index(pick as u32).unwrap_or(speed)
}

fn position(d: &Details, time: u64, tick: u32) -> i32 {
    let (value, span) = if d.elapsed != 0 {
        (time, d.elapsed)
    } else {
        (u64::from(tick), u64::from(d.ticks))
    };
    (value * (TRACK as u64)).checked_div(span).unwrap_or(0) as i32
}

fn clock(units: u64) -> panel::Text<24> {
    panel::Text::new(format_args!(
        "{:02}:{:02}.{:02}",
        units / 18000,
        units / 300 % 60,
        units % 300 / 3
    ))
}
fn text(c: &CStr) -> &str {
    c.to_str().unwrap_or_default()
}

impl Desktop<'_> {
    pub(super) fn review(&self, m: Menu<'_>) -> (i32, i32) {
        use panel::Text;
        let d = m.details;
        let browsing = m.at.tick != m.head;
        let full = d.total as usize >= MARKS;
        let at = clock(m.at.elapsed);
        let head = clock(m.elapsed);
        let timestamp = Text::<40>::new(format_args!(
            "{} / {:02}:{:02}",
            text(at.as_c_str()),
            d.elapsed / 18000,
            d.elapsed / 300 % 60
        ));
        let note = m
            .marks
            .note
            .and_then(|n| CStr::from_bytes_until_nul(n).ok());
        let tick = m.at.tick;
        let body = if note.is_some() {
            Text::<80>::new(format_args!(
                "{}     TICK {tick}",
                text(timestamp.as_c_str())
            ))
        } else {
            Text::new(format_args!(
                "TICK {tick}     {} BOOKMARK{}",
                d.total,
                if d.total == 1 { "" } else { "S" }
            ))
        };
        let next = if m.marks.next_row != 0 {
            let time = d.marks[(m.marks.next_row - 1) as usize].elapsed;
            Text::<48>::new(format_args!(
                "NEXT BOOKMARK AT {:02}:{:02}",
                time / 18000,
                time / 300 % 60
            ))
        } else {
            Text::EMPTY
        };
        let status = if !m.status.is_empty() {
            m.status
        } else if full {
            c"BOOKMARK LIMIT REACHED."
        } else if note.is_some() {
            c""
        } else {
            next.as_c_str()
        };
        let warning = Text::<64>::new(format_args!("PLAYBACK DIFFERS FROM TICK {}.", m.drift));
        let message = if m.drift != 0 {
            Some(warning.as_c_str())
        } else if m.speed != Speed::Normal {
            Some(c"SOUND OFF UNTIL NORMAL SPEED.")
        } else if m.edited {
            Some(c"NEW MARKS SAVE TO ONE COPY ON RETURN.")
        } else {
            None
        };
        let resume = Text::<80>::new(format_args!(
            "REVIEW PLAYS SILENTLY TO {}.",
            text(head.as_c_str())
        ));
        let hints = [
            if browsing {
                resume.as_c_str()
            } else if !m.picture {
                c"NO NEW PICTURE AT THIS INPUT."
            } else if self.pad() {
                c"LEFT / RIGHT   CHOOSE A TIME TO JUMP TO."
            } else {
                c"CLICK THE TIMELINE OR USE LEFT / RIGHT TO JUMP."
            },
            c"MARK THIS MOMENT. F8 DURING PLAY ALSO MARKS IT.",
            c"TYPE A NOTE FOR THIS MOMENT.",
            c"LEFT -5S   SHIFT+LEFT -1   RIGHT +1   N NOTE   C COMPARE",
            c"CHOOSE A SPEED OR STEP WITH LEFT / RIGHT.",
            if m.back != 0 && self.find(m.back).is_none() {
                c"REWIND PLAYS FROM THE START AND CAN TAKE TIME."
            } else {
                c"PAUSE ON AN EARLIER FRAME."
            },
            if !self.can_compare() {
                c"AN HD RENDERER IS REQUIRED."
            } else if browsing || (tick != m.armed_tick && !self.ready(tick)) {
                c"THE REPLAY WILL RESTART AND SEEK TO THIS FRAME."
            } else {
                c"COMPARE APPEARANCE AND SAVE CLEAN SCREENSHOTS."
            },
            c"PAUSE AT THE NEXT BOOKMARK.",
            if m.edited {
                c"RETURN TO REPLAYS AND SAVE A COPY."
            } else {
                c"RETURN TO REPLAYS."
            },
        ];
        let mut menu = Panel::new(
            c"REPLAY PAUSED",
            body.as_c_str(),
            &[
                c"RESUME",
                c"ADD BOOKMARK",
                c"ADD NOTE",
                c"VIEW FRAME",
                c"SPEED",
                c"BACK 5 SECONDS",
                c"COMPARE",
                c"NEXT BOOKMARK",
                c"STOP REPLAY",
            ],
        );
        menu.focus = m.focus;
        if full {
            menu.inactive |= (1 << MARK) | (1 << NOTE);
        }
        if !m.picture {
            menu.inactive |= (1 << FRAME) | (1 << COMPARE);
        }
        if m.back == 0 {
            menu.inactive |= 1 << BACK;
        }
        if m.marks.next_row == 0 {
            menu.inactive |= 1 << NEXT;
        }

        let mut positions = [0; MARKS];
        let count = (d.count as usize).min(MARKS);
        for (dest, mark) in positions.iter_mut().zip(&d.marks).take(count) {
            *dest = position(d, mark.elapsed, mark.tick);
        }
        let mut track = Track::new(review_time);
        let mut values = Values::replay(Replay::Review {
            note,
            warning: message,
            clock: timestamp.as_c_str(),
            marks: &positions[..count],
            progress: position(d, m.at.elapsed, tick),
            track: &mut track,
        });
        values.hints = Some(&hints);
        values.status = Some(status);
        values.row[SPEED as usize] = Some(m.speed.label());
        let action = panel::settings(&mut menu, &mut values, Some(owner_check));
        (action, track.position)
    }
    pub(super) fn choose(&self, m: Menu<'_>) -> Choice {
        let speed = m.speed;
        let (action, position) = self.review(m);
        if self.closing() {
            return Choice::Stop;
        }
        if action % REVERSE == SPEED {
            return Choice::Speed {
                rate: choose_rate(action, speed),
                focus: SPEED,
            };
        }
        if action >= REVERSE {
            return Choice::Focus(action % REVERSE);
        }
        match action {
            MARK => Choice::Mark,
            NOTE => Choice::Note,
            FRAME => Choice::Frame,
            BACK => Choice::Back,
            COMPARE => Choice::Compare,
            NEXT => Choice::Next,
            STOP => Choice::Stop,
            SEEK => Choice::Seek(position as usize),
            RESUME | ..=-1 => Choice::Resume,
            _ => Choice::Focus(RESUME),
        }
    }
}

//! Inspecting an entry always leaves the browser's file intact. Notes
//! become a separate saved copy. Only a confirmed delete consumes the pin.
use super::{
    Caption, Details, Edits, Entry, INCOMPLETE, LOAD_FAILED, MARKS, Mark, NOTE, PAGE, Panel,
    REVERSE, Replay, Text, Values, bytes, choice, choose, console, describe, files, name, notice,
    panel, stamp, text,
};
use crate::panel::Detail;
use core::ffi::CStr;

#[derive(Clone, Copy, PartialEq, Eq)]
pub(super) enum Change {
    None,
    Saved,
    Refresh,
    Delete,
}

const EMPTY: Mark = Mark {
    tick: 0,
    elapsed: 0,
    text: [0; NOTE + 1],
};
fn edits() -> Edits {
    Edits {
        count: 0,
        drift: 0,
        marks: [EMPTY; MARKS],
    }
}

fn save(e: &Entry, edits: &Edits, saved: &mut Entry) -> Change {
    if edits.count == 0 || edits.pending().is_none() {
        return Change::None;
    }
    let result = loop {
        let result = files::publish(e, edits, saved);
        if result != 0 {
            break result;
        }
        if choose(
            c"CANNOT SAVE COPY",
            c"CHECK FREE SPACE AND FOLDER ACCESS.\nTHE ORIGINAL FILE IS UNCHANGED.",
            &[c"RETRY", c"DISCARD NEW MARKS"],
            0,
        ) == 0
        {
            continue;
        }
        if files::closing()
            || choose(
                c"DISCARD NEW MARKS?",
                c"THE NEW NOTES AND BOOKMARKS WILL BE LOST.",
                &[c"DISCARD", c"CANCEL"],
                1,
            ) == 0
        {
            return Change::None;
        }
    };
    let refresh = result == 2;
    console::report(format_args!(
        "replay copy saved marks={} ticks={}{}",
        edits.count,
        e.ticks,
        if refresh { " awaiting refresh" } else { "" }
    ));
    let need = if e.continuation() {
        "PART 2 NEEDS PART 1 AND CANNOT PLAY ALONE."
    } else {
        "PLAYBACK NEEDS THE MATCHING MAP FILE."
    };
    let extra = if refresh {
        "\nREOPEN REPLAYS IF THE COPY IS MISSING."
    } else {
        ""
    };
    let body = Text::<256>::new(format_args!(
        "YOUR NOTES AND MARKS ARE IN THE NEW COPY\nIN OPENFCENGINE-REPLAYS.\nTHE ORIGINAL IS UNCHANGED.\n\n{need}{extra}"
    ));
    notice(c"REPLAY SAVED", body.as_c_str());
    Change::Saved
}

fn watch(e: &Entry, d: &Details, selected: u32, saved: &mut Entry) -> Change {
    let mut pending = edits();
    match files::launch(e,d,selected,&mut pending){
        1=>notice(c"MAP NOT FOUND",c"THIS REPLAY NEEDS THE SAME MISSION FILE.\nCHECK MISSIONS OR MODS/CUSTOM_MISSIONS."),
        2=>notice(c"CANNOT PLAY REPLAY",c"THE SAVED SETUP DOES NOT MATCH THIS MISSION.\nTRY A RECORDING FROM THE CURRENT PLAYER."),
        3|4 if pending.drift!=0=>{
            let warning=Text::<240>::new(format_args!("THE GAME STATE DIFFERED AT TICK {}.\nLATER EVENTS MAY LOOK DIFFERENT.\n\nTHIS CAN HAPPEN WITH OLDER RECORDINGS\nOR MATCHES THAT CONTINUE A PREVIOUS ONE.",pending.drift));
            notice(c"REPLAY DIFFERENCE",warning.as_c_str());
        }
        3|4=>{}
        5=>notice(c"END OF REPLAY",c"PLAYBACK ENDED BEFORE THE GAME DREW\nTHE REQUESTED FRAME. TRY AN EARLIER TIME."),
        _=>notice(c"PLAYBACK STOPPED",c"THE REPLAY COULD NOT BE PLAYED TO THE END.\nCHECK THE FILE AND THE GAME VERSION."),
    }
    save(e, &pending, saved)
}

fn bookmark(e: &Entry, d: &Details, index: usize, saved: &mut Entry) -> Change {
    let mark = &d.marks[index];
    let time = stamp(mark.elapsed);
    let note = if mark.text[0] == 0 {
        c"BOOKMARK"
    } else {
        bytes(&mark.text)
    };
    let linked = e.continuation();
    let full = d.total as usize >= MARKS;
    let clock = Text::<80>::new(format_args!(
        "{}     TICK {}",
        text(time.as_c_str()),
        mark.tick
    ));
    loop {
        let mut menu = Panel::new(
            c"BOOKMARK",
            clock.as_c_str(),
            &[c"PLAY TO MARK", c"ADD NOTE HERE", c"BACK"],
        );
        menu.inactive = u32::from(linked) | (u32::from(full) << 1);
        let view = Replay::Bookmark {
            note,
            warning: full.then_some(c"BOOKMARK LIMIT REACHED."),
        };
        let status = if linked {
            c"LAX PART 2 NEEDS PART 1 TO PLAY."
        } else {
            c"PLAY FROM THE START AND PAUSE AT THIS MARK."
        };
        match choice(menu, view, Some(status)) {
            0 if !linked => return watch(e, d, index as u32 + 1, saved),
            1 if !full => {
                let mut pending = edits();
                pending.count = 1;
                pending.marks[0].tick = mark.tick;
                if panel::note(&mut pending.marks[0].text, None) {
                    return save(e, &pending, saved);
                }
            }
            _ => return Change::None,
        }
    }
}

fn bookmarks(e: &Entry, d: &Details, saved: &mut Entry) -> Change {
    let mut begin = 0;
    let count = (d.count as usize).min(MARKS);
    while begin < count {
        let end = (begin + PAGE).min(count);
        let n = end - begin;
        let body = Text::<80>::new(format_args!(
            "{} - {end} OF {}     {}",
            begin + 1,
            d.total,
            text(name(e))
        ));
        let mut menu = Panel::new(c"BOOKMARKS", body.as_c_str(), &[]);
        let mut labels = [Text::<16>::EMPTY; PAGE];
        let mut ticks = [Text::<24>::EMPTY; PAGE];
        let mut rows = [Caption::default(); PAGE];
        for (i, m) in d.marks[begin..end].iter().enumerate() {
            labels[i] = stamp(m.elapsed);
            ticks[i] = Text::new(format_args!("TICK {}", m.tick));
        }
        for i in 0..n {
            rows[i] = Caption {
                description: ticks[i].as_c_str(),
                tag: bytes(&d.marks[begin + i].text),
                ..Caption::default()
            };
            menu.push(labels[i].as_c_str());
        }
        let mut values = Values::replay(Replay::Bookmarks {
            items: &rows[..n],
            previous: begin > 0,
        });
        values.status = if d.total > d.count {
            Some(c"FIRST 128 BOOKMARKS SHOWN.")
        } else if e.continuation() {
            Some(c"LAX PART 2   VIEW OR ANNOTATE ONLY.")
        } else {
            None
        };
        let prev = if begin != 0 {
            menu.push(c"PREVIOUS MARKS");
            menu.rows as i32 - 1
        } else {
            -1
        };
        let next = if end < count {
            menu.push(c"NEXT MARKS");
            menu.rows as i32 - 1
        } else {
            -1
        };
        menu.push(c"BACK");
        loop {
            let mut action = panel::settings(&mut menu, &mut values, None);
            if action < 0 || action == menu.rows as i32 - 1 {
                return Change::None;
            }
            if action >= REVERSE {
                action = if action < 2 * REVERSE { prev } else { next };
                if action < 0 {
                    continue;
                }
                panel::click();
            }
            if action == prev {
                begin -= PAGE;
                break;
            }
            if action == next {
                begin = end;
                break;
            }
            if (action as usize) < n {
                let change = bookmark(e, d, begin + action as usize, saved);
                if change != Change::None {
                    return change;
                }
            }
        }
    }
    Change::None
}

fn folder(e: &Entry) -> &'static CStr {
    if e.source.legacy != 0 {
        c"LEGACY RECORDING IN OPENFC-REPLAYS"
    } else if e.saved != 0 {
        c"SAVED COPY IN OPENFCENGINE-REPLAYS"
    } else {
        c"ORIGINAL RECORDING IN OPENFCENGINE-REPLAYS"
    }
}

fn confirm(e: &Entry) -> bool {
    let file = e.file_label();
    let description = if e.first_part() {
        c"LAX PART 2 MAY NEED THIS RECORDING."
    } else {
        c"ONLY THIS FILE WILL BE DELETED."
    };
    let view = Replay::Info {
        kind: Detail::Delete,
        name: name(e),
        description,
        file: bytes(&file),
        folder: folder(e),
    };
    let body = Text::<80>::new(format_args!(
        "{}     {} BYTES",
        text(bytes(&e.source.date)),
        e.source.size
    ));
    let mut menu = Panel::new(
        c"DELETE REPLAY?",
        body.as_c_str(),
        &[c"DELETE PERMANENTLY", c"CANCEL"],
    );
    menu.focus = 1;
    choice(menu, view, None) == 0 && !files::closing()
}

fn unavailable(e: &Entry) -> Change {
    let file = e.file_label();
    let (title, description) = match e.status {
        LOAD_FAILED => (c"MISSION LOAD FAILED", c"PLAY NEVER STARTED."),
        INCOMPLETE => (c"UNFINISHED REPLAY", c"THIS RECORDING HAS NO END MARKER."),
        _ => (
            c"CANNOT READ REPLAY",
            c"THE FILE FAILED ITS PLAYBACK CHECKS.",
        ),
    };
    loop {
        let menu = Panel::new(title, bytes(&e.source.date), &[c"BACK", c"DELETE REPLAY"]);
        let view = Replay::Info {
            kind: Detail::Damaged,
            name: name(e),
            description,
            file: bytes(&file),
            folder: folder(e),
        };
        if choice(menu, view, None) != 1 {
            return Change::None;
        }
        if confirm(e) {
            return Change::Delete;
        }
    }
}

fn recording(e: &Entry, d: &mut Details, saved: &mut Entry) -> Change {
    let mode = describe(e);
    let file = e.file_label();
    let length = stamp(d.elapsed);
    let marks = Text::<36>::new(format_args!("BOOKMARKS     {}", d.total));
    let body = Text::<80>::new(format_args!(
        "{}     DURATION {}",
        text(bytes(&e.source.date)),
        text(length.as_c_str())
    ));
    let mut custom = [0; 64];
    if e.custom != 0 {
        d.custom_bytes = files::custom(e, &mut custom);
    }
    let title = if custom[0] == 0 {
        name(e)
    } else {
        bytes(&custom)
    };
    let linked = e.continuation();
    loop {
        let pending = files::tracked(e);
        let status = if linked {
            Some(c"LAX PART 2 NEEDS PART 1 AND CANNOT PLAY ALONE.")
        } else if pending < 0 {
            Some(c"CANNOT CHECK AUTO CLEANUP. REOPEN TO RETRY.")
        } else if pending > 0 {
            Some(c"KEEP THIS REPLAY TO EXCLUDE IT FROM AUTO CLEANUP.")
        } else {
            None
        };
        let view = Replay::Info {
            kind: Detail::Recording,
            name: title,
            description: mode.as_c_str(),
            file: bytes(&file),
            folder: folder(e),
        };
        let mut menu = Panel::new(
            c"REPLAY DETAILS",
            body.as_c_str(),
            &[c"PLAY REPLAY", marks.as_c_str()],
        );
        menu.inactive = u32::from(linked) | (u32::from(d.count == 0) << 1);
        if pending > 0 {
            menu.push(c"KEEP THIS REPLAY");
        }
        menu.push(c"BACK");
        let delete = menu.rows as i32;
        menu.push(c"DELETE REPLAY");
        match choice(menu, view, status) {
            action if action == delete => {
                if confirm(e) {
                    return Change::Delete;
                }
            }
            0 if !linked => return watch(e, d, 0, saved),
            1 => {
                let changed = bookmarks(e, d, saved);
                if changed != Change::None {
                    return changed;
                }
            }
            #[cfg(windows)]
            2 if pending > 0 => {
                if !files::keep(e) {
                    notice(c"CANNOT KEEP REPLAY", c"CHECK FOLDER ACCESS AND TRY AGAIN.");
                    return Change::None;
                }
                notice(c"REPLAY KEPT", c"AUTO CLEANUP WILL LEAVE THIS FILE ALONE.");
            }
            _ => return Change::None,
        }
    }
}

pub(super) fn detail(e: &Entry, saved: &mut Entry) -> Change {
    let Some(mut pin) = files::Pin::open(e) else {
        notice(
            c"CANNOT READ REPLAY",
            c"THIS FILE HAS CHANGED OR CANNOT BE OPENED.\nCHECK THE FILE AND TRY AGAIN.",
        );
        return Change::Refresh;
    };
    let mut d = Details {
        ticks: 0,
        custom_bytes: 0,
        elapsed: 0,
        count: 0,
        total: 0,
        marks: [EMPTY; MARKS],
    };
    let change = if pin.inspect(&mut d) {
        recording(e, &mut d, saved)
    } else {
        unavailable(e)
    };
    if change != Change::Delete {
        return change;
    }
    match pin.delete() {
        0 => notice(
            c"CANNOT DELETE REPLAY",
            c"THE FILE MAY BE READ ONLY, CHANGED OR IN USE.\nCHECK FOLDER ACCESS AND TRY AGAIN.",
        ),
        result => {
            console::report(format_args!(
                "replay deleted saved={} legacy={}",
                e.saved, e.source.legacy
            ));
            if result == 2 {
                notice(
                    c"REPLAY DELETED",
                    c"CANNOT UPDATE AUTO CLEANUP.\nCHECK REPLAY STORAGE AND FOLDER ACCESS.",
                );
            }
        }
    }
    Change::Refresh
}

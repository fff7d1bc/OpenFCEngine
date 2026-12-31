//! The browser owns one catalog for the visit. The original game stays
//! in its setup window while a separate process plays an inspected file.
use crate::{
    console,
    panel::{self, Caption, PER_PAGE as PAGE, Panel, REVERSE, Replay, Text, Values},
    replay::{
        Details, MARKS, MAX_FILE, Mark, NOTE,
        catalogue::{Catalog, Entry, INCOMPLETE, LOAD_FAILED, READY},
        pause::Edits,
        shelf::{Filter, Shelf},
    },
};
use core::ffi::CStr;
mod details;
mod files;
use details::{Change, detail};

fn bytes(b: &[u8]) -> &CStr {
    CStr::from_bytes_until_nul(b).unwrap_or(c"")
}
fn text(s: &CStr) -> &str {
    s.to_str().unwrap_or_default()
}
fn stamp(time: u64) -> Text<16> {
    Text::new(format_args!("{:02}:{:02}", time / 18000, time / 300 % 60))
}
fn choose(title: &CStr, body: &CStr, labels: &[&CStr], focus: i32) -> i32 {
    let mut menu = Panel::new(title, body, labels);
    menu.focus = focus;
    loop {
        let action = panel::show(&mut menu);
        if action < REVERSE {
            return action;
        }
    }
}
fn notice(title: &CStr, body: &CStr) {
    choose(title, body, &[c"OK"], 0);
}
fn choice<'a>(mut menu: Panel<'_>, view: Replay<'a>, status: Option<&'a CStr>) -> i32 {
    let mut values = Values::replay(view);
    values.status = status;
    loop {
        let action = panel::settings(&mut menu, &mut values, None);
        if action < REVERSE {
            return action;
        }
    }
}

fn name(e: &Entry) -> &'static CStr {
    if e.status == LOAD_FAILED {
        c"LOAD FAILED"
    } else if e.status == INCOMPLETE {
        c"UNFINISHED"
    } else if e.status != READY {
        c"UNREADABLE"
    } else if e.continuation() {
        c"LAX SPACEPORT PART 2"
    } else if e.first_part() {
        c"LAX SPACEPORT PART 1"
    } else if e.custom != 0 {
        c"CUSTOM MAP"
    } else {
        files::district(e)
    }
}

fn describe(e: &Entry) -> Text<64> {
    let mode = if e.custom != 0 {
        "CUSTOM"
    } else if e.mode != 0 {
        "CRIME WAR"
    } else {
        "PRECINCT ASSAULT"
    };
    let suffix = if e.players == 1 { "" } else { "S" };
    let tools = if e.assisted != 0 { "   TOOLS" } else { "" };
    if e.level != 0 && e.mode == 0 && e.players == 1 {
        Text::new(format_args!("{mode}   1 PLAYER   LEVEL {}{tools}", e.level))
    } else {
        Text::new(format_args!("{mode}   {} PLAYER{suffix}{tools}", e.players))
    }
}

#[cfg(windows)]
fn storage() {
    let labels = [c"KEEP ALL", c"KEEP LATEST 100", c"KEEP LATEST 50", c"BACK"];
    let limits = [0, 100, 50];
    loop {
        let current = files::limit();
        if current == u32::MAX {
            if choose(c"REPLAY STORAGE",c"CANNOT CHECK THE CLEANUP SETTING.\nA PREVIOUS LIMIT MAY STILL APPLY.\nCHECK FOLDER ACCESS OR CLOSE OTHER GAME WINDOWS.",
                &[c"RETRY",c"BACK"],1)==0{continue;}
            return;
        }
        let index = limits.iter().position(|&n| n == current).unwrap_or(0);
        let body = Text::<80>::new(format_args!("CURRENT   {}", text(labels[index])));
        let mut menu = Panel::new(c"REPLAY STORAGE", body.as_c_str(), &labels);
        menu.focus = index as i32;
        let pick = choice(menu, Replay::Storage(index as i32), None);
        let Some(&limit) = limits.get(pick as usize) else {
            return;
        };
        if pick == index as i32 {
            return;
        }
        if limit != 0 {
            let warning = Text::<256>::new(format_args!(
                "AFTER {limit} NEW UNMARKED MATCHES, THE GAME WILL\nPERMANENTLY DELETE THE OLDEST OF THESE AS\nYOU RECORD MORE. YOU CAN TURN THIS OFF HERE."
            ));
            if choose(
                c"AUTO CLEANUP?",
                warning.as_c_str(),
                &[c"ENABLE CLEANUP", c"CANCEL"],
                1,
            ) != 0
            {
                continue;
            }
        }
        if files::set_limit(limit) {
            return;
        }
        notice(
            c"CANNOT SAVE SETTING",
            c"CHECK REPLAY FOLDER ACCESS AND TRY AGAIN.",
        );
    }
}
#[cfg(not(windows))]
fn storage() {
    let message = if cfg!(target_os = "macos") {
        c"THIS MAC BUILD KEEPS ALL RECORDINGS.\nDELETE INDIVIDUAL FILES IN REPLAY DETAILS."
    } else {
        c"THIS TEST BUILD KEEPS ALL RECORDINGS.\nDELETE INDIVIDUAL FILES IN REPLAY DETAILS."
    };
    notice(c"REPLAY STORAGE", message);
}

fn label(filter: Filter) -> &'static CStr {
    match filter {
        Filter::All => c"ALL",
        Filter::Saved => c"SAVED",
        Filter::Campaign => c"CRIME WAR",
        Filter::Assault => c"ASSAULT",
        Filter::Custom => c"CUSTOM",
    }
}

fn pick_filter(current: Filter) -> Filter {
    let mut menu = Panel::new(
        c"SHOW REPLAYS",
        c"CHOOSE A GROUP OF RECORDINGS.",
        &Filter::ALL.map(label),
    );
    menu.push(c"CANCEL");
    menu.focus = current as i32;
    let mut values = Values::picker(menu.focus);
    let pick = panel::settings(&mut menu, &mut values, None);
    Filter::ALL.get(pick as usize).copied().unwrap_or(current)
}

fn caption<'a>(e: &'a Entry, details: &'a Text<64>) -> Caption<'a> {
    let tag = match (e.continuation(), e.saved != 0, e.source.legacy != 0) {
        (true, true, _) => c"SAVED   NEEDS PART 1",
        (true, false, _) => c"NEEDS PART 1",
        (_, true, _) => c"SAVED COPY",
        (_, _, true) => c"LEGACY",
        _ => c"",
    };
    Caption {
        date: bytes(&e.source.date),
        saved: e.saved != 0,
        unavailable: e.status != READY,
        tag,
        description: if e.status == READY {
            details.as_c_str()
        } else {
            c"CANNOT PLAY THIS RECORDING"
        },
    }
}

enum Action {
    Select(usize),
    Filter(Filter),
    Page { back: bool, stay: bool },
    Storage(usize),
    Back,
}

// One status line follows the whole library, including filtered pages
// and the empty screen when every file was skipped.
fn scan_status(c: &Catalog) -> Option<Text<88>> {
    if c.oversized != 0 {
        let suffix = if c.oversized == 1 { "" } else { "S" };
        let limit = MAX_FILE / (1024 * 1024);
        let newest = if c.omitted != 0 {
            "   NEWEST 512 ONLY."
        } else {
            ""
        };
        let errors = if c.errors != 0 {
            "   SOME READ ERRORS."
        } else {
            ""
        };
        Some(Text::new(format_args!(
            "SKIPPED {} FILE{suffix} OVER {limit} MiB.{newest}{errors}",
            c.oversized
        )))
    } else if c.entries().is_empty() && c.errors != 0 {
        Some(Text::new(format_args!(
            "CANNOT READ THE REPLAY FOLDER. CHECK ACCESS."
        )))
    } else if c.omitted != 0 {
        Some(Text::new(format_args!("SHOWING THE NEWEST 512 FILES.")))
    } else if c.errors != 0 {
        Some(Text::new(format_args!("SOME FILES COULD NOT BE OPENED.")))
    } else {
        None
    }
}

fn library(c: &Catalog, s: &Shelf<PAGE>, focus: usize) -> Action {
    let entries = c.entries();
    let rows = s.rows();
    let body = match s.count {
        0 => Text::<80>::new(format_args!("NO MATCHING REPLAYS")),
        1 => Text::new(format_args!("1 RECORDING")),
        n if n <= PAGE => Text::new(format_args!("{n} RECORDINGS")),
        n => Text::new(format_args!(
            "{} - {} OF {n}     NEWEST FIRST",
            s.first + 1,
            s.first + rows
        )),
    };
    let mut menu = Panel::new(c"REPLAYS", body.as_c_str(), &[]);
    menu.focus = focus as i32;
    let mut descriptions = [Text::<64>::EMPTY; PAGE];
    let mut items = [Caption::default(); PAGE];
    for (row, (description, item)) in descriptions
        .iter_mut()
        .zip(&mut items)
        .take(rows)
        .enumerate()
    {
        let Some(e) = s.item(entries, row) else {
            return Action::Back;
        };
        *description = describe(e);
        *item = caption(e, description);
        menu.push(name(e));
    }
    let mut values = Values::replay(Replay::Library(&items[..rows]));
    let status = scan_status(c);
    values.status = status.as_ref().map(Text::as_c_str);
    let show = menu.rows;
    values.row[show] = Some(label(s.filter));
    menu.push(c"SHOW");
    let page = Text::<24>::new(format_args!("{} / {}", s.page(), s.pages()));
    let multiple = s.pages() > 1;
    if multiple {
        values.row[menu.rows] = Some(page.as_c_str());
        menu.push(c"PAGE");
    }
    let manage = menu.rows;
    menu.push(c"REPLAY STORAGE");
    menu.push(c"BACK TO MENU");
    console::report(format_args!(
        "replay view={} page={} shown={rows} count={}",
        text(label(s.filter)),
        s.page(),
        s.count
    ));
    let action = panel::settings(&mut menu, &mut values, None);
    if action < 0 {
        return Action::Back;
    }
    let row = (action % REVERSE) as usize;
    let back = action / REVERSE == 1;
    if row == show {
        return Action::Filter(if action < REVERSE {
            pick_filter(s.filter)
        } else {
            s.filter.advance(back)
        });
    }
    let pager = multiple && row == show + 1;
    if action >= REVERSE || pager {
        return Action::Page { back, stay: pager };
    }
    if row == manage {
        Action::Storage(row)
    } else if row < rows {
        Action::Select(row)
    } else {
        Action::Back
    }
}

fn browse(catalog: &mut Catalog) {
    files::scan(catalog);
    console::report(format_args!(
        "replay library entries={} omitted={} unreadable={} oversized={}",
        catalog.entries().len(),
        catalog.omitted,
        catalog.errors,
        catalog.oversized
    ));
    let mut s = Shelf::<PAGE>::new(catalog.entries());
    let mut focus = 0;
    while !files::closing() {
        if catalog.entries().is_empty() {
            let subtitle = if catalog.oversized != 0 {
                c"NO REPLAYS TO SHOW"
            } else if catalog.errors != 0 {
                c"FOLDER UNAVAILABLE"
            } else {
                c"NO RECORDINGS YET"
            };
            let menu = Panel::new(c"REPLAYS", subtitle, &[c"BACK TO MENU", c"REPLAY STORAGE"]);
            let status = scan_status(catalog);
            if choice(menu, Replay::Empty, status.as_ref().map(Text::as_c_str)) != 1 {
                return;
            }
            storage();
            continue;
        }
        match library(catalog, &s, focus) {
            Action::Back => return,
            Action::Storage(row) => {
                focus = row;
                storage();
            }
            Action::Filter(filter) => {
                if s.filter != filter {
                    s.select(catalog.entries(), filter);
                }
                focus = s.rows();
            }
            Action::Page { back, stay } if s.pages() > 1 => {
                if !stay {
                    panel::click();
                }
                s.turn(back);
                focus = if stay { s.rows() + 1 } else { 0 };
            }
            Action::Page { .. } => {}
            Action::Select(row) => {
                focus = row;
                let Some(entry) = s.item(catalog.entries(), row) else {
                    return;
                };
                let mut target = *entry;
                let change = detail(entry, &mut target);
                if change != Change::None {
                    files::scan(catalog);
                    focus = s.refresh(catalog.entries(), &target, row, change == Change::Saved);
                }
            }
        }
    }
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) extern "C" fn fc_watch_library_poll() {
    if !files::requested() {
        return;
    }
    if let Ok(mut catalog) = Catalog::try_new() {
        browse(&mut catalog);
    } else {
        notice(c"REPLAYS", c"OUT OF MEMORY. CLOSE THE MENU AND TRY AGAIN.");
    }
    files::blur();
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_test_browse() {
    browse(&mut Catalog::try_new().expect("fixture catalog"));
}

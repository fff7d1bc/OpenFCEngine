use super::*;
use settings::Window;
use std::{
    cell::{Cell, RefCell},
    collections::BTreeMap,
    ffi::CString,
};

#[derive(Default)]
struct Memory {
    files: RefCell<BTreeMap<CString, Record>>,
    short: Cell<Option<Kind>>,
    writes: Cell<u32>,
    // Both failures leave the requested bytes visible. Only the late
    // error represents a write that this batch published.
    competing_create_at: Cell<u32>,
    late_error_at: Cell<u32>,
    refuse_remove: Cell<Option<Kind>>,
}
impl Files for Memory {
    fn now(&self) -> u64 {
        1234
    }
    fn read(&self, name: &CStr) -> Result<Record> {
        if self.short.get().is_some_and(|k| k.path() == name) {
            return Err(Error::Corrupt);
        }
        self.files.borrow().get(name).copied().ok_or(Error::Empty)
    }
    fn write(
        &self,
        name: &CStr,
        record: &Record,
        overwrite: bool,
    ) -> core::result::Result<(), WriteError> {
        let n = self.writes.get() + 1;
        self.writes.set(n);
        let mut files = self.files.borrow_mut();
        if self.competing_create_at.get() == n {
            files.insert(name.to_owned(), *record);
        }
        if !overwrite && files.contains_key(name) {
            return Err(WriteError {
                reason: Error::Exists,
                published: false,
            });
        }
        files.insert(name.to_owned(), *record);
        if self.late_error_at.get() == n {
            return Err(WriteError {
                reason: Error::Io,
                published: true,
            });
        }
        Ok(())
    }
    fn remove(&self, name: &CStr) {
        if self.refuse_remove.get().is_none_or(|k| k.path() != name) {
            self.files.borrow_mut().remove(name);
        }
    }
}

#[test]
fn preflight_names_the_blocked_file_even_for_an_unrelated_edit() {
    let files = Memory::default();
    let mut unrecovered = 0;
    let draft = Preferences {
        save_audio: 1,
        effects: 70,
        music: 63,
        save_display: 1,
        ..Default::default()
    };
    for kind in [Kind::Display, Kind::Audio] {
        files.short.set(Some(kind));
        let error = draft.apply(&files, &mut unrecovered).unwrap_err();
        assert_eq!((error.file, error.reason), (Some(kind), Error::Corrupt));
        assert_eq!((files.writes.get(), unrecovered), (0, 0));
    }
    files.short.set(None);
    assert_eq!(draft.apply(&files, &mut unrecovered), Ok(()));
    assert_eq!(files.writes.get(), 2);
}

#[test]
fn a_competing_create_and_a_late_error_have_different_rollback_ranges() {
    let files = Memory::default();
    let mut unrecovered = 0;
    let mut draft = Preferences {
        save_audio: 1,
        effects: 80,
        music: 36,
        save_scene: 1,
        height: 1,
        aspect: 2,
        ..Default::default()
    };
    files.competing_create_at.set(2);
    let error = draft.apply(&files, &mut unrecovered).unwrap_err();
    assert_eq!(
        (error.file, error.reason),
        (Some(Kind::Audio), Error::Exists)
    );
    assert_eq!(read(&files, Kind::Scene), Err(Error::Empty));
    assert_eq!(read(&files, Kind::Audio), Ok(Value::Audio(80, 36)));
    draft.music = 4;
    files.late_error_at.set(4);
    files.refuse_remove.set(Some(Kind::Scene));
    let error = draft.apply(&files, &mut unrecovered).unwrap_err();
    assert_eq!(
        (error.file, error.reason),
        (Some(Kind::Audio), Error::Partial)
    );
    assert_eq!(read(&files, Kind::Audio), Ok(Value::Audio(80, 36)));
    assert_eq!(unrecovered, Kind::Scene.bit());
    draft.save_scene = 0;
    draft.retry(unrecovered);
    assert_eq!(draft.save_scene, 1);
    assert_eq!(draft.apply(&files, &mut unrecovered), Ok(()));
    assert_eq!(unrecovered, 0);
}

#[test]
fn retry_bits_accumulate_until_a_successful_batch_includes_the_file() {
    let files = Memory::default();
    let mut unrecovered = Kind::Scene.bit();
    let audio = Preferences {
        save_audio: 1,
        effects: 67,
        music: 42,
        ..Default::default()
    };
    files.late_error_at.set(1);
    files.refuse_remove.set(Some(Kind::Audio));
    let error = audio.apply(&files, &mut unrecovered).unwrap_err();
    assert_eq!(error.reason, Error::Partial);
    assert_eq!(unrecovered, Kind::Scene.bit() | Kind::Audio.bit());

    files.short.set(Some(Kind::Audio));
    assert_eq!(
        audio.apply(&files, &mut unrecovered).unwrap_err().reason,
        Error::Corrupt
    );
    assert_eq!(unrecovered, Kind::Scene.bit() | Kind::Audio.bit());

    files.short.set(None);
    audio.apply(&files, &mut unrecovered).unwrap();
    assert_eq!(unrecovered, Kind::Scene.bit());
}

#[test]
fn rollback_compares_the_whole_record_and_checks_the_restore_by_reading_back() {
    let files = Memory::default();
    let path = Kind::Audio.path();
    write(&files, Value::Audio(12, 45)).unwrap();
    let change = Change::stage(&files, Value::Audio(22, 45)).unwrap();
    let same_settings = Value::Audio(22, 45)
        .encode()
        .unwrap()
        .record(files.now() + 1);
    files
        .files
        .borrow_mut()
        .insert(path.to_owned(), same_settings);
    assert!(!change.restore(&files));
    assert_eq!(files.read(path), Ok(same_settings));
    assert_eq!(files.writes.get(), 1);

    files
        .files
        .borrow_mut()
        .insert(path.to_owned(), change.after);
    files.late_error_at.set(2);
    assert!(change.restore(&files));
    assert_eq!(read(&files, Kind::Audio), Ok(Value::Audio(12, 45)));
}

#[test]
fn neither_an_invalid_draft_nor_a_corrupt_slot_can_change_progress() {
    let files = Memory::default();
    let mut untouched = 0;
    assert_eq!(
        publish(
            &files,
            &mut untouched,
            [(1, Value::Audio(3, 7)), (1, Value::Mix(201, 0))]
        ),
        Err(PreferenceError {
            file: None,
            reason: Error::Invalid
        })
    );
    assert_eq!(files.writes.get(), 0);
    let mut p = [0u8; 68];
    p[19] = 2;
    p[24..28].copy_from_slice(&[16, 21, 32, 36]);
    p[66] = 0xab;
    let slot = Slot::new(1).unwrap();
    save(&files, slot, &p, false).unwrap();
    assert_eq!(load(&files, slot), Ok((p, 1234)));
    let mut label = String::new();
    slot.caption(&p, "UTC", &mut label).unwrap();
    assert_eq!(label, "Slot 01 | PA Slim L1 | UTC");
    files.files.borrow_mut().get_mut(c"slot-01.fcp").unwrap().0[103] ^= 1;
    assert_eq!(load(&files, slot), Err(Error::Corrupt));
    assert_eq!(description(2), c"Corrupt or truncated profile file");
    for i in [0, 21, u32::MAX] {
        assert!(Slot::new(i).is_err())
    }
}

#[test]
fn historical_controller_sizes_keep_selector_and_click_semantics() {
    let live = Memory::default();
    let legacy = Value::decode(
        Kind::Controller,
        &Record::encode(Kind::Controller, 0, 10, &[1]),
    )
    .unwrap();
    let Value::Controller(1, mut pad) = legacy else {
        panic!("method lost")
    };
    for (length, button) in [(12, 9), (14, 11), (16, 12), (18, 12)] {
        pad.binding[9] = 255;
        pad.binding[11] = 255;
        if button < 12 {
            pad.binding[button] = 9
        }
        if length == 18 {
            pad.right = 2
        }
        let value = Value::Controller(1, pad);
        write(&live, value).unwrap();
        let data = live.read(Kind::Controller.path()).unwrap();
        assert_eq!(data.decode(Kind::Controller, 0).unwrap().1.len(), length);
        assert_eq!(read(&live, Kind::Controller), Ok(value));
    }
}

#[test]
fn normalize_only_retired_options_and_validate_crc_before_length() {
    let decode = |kind, bytes: &[u8]| Value::decode(kind, &Record::encode(kind, 0, 0, bytes));
    assert_eq!(decode(Kind::Upscaling, &[5]), Ok(Value::Upscaling(3)));
    assert_eq!(
        decode(Kind::Visuals, &[0, 32, 1, 0]),
        Ok(Value::Visuals(8192))
    );
    assert_eq!(decode(Kind::Details, &[0x60]), Ok(Value::Details(0)));
    assert_eq!(decode(Kind::Details, &[0x40]), Err(Error::Unsupported));
    assert_eq!(decode(Kind::Details, &[0xa0]), Ok(Value::Details(5120)));
    let mut record = Record::encode(Kind::Window, 0, 0, &[0; 24]);
    record.0[16..20].fill(0xff);
    assert_eq!(Value::decode(Kind::Window, &record), Err(Error::Corrupt));
    let rect = Window {
        x: -1920,
        y: 0,
        width: 1920,
        height: 1080,
        requested_w: 3840,
        requested_h: 2160,
    };
    let files = Memory::default();
    write(&files, Value::Window(rect)).unwrap();
    assert_eq!(read(&files, Kind::Window), Ok(Value::Window(rect)));
}

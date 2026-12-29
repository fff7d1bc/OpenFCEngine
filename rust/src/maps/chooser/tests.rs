use super::*;
use std::{cell::Cell, rc::Rc};

fn key(b: u8) -> Digest {
    let mut buffer = [b; 65];
    buffer[64] = 0;
    Digest::from_c_str(CStr::from_bytes_with_nul(&buffer).unwrap()).unwrap()
}
#[test]
fn catalogue_limit_precedes_validation() {
    let mut list = Vec::new();
    for _ in 0..32_768 {
        reserve_entry(&mut list).unwrap();
        list.push(1u8);
    }
    assert_eq!(reserve_entry(&mut list), Err(c"TOO MANY FILES IN FOLDER."));
    assert_eq!(list.len(), 32_768);
}

struct Files {
    opened: Rc<Cell<usize>>,
    version: Cell<u8>,
}

struct Handle {
    opened: Rc<Cell<usize>>,
    version: u8,
    at_start: bool,
}
impl Drop for Handle {
    fn drop(&mut self) {
        self.opened.set(self.opened.get() - 1)
    }
}
impl File for Handle {
    fn validate(&mut self) -> Result {
        assert!(self.at_start);
        if self.version == b'?' {
            Err(c"bad map")
        } else {
            Ok(())
        }
    }
    fn digest(&mut self) -> Option<Digest> {
        assert!(self.at_start);
        self.at_start = false;
        Some(key(self.version))
    }
    fn rewind(&mut self) -> bool {
        self.at_start = true;
        true
    }
}
impl Directory for Files {
    type Handle = Handle;
    fn scan() -> Result<Self> {
        Ok(Self {
            opened: Rc::new(Cell::new(0)),
            version: Cell::new(b'a'),
        })
    }
    fn count(&self) -> usize {
        5
    }
    fn equal(&self, left: usize, right: usize) -> bool {
        b"aBbdx"[left].eq_ignore_ascii_case(&b"aBbdx"[right])
    }
    fn info(&self, source: usize, preferred: &Name) -> Info {
        let mut name = [0; MAX_NAME];
        name[0] = b"aBbdx"[source] as Unit;
        Info {
            name,
            size: 100 + source as u64,
            preferred: &name == preferred,
        }
    }
    fn open(&self, source: usize) -> Option<Handle> {
        let version = match source {
            0 => self.version.get(),
            3 => b'd',
            4 => b'?',
            _ => panic!("ambiguous names must not be opened"),
        };
        self.opened.set(self.opened.get() + 1);
        Some(Handle {
            opened: self.opened.clone(),
            version,
            at_start: true,
        })
    }
    fn refresh(&mut self) -> Result {
        Ok(())
    }
    fn stock_identity() -> Option<Digest> {
        Some(key(b'9'))
    }
}
#[test]
fn the_held_file_survives_a_retry_and_a_changed_selection() {
    let mut menu = Picker::<Files>::new();
    menu.active = true;
    menu.scan();
    assert_eq!(menu.status, Some(c"SOME FILES SKIPPED."));
    assert_eq!(menu.rows.len(), 2);
    assert_eq!(&menu.rows[0].label[..2], b"A\0");
    assert_eq!(menu.choice, Some(0));
    let dir = menu.directory.as_ref().unwrap();
    let open = dir.opened.clone();
    dir.version.set(b'e');
    menu.select(1);
    menu.select(0);
    assert_eq!(menu.prepare(), Err(CHANGED));
    assert_eq!(open.get(), 0);
    menu.select(1);
    menu.prepare().unwrap();
    menu.scan();
    menu.select(0);
    menu.prepare().unwrap();
    assert_eq!(open.get(), 1);
    assert_eq!(menu.choice, Some(1));
    assert_eq!(menu.bound.as_ref().unwrap().file.version, b'd');
    menu.leave();
    assert_eq!(open.get(), 0);
    menu.scan();
    assert_eq!(menu.choice, Some(1));
}
#[test]
fn a_browser_lookup_does_not_change_live_setup_or_pin_the_wrong_copy() {
    let mut menu = Picker::<Files>::new();
    assert_eq!(menu.find(key(b'd')).unwrap().0, 103);
    assert!(menu.directory.is_none());
    assert!(menu.replay(ARCHIVE, key(b'9'), false, 100));
    assert!(menu.bound.is_none());
    assert!(!menu.replay(c"Slim", key(b'9'), true, 0));
    assert!(menu.replay(ARCHIVE, key(b'd'), true, 100));
    assert_eq!(menu.find(key(b'a')).unwrap().0, 100);
    assert_eq!(menu.choice, Some(1));
    assert!(!menu.replay(ARCHIVE, key(b'a'), true, 100));
    assert!(menu.bound.as_ref().unwrap().digest == key(b'd'));
    assert!(Digest::from_c_str(c"abc").is_none());
}
#[test]
fn a_non_bmp_file_name_produces_one_placeholder_in_the_stroke_font() {
    let mut name = [0; MAX_NAME];
    name[..3].copy_from_slice(&[0xd83c, 0xdf10, b'z' as Unit]);
    assert_eq!(&label(&name)[..3], b"?Z\0");
}

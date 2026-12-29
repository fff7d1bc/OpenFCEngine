use super::*;
use crate::records::fixture;

#[test]
fn a_new_view_discards_messages_without_erasing_keys_or_position() {
    let mut d = Desktop::new();
    d.pointer(0x201, 4, 7);
    d.close();
    d.invalidate();
    assert_eq!(d.next(), None);
    d.begin(640, 480);
    assert_eq!(d.bits(1), 0x81);
    assert_eq!(d.position(), (4, 7));
    d.pointer(0x201, -4, -1);
    assert_eq!(d.bits(1), 0x80);
    d.pointer(0x202, 1, 2);
    assert_eq!(
        d.next(),
        Some(Event::Button {
            x: 1,
            y: 2,
            button: 1,
            down: false
        })
    );
    d.close();
    d.pointer(0xffff, 31, -27);
    d.begin(100, 50);
    assert_eq!(d.position(), (31, -27));
    assert_eq!(d.next(), None);
}

#[test]
fn an_overflow_keeps_the_latest_pointer_motion_and_exactly_one_close() {
    let mut d = Desktop::new();
    d.begin(640, 480);
    d.invalidate();
    for x in 0..4096 {
        d.pointer(0x200, x % 640, 3);
    }
    d.close();
    d.close();
    d.pointer(0x200, 1, 1);
    d.invalidate();
    for x in 4096 - 1023..4096 {
        assert_eq!(d.next(), Some(Event::Motion { x: x % 640, y: 3 }));
    }
    assert_eq!(d.next(), Some(Event::Close));
    assert_eq!(d.next(), None);
    d.begin(10, 10);
    d.invalidate();
    d.invalidate();
    assert_eq!(d.next(), Some(Event::Redraw));
    assert_eq!(d.next(), None);
}

#[test]
fn held_key_changes_do_not_synthesize_physical_edges() {
    let mut d = Desktop::new();
    d.key(0xa0, true);
    d.key(0xa1, true);
    d.key(0xa0, false);
    assert_eq!(d.bits(0x10), 0);
    assert_eq!(d.bits(0xa1), 0x81);
    d.key(0xa1, true);
    assert_eq!(d.bits(0xa1), 0x81);
    d.set_held(0xa1, false);
    assert_eq!(d.bits(0xa1), 1);
    d.key(0x79, true);
    d.key(0x71, true);
    assert_eq!(d.shortcut(), 2);
    assert_eq!(d.shortcut(), 0);
    d.reset_shortcuts();
    assert_eq!(d.shortcut(), 2);
    fixture(0x480000, 0xa0000, |r| {
        r.set_u32(0x511c24, 0x71);
        d.sample(r);
        assert_eq!(r.u32(0x511f38), 1 << 30);
        assert_eq!(r.u32(0x511f3c), 0);
    });
}

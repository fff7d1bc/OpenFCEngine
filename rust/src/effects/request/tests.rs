use super::*;
use crate::{
    effects::{DEFINITIONS, NEWEST, PROXIMITY, bank_offset},
    records::fixture,
};
use std::cell::{Cell, RefCell};

const FIRST: u32 = 0x490000;
const SECOND: u32 = FIRST + 256;
const ACTOR: u32 = FIRST + 512;
const LINK: u32 = FIRST + 1024;
const OWNER: u32 = LINK + 256;
const CHILD: u32 = OWNER + 256;
const ANCHOR: u32 = 0x4a1390 + 36;

#[test]
fn placement_bytes_include_only_the_selected_fields() {
    let bytes = |packet: Placement| packet.words().map(u32::to_le_bytes).as_flattened().to_vec();

    let mut model = [0; 76];
    model[68..72].copy_from_slice(&[0x78, 0x56, 0x34, 0x12]);
    model[73] = 64;
    assert_eq!(bytes(Placement::model(Shape::at(0x12345678))), model);

    let vector = [6, -1, i32::MIN];
    let axes = [6, 0, 0, 0, 255, 255, 255, 255, 0, 0, 0, 128];
    let mut impulse = [0; 76];
    impulse[4..16].copy_from_slice(&axes);
    impulse[64..66].copy_from_slice(&[0xfe, 0xca]);
    impulse[73] = 2;
    assert_eq!(bytes(Placement::impulse(vector, 0xcafe)), impulse);

    let mut point = [0; 76];
    point[..4].copy_from_slice(&[240, 255, 255, 255]);
    point[16..28].copy_from_slice(&axes);
    point[73] = 5;
    assert_eq!(bytes(Placement::point(vector, -16)), point);
}

impl Overrides for Option<&[u8; 76]> {
    fn byte(self, offset: usize) -> Option<u8> {
        self.map(|bytes| bytes[offset])
    }
}

#[derive(Debug, PartialEq)]
enum Event {
    Send(u32, u32, bool),
    Shake,
    Damage(Vec3, u32),
    Audio(Vec3),
    Groups,
}

struct Host<'a> {
    r: Records<'a>,
    log: RefCell<Vec<Event>>,
    next: Cell<u32>,
    reject: u32,
}

impl Storage for Host<'_> {
    fn allocate(&self, bytes: u32, route: Route) -> u32 {
        assert_eq!(route, Route::High);
        assert!(bytes <= 256);
        self.next.replace(self.next.get() + 256)
    }
    fn free(&self, _: u32) {
        panic!()
    }
    fn floor(&self, _: Vec3) -> i32 {
        panic!()
    }
}

impl Events for Host<'_> {
    type Data = Option<&'static [u8; 76]>;
    fn groups(&self, actor: Actor) -> u8 {
        self.log.borrow_mut().push(Event::Groups);
        self.r.set_u16(actor.key() + 146, 0);
        self.r.set_u32(actor.key() + 8, 41);
        self.r.set_u32(actor.key() + 104, 0xffff_dfff);
        7
    }
    fn sprite(&self, _: u32) -> u32 {
        panic!()
    }
    fn glow(&self, _: u32) -> u32 {
        panic!()
    }
    fn cloud(&self, _: u32) -> u32 {
        panic!()
    }
    fn ribbon(&self, _: u32) -> u32 {
        panic!()
    }
    fn dispatch(&self, owner: u32, method: u32, data: Self::Data) -> u32 {
        self.log
            .borrow_mut()
            .push(Event::Send(owner, method, data.is_some()));
        if owner == CHILD {
            assert_eq!(self.r.u32(NEWEST), OWNER);
            assert_eq!(self.r.u8(OWNER + SUCCESSOR), 31);
        }
        (owner != self.reject).into()
    }
    fn shake(&self, actor: Actor, power: u32) {
        assert_eq!((actor.key(), power), (ACTOR, 1000));
        self.log.borrow_mut().push(Event::Shake);
        self.r.set_u32(PENDING, 77);
        self.r.set_u32(ANCHOR, 1234);
    }
    fn damage(&self, point: Origin, power: u16, radius: i16, source: u32) {
        assert_eq!((power, radius), (3, 150));
        self.log
            .borrow_mut()
            .push(Event::Damage(point.sample(self.r), source));
    }
    fn sound_event(&self, _: u8, _: u32) {
        panic!()
    }
    fn sound_point(&self, cue: u8, point: Vec3) {
        assert_eq!(self.r.u32(NEWEST), OWNER);
        assert_eq!(cue, 11);
        self.log.borrow_mut().push(Event::Audio(point));
    }
}

fn scenario(reject: u32, f: impl for<'a> FnOnce(World<'a, Host<'a>>)) {
    fixture(0x480000, 0xa0000, |r| {
        for (def, id, kind) in [(FIRST, 255, 0x5a), (SECOND, 31, 0x58)] {
            r.set_u32(DEFINITIONS + bank_offset(1, id), def);
            r.set_u8(control(1, id), 1);
            r.set_u8(def + 4, kind);
            r.set_u8(def + 20, id);
        }
        r.set_player(0, ACTOR);
        let host = Host {
            r,
            log: RefCell::default(),
            next: Cell::new(LINK),
            reject,
        };
        f(World { r, host })
    });
}

#[test]
fn failed_child_consumes_successor_after_birth_and_live_camera_callback() {
    scenario(CHILD, |world| {
        let r = world.r;
        r.set_u8(FIRST + 21, 31);
        r.set_u8(FIRST + 22, 11);
        r.set_u16(FIRST + 46, 3);
        r.set_u16(FIRST + 48, 150);
        r.set_u16(FIRST + 50, 0x2100);
        let key = world.request(0, 255, Some(&[0; 76]), 1, 12);
        assert_eq!(key, OWNER);
        assert_eq!(r.u32(NEWEST), OWNER);
        assert_eq!(r.u8(OWNER + SUCCESSOR), 0);
        assert_eq!(r.u8(OWNER + FLAGS), DELAY_DONE);
        assert_eq!(
            *world.host.log.borrow(),
            [
                Event::Send(OWNER, 0, true),
                Event::Shake,
                Event::Damage([1234, 0, 0], 77),
                Event::Audio([0; 3]),
                Event::Send(CHILD, 0, false),
                Event::Send(CHILD, 10, false)
            ]
        );
    });
}

#[test]
fn queues_capture_only_a_live_actor_id_even_with_a_supplied_placement() {
    scenario(0, |world| {
        let r = world.r;
        r.set_u8(control(1, 255), 4);
        assert_eq!(world.request(ACTOR, 255, None, 1, 0), 0);
        assert_eq!(r.u32(PROXIMITY), 0);
        r.set_u32(ACTOR + 8, 59);
        assert_eq!(world.request(ACTOR, 255, Some(&[11; 76]), 1, 7), 0);
        assert_eq!(r.u32(PROXIMITY), LINK);
        assert_eq!(r.u32(LINK + 16), ACTOR);
        assert_eq!(r.u32(LINK + 20), 59);
        assert_eq!(r.u32(LINK + 24), 0);
        assert!(world.host.log.borrow().is_empty());
    });
}

#[test]
fn attachment_captures_identity_and_shifts_before_groups_but_samples_scale_after() {
    scenario(0, |world| {
        let r = world.r;
        r.set_u16(ACTOR + 146, 0x9732);
        r.set_u32(ACTOR + 104, 0x1000);
        assert_eq!(world.request(ACTOR, 255, None, 1, 0), OWNER);
        assert_eq!(r.u16(ACTOR + 146), 0);
        assert_eq!(r.u32(ACTOR + 8), 41);
        // The group query replaced a zero identity. The attachment must
        // still contain the sentinel for the actor that was present on entry.
        assert_eq!(r.u16(LINK + 64), 0x9732);
        assert_eq!(r.u8(LINK + 66), 7);
        assert_eq!(r.u32(LINK + 8), u32::MAX);
        assert_eq!(r.u16(LINK + 60), 0xfdff);
        assert_eq!(
            *world.host.log.borrow(),
            [Event::Groups, Event::Send(OWNER, 0, false)]
        );
    });
}

#[test]
fn bank_offsets_wrap_and_all_mode_bytes_select_the_same_queue_rule() {
    for id in 0..=u8::MAX {
        let index = u32::from(id) * 4;
        assert_eq!(bank_offset(0, id), index);
        assert_eq!(bank_offset(1, id), 1024 + index);
        assert_eq!(bank_offset(0x0040_0000, id), index);
        assert_eq!(bank_offset(u32::MAX, id), index.wrapping_sub(1024));
        assert_eq!(queues(id), id & 4 != 0 && id & 1 == 0);
    }
}

#[test]
fn rigid_socket_accepts_a_negative_byte_index_but_articulated_rejects_it() {
    scenario(0, |world| {
        let r = world.r;
        r.set_u32(ACTOR, FIRST);
        assert!(link::valid_socket(r, ACTOR, 255));
        r.set_u8(FIRST + 47, 255);
        assert!(!link::valid_socket(r, ACTOR, 255));
        r.set_u32(FIRST + 12, 0x0200_0000);
        r.set_u32(FIRST + 56, SECOND);
        r.set_u32(SECOND, 256);
        assert!(!link::valid_socket(r, ACTOR, 255));
        assert!(link::valid_socket(r, ACTOR, 127));
    });
}

#[test]
fn detached_attachment_uses_the_actor_words_for_orientation() {
    // The packet supplies an asymmetric basis, a position and a width.
    // The generator must be able to read them back from the link alone.
    const DATA: [u8; 76] = {
        let mut bytes = [0; 76];
        bytes[0] = 0x20;
        bytes[16] = 31;
        bytes[20] = 41;
        bytes[24] = 51;
        bytes[28] = 71;
        bytes[32] = 72;
        bytes[60] = 79;
        bytes[73] = 1 | 4 | 8;
        bytes
    };
    scenario(0, |world| {
        let r = world.r;
        r.set_u16(FIRST + 50, 4);
        let link = world.attach(0, 255, 1, Some(&DATA), 17, false);
        assert_eq!(link, LINK);
        assert_eq!(r.u8(link + 56), 1);
        assert_eq!((r.u32(link + 4), r.u32(link + 8)), (71, 72));
        assert_eq!(r.u32(link + 52), 0);
        assert_eq!(r.u32(link + 72), 17);
        let owner = world.spawn(link, 0, 255, None, 1);
        assert_eq!(owner, OWNER);
        assert_eq!(pose::source_pose(r, owner), link + 4);
        let words = core::array::from_fn::<_, 12, _>(|i| r.u32(owner + 52 + 4 * i as u32));
        assert_eq!(words, [71, 72, 0, 0, 0, 0, 0, 0, 79, 31, 41, 51]);
        assert_eq!(r.u16(owner + 18), 2);
    });
}

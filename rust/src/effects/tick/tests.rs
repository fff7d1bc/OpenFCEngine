use super::*;
use crate::{
    effects::ACTIVE,
    records::{Records, fixture},
};
use std::cell::RefCell;

const FIRST: u32 = 0x490000;
const SKIPPED: u32 = FIRST + 256;
const LAST: u32 = SKIPPED + 256;
const PIECES: u32 = LAST + 256;
const REMAINING: u32 = PIECES + 256;
const RIBBON: u32 = REMAINING + 256;
const LINK: u32 = RIBBON + 256;
const HANDLER: u32 = LINK + 256;
const ADDED: u32 = HANDLER + 256;
const OLDER: u32 = ADDED + 256;
const NEWER: u32 = OLDER + 256;
const DEF: u32 = NEWER + 256;
const DELTA: u32 = 11;

#[derive(Debug, Eq, PartialEq)]
enum Event {
    Visit(Pass),
    Age(u32),
    Release,
    Attachment,
}

struct Observer<'a>(Records<'a>, RefCell<Vec<Event>>);
impl Steps for Observer<'_> {
    fn pass(&self, pass: Pass, ticks: u32) {
        assert_eq!(ticks, DELTA);
        self.1.borrow_mut().push(Event::Visit(pass));
        let r = self.0;
        match pass {
            Pass::Fragments(_) => r.set_u32(Bucket::Pieces.slot(), REMAINING),
            Pass::Ribbons(_) => {
                r.set_u32(Bucket::Ribbon.slot(), ADDED);
                r.set_u32(ADDED + ATTACHMENT, LINK);
                r.set_u32(LINK + 72, HANDLER);
                r.set_u32(HANDLER + 4, 8);
            }
            Pass::Proximity => {
                assert_eq!(r.u32(NEWEST), OLDER);
                r.set_u32(NEWEST, NEWER);
                r.set_u32(NEWER, OLDER);
            }
            _ => {}
        }
    }
    fn age(&self, owner: u32, ticks: u32) -> bool {
        assert_eq!(ticks, DELTA);
        self.1.borrow_mut().push(Event::Age(owner));
        if owner == FIRST {
            self.0.set_u32(FIRST, LAST);
            return true;
        }
        false
    }
    fn notify(&self, handler: u32, owner: u32, method: u32, argument: u32) {
        let r = self.0;
        if handler == 3 {
            assert_eq!((owner, method, argument), (FIRST, 10, 0));
            assert_eq!(r.u32(FIRST), 0);
            assert_eq!(Bucket::Sprite.first(r), LAST);
            self.1.borrow_mut().push(Event::Release);
        } else {
            assert_eq!((handler, owner, method, argument), (8, ADDED, 1, DELTA));
            r.set_u32(PROXIMITY, 1);
            self.1.borrow_mut().push(Event::Attachment);
        }
    }
}

#[test]
fn removal_mutation_does_not_skip_the_saved_successor_or_publish_new_owners_early() {
    use Event::*;
    use Pass::*;
    fixture(FIRST, 0x20000, |r| {
        let world = World {
            r,
            host: Observer(r, RefCell::default()),
        };
        r.set_u32(Bucket::Sprite.slot(), FIRST);
        r.set_u32(Bucket::Pieces.slot(), PIECES);
        r.set_u32(Bucket::Ribbon.slot(), RIBBON);
        r.set_u32(FIRST, SKIPPED);
        r.set_u32(FIRST + METHOD, 3);
        r.set_u32(SKIPPED, LAST);
        r.set_u32(NEWEST, OLDER);
        r.set_u32(OLDER + DEFINITION, DEF);
        r.set_u32(NEWER + DEFINITION, DEF);
        r.set_u8(DEF + 4, 0x5d);
        assert_eq!(world.tick(DELTA), Ok(()));
        assert_eq!(
            *world.host.1.borrow(),
            [
                Visit(AreaWeapons),
                Visit(Links),
                Age(FIRST),
                Release,
                Age(SKIPPED),
                Age(LAST),
                Age(PIECES),
                Age(RIBBON),
                Visit(Strands),
                Visit(Bolts),
                Visit(Rings(0)),
                Visit(Clouds(0)),
                Visit(Sprites(LAST)),
                Visit(Fragments(PIECES)),
                Visit(Sweep(REMAINING)),
                Visit(Glows(0)),
                Visit(Ribbons(RIBBON)),
                Attachment,
                Visit(Proximity)
            ]
        );
        assert_eq!(r.u32(NEWEST), 0);
        assert_eq!(Bucket::Sprite.first(r), OLDER);
        assert_eq!((r.u32(OLDER), r.u32(NEWER)), (NEWER, LAST));
    });
}

#[test]
fn only_seven_tags_can_leave_the_pending_list() {
    const TAGS: [u8; 7] = [0x5d, 0x59, 0x5c, 0x5e, 0x5a, 0x57, 0x58];
    fixture(FIRST, 0x20000, |r| {
        let world = World {
            r,
            host: Observer(r, RefCell::default()),
        };
        r.set_u32(OLDER + DEFINITION, DEF);
        assert_eq!(buckets().count(), TAGS.len());
        for tag in 0..=u8::MAX {
            r.set_u32(NEWEST, OLDER);
            r.set_u8(DEF + 4, tag);
            if let Some(slot) = TAGS.iter().position(|&value| value == tag) {
                assert_eq!(world.publish(), Ok(()));
                assert_eq!(r.u32(NEWEST), 0);
                assert_eq!(r.u32(ACTIVE + 4 * slot as u32), OLDER);
            } else {
                assert_eq!(world.publish(), Err(tag));
                assert_eq!(r.u32(NEWEST), OLDER);
            }
        }
    });
}

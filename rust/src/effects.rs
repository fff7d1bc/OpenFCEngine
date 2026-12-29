//! Shared generator messages prepare the owner before the specific
//! effect responds. A relay can deliver another effect synchronously.
#![forbid(unsafe_code)]
use crate::{actors::Actor, geometry::Vec3, records::Records};

mod actors;
pub mod bolt;
mod catalogue;
mod create;
pub(crate) use create::Bucket;
pub(crate) mod dome;
pub(crate) mod groups;
pub mod lifetime;
pub(crate) mod links;
pub mod particles;
pub mod pose;
mod record_pool;
pub mod request;
pub mod ribbon;
pub mod ring;
pub mod strand;
pub use record_pool::RecordPool;
mod proximity;
#[cfg(any(test, not(feature = "module-tests")))]
pub mod tick;
mod update;

pub(crate) const DEFINITIONS: u32 = 0x510c00;
pub(crate) const MODES: u32 = 0x511400;
pub(crate) const NEWEST: u32 = 0x4a13d4;
pub(crate) const ACTIVE: u32 = 0x4a1370;
pub(crate) const AGGREGATE_QUEUE: u32 = 0x4a138c;
pub(crate) const PROXIMITY: u32 = 0x4a13dc;
pub(crate) const SELECTOR: u32 = 14;
pub(crate) const CUE: u32 = 17;
pub(crate) const WIDTH: u32 = 18;
pub(crate) const POSE: u32 = 52;
pub(crate) const POSE_ORIGIN: u32 = POSE + 36;
pub(crate) const METHOD: u32 = 36;

fn bank_offset(bank: u32, id: u8) -> u32 {
    (bank << 10) | (u32::from(id) << 2)
}

pub(crate) fn control(bank: u32, id: u8) -> u32 {
    MODES.wrapping_add(bank_offset(bank, id))
}

fn definition(r: Records<'_>, bank: u32, id: u8) -> u32 {
    r.u32(DEFINITIONS.wrapping_add(bank_offset(bank, id)))
}

fn buckets() -> impl Iterator<Item = u32> {
    (ACTIVE..AGGREGATE_QUEUE).step_by(4)
}

pub trait Storage {
    fn allocate(&self, bytes: u32, route: crate::pool::Route) -> u32;
    fn free(&self, key: u32);
    fn floor(&self, point: Vec3) -> i32;
}

pub trait Services: Storage {
    fn request(&self, actor: Actor, id: u8, player: bool);
    fn take(&self, pool: u32) -> u32;
    fn notify(&self, handler: u32, owner: u32, method: u32) -> u32;
    fn spawn(&self, link: u32, parent: u32, id: u8, placement: u32, bank: u32) -> u32;
    fn attach(&self, actor: u32, id: u8, bank: u32, placement: u32) -> u32;
    fn remove_sprite(&self, node: u32);
    fn center(&self, player: u32) -> Vec3;
}

pub struct World<'a, H> {
    pub r: Records<'a>,
    pub host: H,
}

impl<H: Services> World<'_, H> {
    fn notify(&self, owner: u32, method: u32) -> u32 {
        self.host.notify(self.r.u32(owner + METHOD), owner, method)
    }
}

pub(crate) const SUCCESSOR: u32 = 6;
pub(crate) const REPEATS: u32 = 7;
pub(crate) const LIMIT: u32 = 24;
pub(crate) const POLICY: u32 = 26;
pub(crate) const POLICY_HIGH: u32 = POLICY + 1;
pub(crate) const AUXILIARY: u32 = 108;
pub(crate) const RENEW: u8 = 4;
pub(crate) const BANK: u8 = 2;
pub(crate) const AT_LAST_REPEAT: u8 = 8;
pub(crate) const STOP_WITH_OWNER: u8 = 16;

pub(crate) const DELAY: u32 = 4;
pub(crate) const FINAL_TIMER: u32 = 12;
pub(crate) const FLAGS: u32 = 15;
pub(crate) const MODE: u32 = 16;
pub(crate) const REPEAT_TIMER: u32 = 20;
pub(crate) const DURATION: u32 = 22;
pub(crate) const ATTACHMENT: u32 = 28;
pub(crate) const DEFINITION: u32 = 32;
pub(crate) const REMOVE: u8 = 1;
pub(crate) const DELAY_DONE: u8 = 2;
pub(crate) const DEFER: u8 = 8;
pub(crate) const STOP: u8 = 4;

fn duration(fixed: u32) -> u32 {
    ((fixed.wrapping_mul(300) as i32) >> 16) as u32
}

fn period(fixed: i16) -> u16 {
    ((fixed as u32).wrapping_mul(300) >> 12) as u16
}

fn start(r: Records<'_>, owner: u32) -> u32 {
    let def = r.u32(owner + DEFINITION);
    r.set_u16(owner + DURATION, duration(r.u32(def + 32)) as u16);
    let delay = duration(r.u32(def + 36));
    r.set_u16(owner + DELAY, delay as u16);
    let interval = period(r.u16(def + 42) as i16);
    r.set_u16(owner + FINAL_TIMER, r.u16(owner + DURATION));
    r.set_u8(owner + FLAGS, 0);
    r.set_u16(owner + REPEAT_TIMER, interval);
    delay
}

pub fn prepare(r: Records<'_>, owner: u32, method: u32) -> u32 {
    match method {
        0 => return start(r, owner),
        1 => r.set_u8(
            owner + FLAGS,
            r.u8(owner + FLAGS) & (REMOVE | DELAY_DONE | DEFER),
        ),
        10 => links::remove_owner(r, owner),
        _ => {}
    }
    0
}

pub fn common(r: Records<'_>, owner: u32, method: u32, relay: impl FnOnce(Actor, u16)) -> u32 {
    let remove = || r.set_u8(owner + FLAGS, r.u8(owner + FLAGS) | REMOVE);
    match method {
        8 => remove(),
        7 => {
            if r.u8(owner + MODE) & STOP != 0 {
                remove();
            }
            return 1;
        }
        9 => {
            let link = r.u32(owner + ATTACHMENT);
            if let Some(actor) = links::actor(r, link) {
                let amount = r.u16(r.u32(owner + DEFINITION) + 46);
                if amount != 0 {
                    relay(actor, amount);
                }
            }
        }
        _ => {}
    }
    0
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::records::fixture;
    const A: u32 = 0x10000;
    const LINK: u32 = A + 256;
    const DEF: u32 = A + 512;

    #[test]
    fn start_returns_the_full_delay_and_uses_a_wrapped_product() {
        fixture(A, 1024, |r| {
            r.set_u32(A + DEFINITION, DEF);
            r.set_u32(DEF + 32, 65536);
            r.set_u32(DEF + 36, u32::MAX);
            r.set_u16(DEF + 42, (-13i16) as u16);
            r.set_u8(A + FLAGS, 255);
            assert_eq!(prepare(r, A, 0), u32::MAX);
            assert_eq!(r.u16(A + DELAY), u16::MAX);
            assert_eq!(r.u8(A + FLAGS), 0);
            assert_eq!([DURATION, FINAL_TIMER].map(|i| r.u16(A + i)), [300; 2]);
            for n in i16::MIN..=i16::MAX {
                assert_eq!(period(n), (i32::from(n) * 300).div_euclid(4096) as u16);
            }
        });
    }

    #[test]
    fn release_rereads_mode_after_decrementing_the_first_count() {
        fixture(A, 1024, |r| {
            let owner = A + 64;
            r.set_u32(owner + ATTACHMENT, owner + MODE - 58);
            r.set_u8(owner + MODE, 4);
            r.set_u16(owner + REPEAT_TIMER, 2);
            prepare(r, owner, 10);
            assert_eq!(r.u8(owner + MODE), 3);
            assert_eq!(r.u16(owner + REPEAT_TIMER), 1);
            r.set_u8(owner + MODE, 5);
            prepare(r, owner, 10);
            assert_eq!(r.u16(owner + REPEAT_TIMER), 1);
        });
    }

    #[test]
    fn stop_reply_is_independent_of_removal_and_only_live_actor_links_relay() {
        fixture(A, 1024, |r| {
            for n in 0..=u8::MAX {
                r.set_u8(A + MODE, n);
                r.set_u8(A + FLAGS, n);
                prepare(r, A, 1);
                assert_eq!(r.u8(A + FLAGS), n & 11);
                assert_eq!(common(r, A, 7, |_, _| panic!()), 1);
                assert_eq!(r.u8(A + FLAGS), (n & 11) | ((n & 4) >> 2));
            }
            r.set_u32(A + ATTACHMENT, LINK);
            r.set_u32(A + DEFINITION, DEF);
            r.set_u32(LINK + 4, A);
            r.set_u16(DEF + 46, 65535);
            r.set_u8(LINK + 56, 1);
            common(r, A, 9, |_, _| panic!());
            r.set_u8(LINK + 56, 0);
            common(r, A, 9, |actor, amount| {
                assert_eq!((actor.key(), amount), (A, 65535));
                r.set_u8(A + FLAGS, 0);
                assert_eq!(common(r, A, 8, |_, _| panic!()), 0);
            });
            assert_eq!(r.u8(A + FLAGS), REMOVE);
        });
    }
}

#[cfg(test)]
mod sequence {
    use super::*;
    use crate::records::fixture;
    use crate::{
        actors::{active, fields, messages::Method},
        damage, vitals,
        weapons::impact,
    };
    use std::cell::RefCell;

    const ACTOR: u32 = 0x490000;
    const ROW: u32 = ACTOR + 1024;
    const OWNER: u32 = ROW + 256;
    const ITEM: u32 = OWNER + 256;
    const LINK: u32 = ITEM + 64;

    struct Observer<'a> {
        r: Records<'a>,
        observed: RefCell<Vec<u32>>,
    }

    impl Storage for Observer<'_> {
        fn allocate(&self, _: u32, _: crate::pool::Route) -> u32 {
            panic!("no allocation")
        }
        fn free(&self, key: u32) {
            self.observed.borrow_mut().push(key);
        }
        fn floor(&self, _: Vec3) -> i32 {
            panic!("no terrain query")
        }
    }
    impl Services for Observer<'_> {
        fn request(&self, actor: Actor, id: u8, player: bool) {
            assert_eq!(actor.key(), ACTOR);
            self.observed
                .borrow_mut()
                .push(u32::from(id) + 256 * u32::from(player));
        }
        fn take(&self, _: u32) -> u32 {
            panic!("no pool")
        }
        fn notify(&self, handler: u32, owner: u32, method: u32) -> u32 {
            assert_eq!(owner, OWNER);
            self.observed.borrow_mut().push(handler * 100 + method);
            // The final notification must resolve this replacement handler.
            self.r.set_u32(OWNER + METHOD, 9);
            1
        }
        fn attach(&self, _: u32, id: u8, bank: u32, placement: u32) -> u32 {
            assert_eq!((id, bank, placement), (1, 0, 0));
            self.r.set_u8(ITEM + 4, 17);
            self.r.set_u32(ITEM + 8, 1);
            self.r.set_u32(ITEM + 24, ROW);
            LINK
        }
        fn spawn(&self, link: u32, parent: u32, id: u8, placement: u32, bank: u32) -> u32 {
            assert_eq!((link, parent, id, placement, bank), (LINK, 0, 17, ROW, 1));
            self.observed.borrow_mut().push(link);
            OWNER
        }
        fn center(&self, player: u32) -> Vec3 {
            assert_eq!(player, 0);
            [0; 3]
        }
        fn remove_sprite(&self, _: u32) {
            panic!("no sprite")
        }
    }

    #[test]
    fn reselect_live_methods_and_request_fields_after_callbacks() {
        fixture(ACTOR, 0x90000, |r| {
            let w = World {
                r,
                host: Observer {
                    r,
                    observed: RefCell::default(),
                },
            };
            let actor = Actor::at(ACTOR).unwrap();
            r.set_u8(ACTOR + 32, 1);
            r.set_u8(ACTOR + 22, 1);
            r.set_u32(0x4a0f74, ROW);
            r.set_u8(ROW, 16);
            r.set_u8(ROW + 7, 27);
            w.queue(actor);
            w.drain();
            w.set(actor, 6, true);
            w.injury(actor, 0);
            r.set_u32(OWNER + METHOD, 2);
            r.set_u8(OWNER + FLAGS, RENEW);
            r.set_u16(OWNER + FINAL_TIMER, 1);
            assert!(!w.age(OWNER, 1));
            r.set_u32(PROXIMITY, ITEM);
            r.set_u8(ITEM + 4, 1);
            r.set_u32(DEFINITIONS + 4, ROW);
            w.proximity();
            assert_eq!(r.u8(ITEM + 28), 1);
            assert_eq!(*w.host.observed.borrow(), [272, 0, 6, 283, 201, 908, LINK]);
        });
    }

    // Forward the same two injury notifications as the live host. The
    // observer records requests instead of creating visual generators.
    impl damage::Effects for Observer<'_> {
        fn protected(&mut self, _: Records<'_>, _: Actor, _: damage::Recipient) -> bool {
            false
        }
        fn injury(&mut self, r: Records<'_>, actor: Actor, previous: i16) {
            vitals::injury(r, actor, previous.into())
        }
        fn script(&mut self, _: Records<'_>, _: Actor, _: u32, _: bool, _: u32) {
            panic!("no script")
        }
        fn shake(&mut self, _: Records<'_>, _: Actor, _: u32) {
            panic!("no player")
        }
        fn impact(&mut self, _: Actor) {
            panic!("no player")
        }
    }

    impl active::Dispatch for World<'_, Observer<'_>> {
        fn injury(&mut self, _: Records<'_>, actor: Actor, channels: u16) {
            assert_eq!(channels, 2);
            World::injury(self, actor, channels);
        }
        fn send(
            &mut self,
            actor: Actor,
            _: u32,
            event: active::Event,
            _: Option<&mut active::Limits>,
        ) {
            assert_eq!(Method::from(event.method), Method::Death);
            let r = self.r;
            assert!(actor.begin_death(r).is_some());
            let mask = u16::from(actor.impact_channels(r));
            impact::emit(
                r,
                actor,
                actor.effect_selector(r),
                mask,
                2,
                || panic!("channel one needs no random choice"),
                |effect| self.host.request(actor, effect.id, effect.player),
            );
        }
    }

    #[test]
    fn hit_heal_and_death() {
        fixture(ACTOR, 0x20000, |r| {
            let actor = Actor::at(ACTOR).unwrap();
            let mut world = World {
                r,
                host: Observer {
                    r,
                    observed: RefCell::default(),
                },
            };
            r.active().set(0, Some(actor));
            r.active().set_count(1);
            r.set_u32(ACTOR + fields::ID, 1);
            r.set_u8(ACTOR + fields::DAMAGE_KIND, 2);
            r.set_u16(ACTOR + fields::HEALTH, 100);
            r.set_u16(ACTOR + fields::MAX_HEALTH, 100);
            r.set_u8(ACTOR + fields::BANDS, 1);
            r.set_u32(0x4a0f74, ROW);
            // Group 1, channel 1. Its first column is for destruction,
            // its last for an actor at or below one quarter health.
            r.set_u8(ROW + 8, 11);
            r.set_u8(ROW + 11, 21);

            let hit = |amount| damage::Contact::Impact {
                source: None,
                number: 0,
                amount,
                kind: 2,
            };
            damage::contact(r, &mut world.host, actor, hit(75));
            assert_eq!((actor.health(r), actor.damage_byte(r)), (25, 0x12));
            assert!(world.host.observed.borrow().is_empty());
            active::health(r, &mut world);
            assert_eq!(world.host.observed.take(), [21]);

            // Attach the requested effect. Healing to three quarters
            // stops it without requesting another one.
            r.set_u32(ACTIVE, OWNER);
            r.set_u32(OWNER + ATTACHMENT, LINK);
            r.set_u32(LINK + 4, ACTOR);
            r.set_u8(OWNER + MODE, STOP);
            r.set_u16(ACTOR + fields::HEALTH, 75);
            vitals::injury(r, actor, 25);
            active::health(r, &mut world);
            assert_eq!(world.host.observed.take(), [7]); // Stop
            r.set_u32(ACTIVE, 0);

            damage::contact(r, &mut world.host, actor, hit(75));
            assert_eq!(actor.health(r), 0);
            active::health(r, &mut world);
            assert_eq!(world.host.observed.take(), [21]);
            damage::contact(r, &mut world.host, actor, hit(1));
            assert_eq!(actor.health(r), -1);
            active::health(r, &mut world);
            assert_eq!(world.host.observed.take(), [11]);
        });
    }
}

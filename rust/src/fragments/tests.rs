use super::*;
use crate::records::fixture;
use core::cell::Cell;

const A: u32 = 0x490000;
const OWNER: u32 = A + 256;
const SHAPE: u32 = A + 512;
const MODEL: u32 = A + 768;
const ROW: u32 = A + 1024;
const LIST: u32 = A + 0x3000;
const LINK: u32 = A + 1536;
const DEF: u32 = A + 1792;
const MOTION: u32 = A + 2048;
const STATE: u32 = A + 2304;
const PART: u32 = A + 2560;
const NEXT_PART: u32 = PART + 88;

#[derive(Default)]
struct Log {
    draws: Cell<u32>,
    released: Cell<u32>,
    spawn: Cell<u32>,
    request: Cell<u32>,
    split: Cell<bool>,
    crowded: Cell<bool>,
}

impl Events for Log {
    fn draw(&self) -> u32 {
        let n = self.draws.get() + 1;
        self.draws.set(n);
        n * 32
    }
    fn floor(&self, point: Vec3) -> i32 {
        point[1].wrapping_sub(33)
    }
    fn allocate(&self, bytes: u32, route: Route) -> u32 {
        match (bytes, route) {
            (28, Route::High) => STATE,
            (240, Route::Actor) => MOTION,
            _ => panic!(),
        }
    }
    fn release(&self, key: u32) {
        self.released.set(key);
    }
    fn crowded(&self) -> bool {
        self.crowded.get()
    }
    fn attach(&self) -> u32 {
        LINK
    }
    fn spawn(&self, link: u32, code: u32, motion: Option<Impulse>, bank: u32) {
        assert_eq!((link, bank), (LINK, 1));
        if let Some(impulse) = motion {
            assert_eq!(code & !255, impulse.direction[1] as u32 & !255);
        }
        self.spawn.set(code);
    }
    fn request(&self, code: u8, _: i32, _: Vec3, _: u32) {
        self.request.set(code.into());
    }
    fn split(&self, start: components::Start) {
        assert_eq!(
            (start.source.key(), start.owner, start.selector),
            (SHAPE - 40, OWNER, 255)
        );
        self.split.set(true);
    }
}

fn world(r: Records<'_>) -> World<'_, Log> {
    for i in [0, 16, 32] {
        r.set_u32(IDENTITY + i, 65536);
    }
    r.set_u32(OWNER + ATTACHMENT, LINK);
    r.set_u32(OWNER + DEFINITION, DEF);
    r.set_u8(OWNER + MODE, 2);
    r.set_u32(LINK + 4, SHAPE - 40);
    r.set_u32(LINK + 52, SHAPE);
    r.set_u8(LINK + 57, 2);
    r.set_u32(SHAPE, MODEL);
    r.set_u32(MODEL + 12, 0x02000000);
    r.set_u32(MODEL + 20, ROW);
    r.set_u32(MODEL + 36, LIST);
    World {
        r,
        host: Log::default(),
    }
}

#[test]
fn signed_limits_precede_the_pool_budget_and_attachment_quota() {
    for byte in 0..=u8::MAX {
        let signed = i32::from(byte as i8);
        for n in 0..=256 {
            let demand = if signed > 0 { signed.min(n) } else { n };
            for live in [0, 1, 73, 198, 199, 200, 201] {
                let allowed = (200 - live).min(demand);
                assert_eq!(
                    faces::budget(n as u32, byte as i8, live as u32),
                    allowed as u32
                );
            }
        }
        let count = if byte == 255 { 19 } else { signed };
        assert_eq!(faces::quota(byte, 19, false), count);
        assert_eq!(faces::quota(byte, 19, true), count.div_euclid(2));
    }
    for n in [0, 1, 199, 200, 201, 0x7fff_ffff, 0x8000_0000, u32::MAX] {
        for live in [0, 1, 199, 200, 201, 0x7fff_ffff, 0x8000_0000, u32::MAX] {
            let total = (u64::from(n) + u64::from(live)) as i32;
            assert_eq!(
                faces::budget(n, 0, live),
                if total > 200 {
                    200u32.wrapping_sub(live)
                } else {
                    n
                }
            );
        }
    }
}

#[test]
fn every_signed_scale_narrows_before_the_wrapping_product() {
    fixture(A, 1024, |r| {
        let direction = [-17, 0x7fff_fff0, i32::MIN];
        for magnitude in 0..=u16::MAX {
            let motion = Some(Impulse {
                direction,
                magnitude,
            });
            for policy in [0, 0x200, 0x400, 0x600] {
                r.set_u16(OWNER + POLICY, policy);
                let scale = match policy {
                    0 => (i32::from(magnitude) * 8) as i16,
                    0x400 => (-i32::from(magnitude) * 8) as i16,
                    _ => 0,
                };
                let expected = direction.map(|axis| {
                    let units = i64::from(axis).div_euclid(16);
                    ((units * i64::from(scale)) as i32).div_euclid(256)
                });
                assert_eq!(launch::inherited(r, OWNER, motion), expected);
            }
        }
    });
}

#[test]
fn selection_draws_once_before_picking_the_smaller_set() {
    for n in 1..=256u32 {
        for requested in 0..=n {
            let mut draws = 0;
            let selected = faces::Selection::pick(n, requested, || {
                draws += 1;
                draws * 73 + 211
            });
            assert_eq!(draws, 1 + requested.min(n - requested));
            assert_eq!(
                (0..n).filter(|&i| selected.has(i)).count(),
                requested as usize
            );
        }
    }
    let collisions = faces::Selection::pick(512, 200, || 255);
    for i in 0..480 {
        assert_eq!(collisions.has(i), (255..455).contains(&i));
    }
    let wrapped = faces::Selection::pick(33, 16, || 32);
    for i in 0..33 {
        assert_eq!(wrapped.has(i), i == 32 || i < 15);
    }
}

#[test]
fn triangles_retain_the_duplicate_and_average_after_narrowing() {
    fixture(A, 4096, |r| {
        for n in 0..=u16::MAX {
            for i in 0..4 {
                r.set_u16(PART + 8 * i, if i == 0 { n } else { 0 });
                r.set_u16(PART + 8 * i + 2, 8192);
                r.set_u16(PART + 8 * i + 4, 1);
            }
            assert_eq!(
                faces::center(r, PART, 3),
                [i32::from(n as i16).div_euclid(4) * 16, -131072, 16]
            );
            assert_eq!(packed(r, PART + 24), [0, 8192, 1]);
        }
    });
}

#[test]
fn vertical_motion_uses_narrowed_speed_and_lands_only_below_the_floor() {
    fixture(A, 4096, |r| {
        let rates = [i16::MIN, -257, -1, 0, 1, 255, i16::MAX];
        for gravity in rates {
            for ground in rates {
                for elapsed in [
                    0,
                    1,
                    63,
                    64,
                    255,
                    256,
                    257,
                    65537,
                    0x7fff_ffff,
                    0x8000_0000,
                    u32::MAX,
                ] {
                    for side in [-1, 0, 1] {
                        let y = ground.wrapping_add(side);
                        let mut lanes = [32760, y, -32760, -1234, ground, 4567, 32767, 0, gravity];
                        r.set_u16(A + 164, ground as u16);
                        for (i, &value) in lanes.iter().enumerate() {
                            r.set_u16(MOTION + 2 * i as u32, value as u16);
                        }
                        r.set_u8(MOTION + 18, 128);
                        r.set_u8(MOTION + 19, 127);
                        let landed = components::step(r, A, MOTION, elapsed);
                        assert_eq!(landed, gravity != 0 && y < ground);
                        if landed {
                            lanes[8] = 0;
                        } else if gravity != 0 {
                            let delta = |v: i16, d: i32| {
                                ((i64::from(v) * i64::from(elapsed)) as i32).div_euclid(d) as i16
                            };
                            lanes[4] = lanes[4].wrapping_add(delta(gravity, 256));
                            for i in 0..3 {
                                lanes[i] = lanes[i].wrapping_add(delta(lanes[i + 3], 256));
                            }
                            lanes[6] = lanes[6].wrapping_add(delta(-128, 64));
                            lanes[7] = lanes[7].wrapping_add(delta(127, 64));
                        }
                        for (i, &value) in lanes.iter().enumerate() {
                            assert_eq!(r.u16(MOTION + 2 * i as u32) as i16, value);
                        }
                    }
                }
            }
        }
    });
}

#[test]
fn separate_parts_share_one_spin_and_intersect_only_the_last_255_faces() {
    fixture(0x480000, 0xa0000, |r| {
        let world = world(r);
        r.set_u8(OWNER + PIECE_FLAGS, BREAKUP);
        r.set_u16(OWNER + 120, 4096);
        r.set_u8(OWNER + 124, 100);
        for i in [0, 1] {
            r.set_u8(ROW + 20 * i, 1 + i as u8);
            r.set_u8(ROW + 20 * i + 3, (4 * i) as u8);
            r.set_u8(ROW + 20 * i + 4, 4);
            r.set_u8(ROW + 20 * i + 7, if i == 0 { 63 } else { 191 });
        }
        r.set_u32(LIST, 256);
        for i in 0..256 {
            let cmd = LIST + 4 + 12 * i;
            r.set_u32(cmd, 3 << 8);
            r.set_u32(cmd + 4, if i % 2 == 0 { 0x07020100 } else { 0x07060504 });
        }
        assert!(world.start(OWNER, None) && world.host.split.get());
        assert_eq!(r.u16(OWNER + FINAL_TIMER), 300);
        let actor = Actor::at(A).unwrap();
        world.assemble(
            actor,
            components::Start {
                source: Actor::at(SHAPE - 40).unwrap(),
                owner: OWNER,
                impulse: None,
                selector: 255,
            },
        );
        assert_eq!(components::BYTES, 204);
        assert_eq!(components::draw(r, A), (255, MOTION, A + 168));
        assert_eq!(world.host.draws.get(), 6);
        assert_eq!([18, 19, 38, 39].map(|i| r.u8(MOTION + i)), [2, 2, 8, 8]);
        assert_eq!(r.u32(A + 168), 0xffff_fffe);
        assert_eq!(r.u32(A + 196), u32::MAX);
        r.set_u16(MOTION + 2, (-6i16) as u16);
        assert!(!components::finished(r, actor, 8));
        assert_eq!(r.u32(A + 168), 0x5555_5554);
        r.set_u16(MOTION + 22, (-6i16) as u16);
        assert!(components::finished(r, actor, 8));
        assert_eq!(r.u32(A + 168), 0);
    });
}

#[test]
fn loose_pieces_draw_spin_before_gravity_and_whole_models_draw_it_after() {
    fixture(0x480000, 0xa0000, |r| {
        let world = world(r);
        // A span of 4096 exposes the scripted draws 32, 64, 96 directly
        // as angles. Gravity takes one draw even with its multiplier at zero.
        r.set_u16(OWNER + 120, 4096);
        let piece = world.motion(OWNER, [0; 3], [0; 3]);
        assert_eq!(piece.angles, [32, 64]);
        assert_eq!(world.host.draws.get(), 3);

        world.host.draws.set(0);
        r.set_u8(OWNER + PIECE_FLAGS, WHOLE);
        assert!(world.start(OWNER, None));
        assert_eq!([8, 10].map(|i| r.u16(STATE + i)), [64, 96]);
        assert_eq!(world.host.draws.get(), 3);
    });
}

#[test]
fn whole_models_win_over_parts_and_hold_an_exact_zero_timer() {
    fixture(0x480000, 0xa0000, |r| {
        let world = world(r);
        r.set_u8(OWNER + PIECE_FLAGS, WHOLE | BREAKUP);
        r.set_u32(DEF + 32, 1);
        r.set_u16(OWNER + DURATION, 7);
        r.set_u8(OWNER + SUCCESSOR, 37);
        r.set_u16(OWNER + 120, 4096);
        assert!(world.start(OWNER, None) && !world.host.split.get());
        assert_eq!([8, 10].map(|i| r.u16(STATE + i)), [64, 96]);
        world.update(OWNER, 7);
        world.remove(OWNER);
        assert_eq!((r.u16(STATE + 24), r.u8(OWNER + FLAGS)), (0, 0));
        r.set_u16(STATE + 24, 1);
        world.update(OWNER, 2);
        world.remove(OWNER);
        assert_eq!(world.host.spawn.get() & 255, 37);
        assert_eq!(r.u8(OWNER + FLAGS), REMOVE);
        world.release(OWNER);
        assert_eq!(world.host.released.get(), OWNER);
    });
}

#[test]
fn face_successors_see_recycled_geometry_and_the_final_node_remains_reserved() {
    fixture(0x480000, 0xa0000, |r| {
        let world = world(r);
        r.set_u32(FREE, PART);
        r.set_u32(PART + NEXT, NEXT_PART);
        r.set_u32(COUNT, 2);
        r.set_u16(OWNER + DURATION, 3);
        r.set_u8(OWNER + SUCCESSOR, 19);
        r.set_u32(LIST, 2);
        for i in [0, 1] {
            r.set_u32(LIST + 4 + 12 * i, 3 << 8);
        }
        for i in [28, 32] {
            r.set_u32(MODEL + i, A + 0x2000);
            r.set_u32(A + 0x2004, A + 0x2100);
        }
        assert!(world.start(OWNER, None));
        assert_eq!((r.u32(FREE), r.u32(COUNT)), (NEXT_PART, 3));
        assert_eq!(world.host.draws.get(), 3);
        assert_eq!(r.u16(PART + LIFETIME), 99);
        world.update(OWNER, 99);
        world.remove(OWNER);
        assert_eq!(r.u32(FREE), PART);
        assert_eq!(world.host.request.get(), 19);
    });
}

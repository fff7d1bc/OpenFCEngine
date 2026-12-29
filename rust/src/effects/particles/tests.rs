use super::*;
use crate::{effects::DEFINITION, records::fixture};
use core::cell::Cell;

const OWNER: u32 = 0x490000;
const DEF: u32 = OWNER + 512;
const STORAGE: u32 = OWNER + 0x800;
const CACHE: u32 = OWNER + 0x8000;
const TOTAL: u32 = 0x511c00;

#[derive(Default)]
struct Host {
    pressure: bool,
    fail: u32,
    calls: Cell<u32>,
    draws: Cell<u32>,
    released: Cell<u32>,
}

impl Storage for Host {
    fn allocate(&self, _: u32, route: Route) -> u32 {
        assert!(matches!(route, Route::High));
        let index = self.calls.get() + 1;
        self.calls.set(index);
        if index == self.fail {
            return 0;
        }
        match index {
            1 => OWNER,
            2 => STORAGE,
            3 => CACHE,
            _ => unreachable!(),
        }
    }
    fn free(&self, key: u32) {
        let digit = match key {
            OWNER => 1,
            STORAGE => 2,
            CACHE => 3,
            _ => unreachable!(),
        };
        self.released.set(self.released.get() * 10 + digit);
    }
    fn floor(&self, _: Vec3) -> i32 {
        i32::MIN
    }
}

impl Emitter for Host {
    fn crowded(&self) -> bool {
        self.pressure
    }
    fn secondary(&self) -> u32 {
        self.draws.set(self.draws.get() + 1);
        0
    }
}

#[test]
fn crowding_is_written_back_before_required_storage_fails() {
    fixture(0x480000, 0xa0000, |r| {
        let w = World {
            r,
            host: Host {
                pressure: true,
                fail: 2,
                ..Host::default()
            },
        };
        r.set_u16(DEF + 52, 15);
        r.set_u16(DEF + 54, 900);
        assert_eq!(w.create_cloud(DEF), 0);
        assert_eq!((r.u16(DEF + 52), r.u16(DEF + 54)), (7, 350));
        assert_eq!(w.host.released.get(), 1);
    });
}

#[test]
fn full_cloud_still_takes_a_cell_and_cache_failure_only_changes_repeat_draws() {
    for fail in [0, 3] {
        fixture(0x480000, 0xa0000, |r| {
            let w = World {
                r,
                host: Host {
                    fail,
                    ..Host::default()
                },
            };
            r.set_u16(DEF + 52, 1);
            r.set_u16(DEF + 54, 3);
            r.set_u16(DEF + 56, u16::MAX);
            r.set_u16(DEF + 58, 23);
            r.set_u32(DEF + 32, 65536);
            assert_eq!(w.create_cloud(DEF), OWNER);
            r.set_u32(OWNER + DEFINITION, DEF);
            r.set_u32(TOTAL, 700);
            assert_eq!(w.cloud_method(OWNER, 0), Some(1));
            assert_eq!(r.u16(OWNER + 128), 23);
            assert_eq!(w.host.draws.get(), 2);
            assert_eq!(r.u32(OWNER + 100), STORAGE + 28);
            assert_eq!(r.u32(OWNER + 104), 0);
            r.set_u32(TOTAL, 0);
            assert_eq!(w.cloud_method(OWNER, 1), Some(1));
            assert_eq!(w.host.draws.get(), if fail == 0 { 2 } else { 4 });
            assert_eq!(r.u32(OWNER + 104), STORAGE + 28);
            w.update_clouds(OWNER, 300);
            assert_eq!(r.u32(OWNER + 104), 0);
            assert_eq!(r.u32(OWNER + 100), STORAGE + 28);
            assert_eq!(r.u32(TOTAL), 0);
            assert_eq!(w.cloud_method(OWNER, 10), Some(0));
            assert_eq!(w.host.released.get(), if fail == 0 { 321 } else { 21 });
        });
    }
}

#[test]
fn glow_handles_only_exact_commands_and_integrates_the_new_vertical_speed() {
    fixture(0x480000, 0xa0000, |r| {
        let w = World {
            r,
            host: Host::default(),
        };
        r.set_u16(DEF + 80, 256);
        assert_eq!(w.create_glow(DEF), OWNER);
        for method in 0..=u32::from(u16::MAX) {
            let expected = match method {
                0 | 6 => Some(1),
                1 | 10 => Some(0),
                _ => None,
            };
            assert_eq!(w.glow_method(OWNER, method), expected);
            if method == 0 {
                update_glows(r, OWNER, 16);
                assert_eq!(r.u16(OWNER + 150), 16);
                assert_eq!(r.u32(OWNER + 92), 16);
            }
        }
        for low in 0..=10 {
            assert_eq!(w.glow_method(OWNER, 0x10000 + low), None);
            assert_eq!(w.glow_method(OWNER, 0x80000000 + low), None);
        }
        assert_eq!(w.glow_method(OWNER, u32::MAX), None);
        assert_eq!(w.host.released.get(), 1);
    });
}

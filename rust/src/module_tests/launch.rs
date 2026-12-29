//! Linked histories observe requests before creation. Standalone launch
//! checks instead let the real scheduler publish their synthetic actors.
use crate::mission::State;
use crate::{
    actors::Actor,
    geometry::Vec3,
    records::enter,
    weapons::{
        Launch, Payload, Prediction,
        launch::{self, Guided, Projectile, Spec},
    },
    weapons_ffi::requests::{LIVE, submit, submit_borrowed},
};

type Capture = extern "C" fn(*const core::ffi::c_void) -> u32;
type Draw = extern "C" fn() -> u32;
type Debris = extern "C" fn(u32, *const Vec3, u32);

#[derive(Clone, Copy)]
pub(crate) struct Hooks {
    pub capture: Option<Capture>,
    pub draw: Option<Draw>,
    pub debris: Option<Debris>,
}

static CALLBACKS: State<Hooks> = State::new(Hooks {
    capture: None,
    draw: None,
    debris: None,
});

#[unsafe(no_mangle)]
extern "C" fn fc_test_projectile_hooks(
    capture: Option<Capture>,
    draw: Option<Draw>,
    debris: Option<Debris>,
) {
    CALLBACKS
        .try_with(|h| {
            *h = Hooks {
                capture,
                draw,
                debris,
            }
        })
        .unwrap();
}

pub(crate) fn hooks() -> Hooks {
    CALLBACKS.try_with(|h| *h).unwrap()
}

#[unsafe(no_mangle)]
extern "C" fn fc_test_shot_spec(amount: u32) -> Spec {
    // SAFETY: the test supplies a complete packed amount record.
    unsafe { enter(|r| Spec::load(r, amount)) }
}

#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_launch_debris(model: u32, center: *const Vec3, actor: u32) -> u32 {
    // SAFETY: the test keeps its center readable throughout the call.
    unsafe {
        enter(|r| {
            crate::weapons_ffi::debris(r, model, center.read_unaligned(), Actor::at(actor).unwrap())
        })
    }
}

#[repr(C)]
struct Field {
    amount: u32,
    slot: u32,
    source: u32,
    flags: u32,
    position: *mut Vec3,
}

#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_launch_field(
    field: *const Field,
    mode: u32,
    target: u32,
    point: *const Vec3,
    kind: u8,
    effect: u8,
) -> u32 {
    // SAFETY: the fixture supplies a complete field, readable optional aim
    // and writable muzzle position. Copy all input before updating the shot.
    unsafe {
        enter(|r| {
            let origin = (*field).position;
            let mut launch = Launch {
                amount: (*field).amount,
                descriptor: (*field).slot,
                source: (*field).source,
                flags: (*field).flags,
                origin: origin.read_unaligned(),
            };
            let direction = (!point.is_null()).then(|| point.read_unaligned());
            let payload = match mode {
                0 => Payload::Burst,
                1 | 2 => Payload::Mine {
                    velocity: direction,
                    absolute: mode == 2,
                },
                3 => Payload::Split {
                    target,
                    point: direction,
                    kind,
                    effect,
                },
                _ => panic!("invalid projectile fixture mode"),
            };
            let projectile = launch::prepare(r, &LIVE, &mut launch, payload);
            origin.write_unaligned(launch.origin);
            submit(r, projectile)
        })
    }
}

#[repr(C)]
#[derive(Clone, Copy)]
pub(crate) struct Moving {
    pub(crate) spec: Spec,
    pub(crate) model: u32,
    pub(crate) source: u32,
    pub(crate) target: u32,
    pub(crate) flags: u32,
    pub(crate) options: u32,
    pub(crate) position: *const Vec3,
    pub(crate) direction: *const Vec3,
    pub(crate) operand: u16,
    pub(crate) subtype: u8,
    pub(crate) selector: u8,
    pub(crate) effect: u8,
}

const _: () = {
    use core::mem::{offset_of, size_of};
    assert!(size_of::<Spec>() == 12 && offset_of!(Spec, bands) == 10);
    assert!(size_of::<Moving>() == 56 && offset_of!(Moving, position) == 32);
    assert!(offset_of!(Moving, direction) == 40 && offset_of!(Moving, operand) == 48);
};
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_launch_shot(shot: *const Moving) -> u32 {
    // SAFETY: the C producer supplies a full descriptor and two live
    // triples until return. Snapshot the position now, the direction only
    // after the initial spin draw. Keep no Rust borrow across a callback.
    unsafe {
        enter(|r| {
            let shot = shot.read();
            let guided = Guided {
                target: shot.target,
                direction: [0; 3],
                options: shot.options,
                operand: shot.operand,
                subtype: shot.subtype,
                selector: shot.selector,
                effect: shot.effect,
            };
            let projectile = Projectile::companion(
                r,
                shot.position.read_unaligned(),
                shot.source,
                shot.flags,
                shot.model,
                shot.spec,
                guided,
            );
            submit_borrowed(r, projectile, shot.direction)
        })
    }
}

#[unsafe(no_mangle)]
unsafe extern "C" fn fc_lead_point(
    origin: *const Vec3,
    out: *mut Vec3,
    speed: i32,
    reach: i32,
    target: *const Vec3,
    direction: *const Vec3,
    motion: i32,
) {
    // SAFETY: the caller provides three readable triples and one writable
    // triple. Inputs can overlap the output. Read them all before the store.
    unsafe {
        enter(|r| {
            let args = Prediction {
                origin: origin.read_unaligned(),
                point: target.read_unaligned(),
                direction: direction.read_unaligned(),
                speed,
                reach,
                motion,
            };
            out.write_unaligned(launch::lead(r, args));
        })
    }
}

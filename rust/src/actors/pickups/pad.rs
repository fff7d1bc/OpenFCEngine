//! A supply pad opens on approach. Its clip makes the item available,
//! contact starts a countdown, and the next tick delivers the item.
use super::{
    Actor, Amount, Events, IMMEDIATE, PLAYER, Records, can_use, distance2, highlight, pilots,
    resolve, surface, world_axes,
};
#[cfg(test)]
use crate::animation as playback;
#[cfg(not(test))]
use crate::playback;
use crate::{actors::wreckage::Tick, contacts::Shape};
use playback::{Playback, Start};

const CLIP: u32 = 160;
const PAYLOAD: u32 = 180;
const VALUE: u32 = 186;
const FILTER: u32 = 188;
const MODE: u32 = 189;
const DELAY: u32 = 190;
const REMAINING: u32 = 192;
const AMOUNT: u32 = 196;
const TRIGGER: u32 = 198;
const YAW: u32 = 200;
const TIMER: u32 = 204;
const RECIPIENT: u32 = 208;
pub const ITEM: u32 = 212;
const ITEM_CLIP: u32 = 288;
const FRAME: u32 = 12;
const LATCH: u32 = 160;
const ANIMATIONS: u32 = 16;

const IDLE: u8 = 0;
const OPENING: u8 = 1;
const READY: u8 = 2;
const CLOSING: u8 = 3;
const WAITING: u8 = 4;
const ACTIVE: u8 = 5;
const START: u16 = 400;

fn animations(r: Records<'_>, shape: Shape) -> u32 {
    let model = r.u32(shape.key());
    if model == 0 {
        0
    } else {
        r.u32(model + ANIMATIONS)
    }
}

pub fn initialize(
    r: Records<'_>,
    events: &impl Events,
    pad: Actor,
    definition: u32,
    references: impl FnOnce() -> u32,
) {
    let a = pad.key();
    r.set_u16(a + TRIGGER, r.u16(definition + 42));
    r.set_u8(a + FILTER, r.u8(definition + 37));
    r.set_u16(a + VALUE, r.u16(definition + 38));
    r.set_u32(a + PAYLOAD, r.u32(definition + 44) | IMMEDIATE);
    r.set_u16(a + AMOUNT, r.u16(definition + 52));
    r.set_u16(a + DELAY, r.u16(definition + 50));
    r.set_u8(a + MODE, IDLE);
    r.set_u16(a + TIMER, 0);
    surface(r, events, pad, definition);
    let yaw = r.u16(definition + 48) as i16;
    let base = pad.shape();
    base.set_basis(r, world_axes(r, yaw.into(), 0, 0));
    base.refresh_center(r);
    let clips = animations(r, base);
    Playback(a + CLIP).initialize(r, clips, Start::Forward, 0);

    let link = r.u32(references() + 24);
    let item = Shape::at(a + ITEM);
    item.initialize(r, if link == 0 { 0 } else { r.u32(link) }, 0);
    let clips = animations(r, item);
    if clips != 0 {
        Playback(a + ITEM_CLIP).initialize(r, clips, Start::Forward, 0);
    }
    item.set_origin(r, base.socket(r, 0));
    r.set_u16(a + YAW, 0);
}

fn within(r: Records<'_>, pad: Actor, entrant: Actor, opening: bool) -> bool {
    let radius = if opening {
        (i32::from(r.u16(pad.key() + TRIGGER) as i16) + 1024) << 4
    } else {
        pad.shape().volume_radius(r)
    }
    .wrapping_add(entrant.shape().volume_radius(r));
    let [x, y, z] = pad.shape().center(r);
    let [ox, oy, oz] = entrant.shape().center(r);
    let flat = distance2(x.wrapping_sub(ox), z.wrapping_sub(oz));
    // Both tests use a strict signed comparison, including on overflow.
    flat < radius && distance2(y.wrapping_sub(oy), flat) < radius
}

/// The pair scheduler always continues, even if the pad ignores the actor.
pub fn query(r: Records<'_>, pad: Actor, other: Actor) {
    let a = pad.key();
    let mode = r.u8(a + MODE);
    if !matches!(mode, IDLE | READY)
        || !can_use(
            r,
            r.u8(a + FILTER),
            r.u16(a + VALUE),
            other,
            (mode == READY).into(),
        )
        || !within(r, pad, other, mode == IDLE)
    {
        return;
    }
    if mode == IDLE {
        Playback(a + CLIP).start(r, 1, Start::Forward, 1);
        r.set_u8(a + MODE, OPENING);
    } else {
        r.set_u8(a + MODE, ACTIVE);
        r.set_u16(a + TIMER, START);
        // A proxy with no owner still starts the timer.
        r.set_u32(a + RECIPIENT, resolve(r, other).map_or(0, Actor::key));
    }
}

fn grant(r: Records<'_>, events: &impl Events, pad: Actor) {
    let a = pad.key();
    let amount = Amount::immediate(r.u16(a + AMOUNT) as i16 as i32);
    let recipient = Actor::at(r.u32(a + RECIPIENT));
    amount.award(r, events, recipient, r.u32(a + PAYLOAD));

    let program = r.u32(a + 156);
    if program != 0 && r.u8(program) != 0 && pad.flags(r) & 0x100000 == 0 {
        let number = recipient.map_or(0, |actor| actor.number(r) & 0x7fff);
        events.script(program, number, pad);
    }
    // A script may replace the recipient's class, private data or proxy.
    if let Some(player) = recipient.filter(|p| p.class(r) == PLAYER) {
        r.set_u16(r.u32(player.key() + pilots::BLOCK) + LATCH, 1);
        if let Some(proxy) = Actor::at(r.u32(player.key() + crate::actors::pilots::PROXY)) {
            events.effect(player, proxy);
        }
    }
}

fn countdown(r: Records<'_>, events: &impl Events, pad: Actor, elapsed: u32) {
    let a = pad.key();
    // An unchanged timer (including a zero-delta tick) repeats the grant.
    if r.u16(a + TIMER) == START {
        grant(r, events, pad);
    }
    let remaining = r.u16(a + TIMER).wrapping_sub(elapsed as u16);
    r.set_u16(a + TIMER, remaining);
    if remaining as i16 > 0 {
        return;
    }
    if let Some(player) = Actor::at(r.u32(a + RECIPIENT)).filter(|p| p.class(r) == PLAYER) {
        r.set_u16(r.u32(player.key() + pilots::BLOCK) + LATCH, 0);
        Playback(a + CLIP).start(r, 3, Start::Forward, 1);
        r.set_u8(a + MODE, CLOSING);
    }
}

pub fn visible(r: Records<'_>, pad: Actor) -> bool {
    matches!(r.u8(pad.key() + MODE), READY | ACTIVE)
}

pub fn attributes(r: Records<'_>, pad: Actor) -> u32 {
    highlight(r, r.u8(pad.key() + PAYLOAD))
}

fn spin(r: Records<'_>, pad: Actor, elapsed: u32) {
    let a = pad.key();
    let item = Shape::at(a + ITEM);
    if animations(r, item) != 0 {
        Playback(a + ITEM_CLIP).step(r, None, elapsed, 0);
        playback::bounds(r, item.key(), r.u16(a + ITEM_CLIP + FRAME) as i16 as u32);
    }
    let rate = if r.u8(a + PAYLOAD) & 0xf0 != 0 {
        -16i32
    } else {
        4
    };
    let yaw = r
        .u16(a + YAW)
        .wrapping_add((elapsed as u16).wrapping_mul(rate as u16))
        & 4095;
    r.set_u16(a + YAW, yaw);
    item.set_basis(r, world_axes(r, yaw.into(), 0, 0));
}

fn rearm(r: Records<'_>, a: u32, packet: u32, elapsed: u32) {
    // Only the first six-bit payload after the boundary bit matters here.
    match (packet >> 1) & 63 {
        1 => r.set_u8(a + MODE, READY),
        2 => {
            r.set_u8(a + MODE, WAITING);
            let seconds = r.u16(a + DELAY) as i16;
            if seconds >= 0 {
                r.set_u32(a + REMAINING, seconds as u32 * 300);
            }
        }
        _ => {}
    }
    // A newly scheduled delay consumes this tick. A negative authored
    // delay leaves the pad waiting without consuming its counter.
    if r.u8(a + MODE) != WAITING || (r.u16(a + DELAY) as i16) < 0 {
        return;
    }
    let remaining = r.u32(a + REMAINING).wrapping_sub(elapsed);
    r.set_u32(a + REMAINING, remaining);
    if remaining as i32 <= 0 {
        Playback(a + CLIP).start(r, 0, Start::Forward, 0);
        r.set_u8(a + MODE, IDLE);
    }
}

pub fn update(r: Records<'_>, events: &impl Events, pad: Actor, elapsed: u32, tick: &Tick) {
    let a = pad.key();
    if r.u8(a + MODE) == ACTIVE {
        countdown(r, events, pad, elapsed);
    }
    if visible(r, pad) {
        spin(r, pad, elapsed);
    }
    let packet = Playback(a + CLIP).step(r, Some(pad), elapsed, 0);
    playback::bounds(r, pad.shape().key(), r.u16(a + CLIP + FRAME) as i16 as u32);
    tick.motion(0);
    rearm(r, a, packet, elapsed);
}

#[test]
fn only_first_clip_event_schedules_delay_and_that_tick_counts() {
    crate::records::fixture(0x10000, 512, |r| {
        let a = 0x10000;
        r.set_u16(a + DELAY, 120);
        for event in 0..64 {
            r.set_u8(a + MODE, CLOSING);
            rearm(r, a, 0xffffff81 | (event << 1), 8);
            assert_eq!(
                r.u8(a + MODE),
                match event {
                    1 => READY,
                    2 => WAITING,
                    _ => CLOSING,
                }
            );
        }
        assert_eq!(r.u32(a + REMAINING), 35992);
        for seconds in [-1i16, i16::MIN] {
            r.set_u16(a + DELAY, seconds as u16);
            rearm(r, a, 4, 35993);
            assert_eq!((r.u8(a + MODE), r.u32(a + REMAINING)), (WAITING, 35992));
        }
        r.set_u16(a + DELAY, 0);
        rearm(r, a, 0, 35992);
        assert_eq!(r.u8(a + MODE), IDLE);
        rearm(r, a, 4, 0);
        assert_eq!(r.u8(a + MODE), IDLE);
        r.set_u8(a + MODE, WAITING);
        r.set_u32(a + REMAINING, 0x80000000);
        rearm(r, a, 0, 1);
        assert_eq!(
            (r.u8(a + MODE), r.u32(a + REMAINING)),
            (WAITING, 0x7fffffff)
        );
    });
}

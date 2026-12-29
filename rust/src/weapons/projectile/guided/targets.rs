//! Reacquisition precedes source validation. Companion searches run after
//! validation and can see changes made by each preceding launch and effect.
use super::{
    Actor, Motion, POSITION, PROXY, PROXY_OWNER, Records, SPEED, Vec3, half, normalize, vector,
};
use crate::actors::fields;
use crate::geometry::dot;
use crate::targeting::search::Query;
use crate::weapons::launch::{Guided, Projectile, Spec};
use crate::weapons::projectile::layout::{
    SOURCE,
    shot::{
        ACCELERATION, BLAST, CHILD_EFFECT, GUIDANCE_TICKS, MODE, NOMINAL, OPERAND, OPTIONS, RANGE,
        SELECTOR, STRAIGHT, SUBTYPE, TARGET, TIMER, TRACK,
    },
};

const ENEMY_SCAN: u8 = 255;
const CHILD: u8 = 3;

pub trait Guidance: Motion {
    fn impact(&self, r: Records<'_>, actor: Actor, selector: u8, mask: u16);
    fn find(&self, r: Records<'_>, source: Actor, query: Query) -> Option<Actor>;
    fn nearest(
        &self,
        r: Records<'_>,
        source: Actor,
        exclude: Option<Actor>,
        range: u32,
        cutoff: u32,
    ) -> Option<Actor>;
    fn launch(&self, r: Records<'_>, shot: Projectile) -> Option<Actor>;
    fn animate(&self, r: Records<'_>, shot: Actor, state: u32, amount: u32);
    fn bounds(&self, r: Records<'_>, shot: Actor, frame: i32);
}

fn target(r: Records<'_>, actor: Option<Actor>) -> Option<Actor> {
    Actor::at(r.u32(actor?.key() + TARGET.key))
}

fn select(
    r: Records<'_>,
    world: &impl Guidance,
    shot: Actor,
    previous: Option<Actor>,
    companion: bool,
) -> Option<Actor> {
    let a = shot.key();
    let selector = r.u8(a + SELECTOR);
    let source = Actor::at(r.u32(a + SOURCE.key));
    let range = (half(r, a + RANGE) << 8) as u32;
    if selector != ENEMY_SCAN {
        let query = Query {
            field: selector.into(),
            value: half(r, a + OPERAND) as u32,
            mode: 1,
            range,
            cutoff: 0xffff0000,
            prefer_priority: 0,
        };
        return world.find(r, source.unwrap_or(shot), query);
    }
    let source = source?;
    let owner = if source.class(r) == PROXY {
        Actor::at(r.u32(source.key() + PROXY_OWNER))?
    } else {
        source
    };
    let cutoff = if companion { 40000 } else { u32::MAX };
    world.nearest(r, owner, target(r, previous), range, cutoff)
}

pub(super) fn reacquire(r: Records<'_>, world: &impl Guidance, shot: Actor) {
    let a = shot.key();
    let mask = shot.impact_channels(r);
    world.impact(r, shot, shot.effect_selector(r), mask.into());
    let Some(next) = select(r, world, shot, Some(shot), false) else {
        r.set_u32(a + MODE, STRAIGHT);
        return;
    };
    r.set_u16(a + TIMER, GUIDANCE_TICKS);
    r.set_u32(a + MODE, TRACK);
    r.set_u32(a + TARGET.id, next.id(r));
    r.set_u32(a + TARGET.key, next.key());
    // Reacquisition uses nominal speed before acceleration scales it.
    r.set_u32(a + SPEED, half(r, a + NOMINAL) as u32);
}

fn direction(r: Records<'_>, shot: Actor, target: Actor, lane: usize) -> Option<Vec3> {
    let from = shot.shape().center(r);
    let to = target.shape().center(r);
    let offsets = [[8192, 0, 8192], [-8192, 0, -8192], [0, 8192, 0]];
    let delta =
        core::array::from_fn(|i| to[i].wrapping_sub(from[i]).wrapping_add(offsets[lane][i]));
    let aim = normalize(r, delta);
    (dot(vector(r, shot.key() + fields::FORWARD), aim) > -0xec83).then_some(aim)
}

pub(super) fn split(r: Records<'_>, world: &impl Guidance, shot: Actor) {
    let a = shot.key();
    let spec = Spec {
        rate: r.u16(a + NOMINAL),
        amount: r.u16(a + fields::CONTACT_DAMAGE),
        acceleration: r.u16(a + ACCELERATION),
        reach: r.u16(a + RANGE) << 4,
        spread: (half(r, a + BLAST) >> 4) as u16,
        bands: shot.effect_selector(r),
        channel: 0,
    };
    let mut previous = None;
    for lane in 0..3 {
        // Only the middle child falls back to the preceding child's recipient.
        let exclude = if lane == 0 { Some(shot) } else { previous };
        let candidate = select(r, world, shot, exclude, true)
            .or_else(|| target(r, if lane == 1 { previous } else { Some(shot) }));
        let Some(next) = candidate else {
            break;
        };
        let Some(direction) = direction(r, shot, next, lane) else {
            break;
        };
        let Some(source) = Actor::at(r.u32(a + SOURCE.key)) else {
            break;
        };
        let guided = Guided {
            direction,
            target: next.key(),
            options: r.u32(a + OPTIONS),
            operand: 0,
            subtype: CHILD,
            selector: 0,
            effect: 0,
        };
        let child = Projectile::companion(
            r,
            vector(r, a + POSITION),
            source.key(),
            shot.flags(r),
            r.u32(a + 40),
            spec,
            guided,
        );
        previous = world.launch(r, child);
        if let Some(actor) = previous {
            let code = r.u8(a + CHILD_EFFECT);
            if code != 0 {
                world.effect(actor, code);
            }
        }
    }
    r.set_u8(a + SUBTYPE, CHILD);
}

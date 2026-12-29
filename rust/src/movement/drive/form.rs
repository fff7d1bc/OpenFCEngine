//! Walking and hovering share a reversible blend. The walker switches
//! to hover physics on entry and back to walking only on completion.
use super::{
    Actions, Actor, BLOCKED, Driver, FORM, HEIGHT, HOVER_IDLE, LOST, POSITION, PROXY,
    REQUESTED_FORM, STEERING, Selection, Services, Track, Transition, add, vector,
};
use crate::actors::pilots::{ACTIONS, BLEND, IMPACT_TIME};
use crate::movement::refresh_shape;

const MARKER: u32 = 240;

const DIRECTION: u32 = 192;
pub(super) const DISPLACEMENT: u32 = 224;
pub(super) const MAP_OPEN: u32 = 784;
const MAP_LATCH: u32 = 800;
use crate::camera::GUIDE;

const WALKER: u8 = 0;
const HOVER: u8 = 1;
const FULL: i32 = 1 << 16;

#[repr(C)]
pub struct Motion {
    pub landing_damage: u32,
    pub started_change: bool,
}

pub trait FormServices: Services {
    fn denied(&mut self, body: Actor);
    fn dismiss(&mut self, guide: Actor);
}

impl Driver<'_> {
    fn held(&self) -> Actions {
        Actions(self.r.u32(self.pilot + ACTIONS))
    }

    fn displace(&self) {
        let start = self.pilot + DISPLACEMENT;
        if vector(self.r, start) == [0; 3] {
            return;
        }
        for offset in [0, 4, 8] {
            add(
                self.r,
                self.body.key() + POSITION + offset,
                self.r.u32(start + offset) as i32,
            );
        }
        for offset in [8, 4, 0] {
            self.r.set_u32(start + offset, 0);
        }
    }

    fn request(&self, world: &mut impl FormServices) {
        let p = self.pilot;
        let r = self.r;
        if r.u8(p + DIRECTION) != 0 || r.u32(GUIDE) != 0 || r.u8(p + LOST) != 0 {
            return;
        }
        if r.u8(p + BLOCKED) != 0 {
            world.denied(self.body);
        } else {
            r.set_u8(p + REQUESTED_FORM, HOVER.wrapping_sub(r.u8(p + FORM)));
        }
    }

    fn start(&self, world: &mut impl Services, proxy: Actor) {
        let p = self.pilot;
        let r = self.r;
        // A partial blend always plays backwards. The stored direction
        // is a byte but both clips take a full-width signed request.
        let reverse = r.u32(p + BLEND) != 0;
        let direction = if reverse {
            Selection::Reverse
        } else {
            Selection::Forward
        };
        r.set_u8(p + DIRECTION, if reverse { 255 } else { 1 });
        world.select(Track::Proxy(proxy), 2, direction);
        world.select(Track::Body(self.body), 12, direction);
        if !reverse {
            r.set_u8(p + FORM, HOVER);
            r.set_u16(p + STEERING, 0);
        }
        r.set_u8(p + REQUESTED_FORM, r.u8(p + FORM));
    }

    fn finish(&self, world: &mut impl Services, proxy: Actor, reverse: bool) {
        let p = self.pilot;
        let r = self.r;
        r.set_u32(p + BLEND, if reverse { 0 } else { FULL as u32 });
        r.set_u8(p + DIRECTION, 0);
        world.select(
            Track::Proxy(proxy),
            if reverse { 0 } else { 1 },
            Selection::Forward,
        );
        // Only the hover clip sees the old marker and idle time.
        if !reverse {
            world.select(Track::Body(self.body), 13, Selection::Forward);
        }
        r.set_u16(self.body.key() + MARKER, 0);
        r.set_u16(p + HOVER_IDLE, 0);
        if reverse {
            world.select(Track::Body(self.body), 0, Selection::Forward);
            r.set_u8(p + FORM, WALKER);
            r.set_u8(p + REQUESTED_FORM, WALKER);
            world.follow(self.body, 255);
        }
    }

    fn transform(&self, world: &mut impl Services, proxy: Actor, elapsed: u32, reverse: bool) {
        let p = self.pilot;
        let r = self.r;
        let blend = || r.u32(p + BLEND);
        // Equality still advances both animations. Test the wrapped,
        // signed blend only after applying all elapsed ticks.
        let rate = if reverse { -160 } else { 160 };
        let raw = (blend() as i32).wrapping_add((elapsed as i32).wrapping_mul(rate));
        r.set_u32(p + BLEND, raw as u32);
        if (reverse && raw < 0) || (!reverse && raw > FULL) {
            self.finish(world, proxy, reverse);
        }
        #[cfg(all(feature = "module-tests", not(test)))]
        crate::movement_ffi::observe_shape(self.body, blend());
        refresh_shape(r, self.body, blend() as i32);

        // Truncate before sign extension. Only the difference from the
        // previous lift contributes to the player's world height.
        let lift = ((blend() << 12) as i32) >> 16;
        let height = self.body.key() + HEIGHT;
        let previous = r.u16(height) as i16;
        r.set_u16(height, lift as u16);
        add(
            r,
            self.body.key() + POSITION + 4,
            lift - i32::from(previous),
        );

        let tracks = [Track::Proxy(proxy), Track::Body(self.body)];
        if r.u8(p + DIRECTION) != 0 {
            for track in tracks {
                world.advance(self.body, track, blend(), Transition::Continue);
            }
        }
        world.bounds(proxy, tracks[0].frame(r));
        world.bounds(self.body, tracks[1].frame(r));
        r.set_u32(p + ACTIONS, self.held().during_change().0);
    }

    fn restrict(&self, world: &mut impl FormServices, local: Actions) -> Actions {
        let r = self.r;
        if let Some(guide) = Actor::at(r.u32(GUIDE)) {
            if self.held().map() {
                // A retirement script can still inspect the active guide
                // and change the buttons before Map becomes held.
                world.dismiss(guide);
                r.set_u32(self.pilot + MAP_LATCH, 3);
                r.set_u32(GUIDE, 0);
            }
        } else if r.u16(self.pilot + IMPACT_TIME) as i16 <= 0 && r.u8(self.live() + LOST) == 0 {
            return local;
        }
        r.set_u32(self.pilot + ACTIONS, self.held().view_only().0);
        local.view_only()
    }

    pub fn drive(&self, world: &mut impl FormServices, elapsed: u32, steps: u32) -> Motion {
        let p = self.pilot;
        let r = self.r;
        let proxy = Actor::at(r.u32(self.body.key() + PROXY));
        self.displace();

        // An open map suppresses the local copy. A previous request may
        // still run, and the weapon pass keeps its own held buttons.
        let mut local = self.held().local(r.u8(p + MAP_OPEN) != 0);
        if local.toggle() {
            self.request(world);
        }
        let started_change = r.u8(p + FORM) != r.u8(p + REQUESTED_FORM);
        if started_change {
            self.start(world, proxy.expect("changing player needs a proxy"));
        }
        let direction = r.u8(p + DIRECTION) as i8;
        if direction != 0 {
            self.transform(
                world,
                proxy.expect("changing player needs a proxy"),
                elapsed,
                direction < 0,
            );
            local = local.view_only();
        }
        let actions = self.restrict(world, local).cancel_opposed().0;
        let hover = r.u8(p + FORM) == HOVER;

        // A shape or guide callback can replace the pilot. The entry
        // record chooses the mode and the live record owns the next step.
        #[cfg(all(feature = "module-tests", not(test)))]
        crate::movement_ffi::observe_move(self.body, elapsed, steps, actions, hover);
        let driver = Driver::new(r, self.body);
        let landing_damage = if hover {
            driver.hover(world, elapsed, steps as i32, actions)
        } else {
            driver.walk(world, steps as i32, actions)
        };
        Motion {
            landing_damage,
            started_change,
        }
    }
}

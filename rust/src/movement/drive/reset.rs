//! First life and Assault recovery build the same private collision
//! instance. Held keys and camera selection survive a recovery.
use super::{
    Actor, BLOCKED, Driver, FORM, HEIGHT, HOVER_IDLE, LOST, NORMAL, PROXY, PUSH, Records, STEERING,
    Selection, Services, TRACTION, TURN, Track, VELOCITY, store_vector,
};
use crate::actors::fields;
use crate::actors::pilots::BLEND;
use crate::movement::{COLLIDER, copy_words, refresh_shape};

const CLIP: u32 = 186;
const DELAY: u32 = 194;
const IDLE: u32 = 195;
const MARKER: u32 = 240;
const DISPLACEMENT: u32 = 224;
const RESPAWN: u32 = 792;

pub fn clear_transients(r: Records<'_>, pilot: u32) {
    for offset in [LOST, TRACTION, BLOCKED] {
        r.set_u8(pilot + offset, 0);
    }
    // Blink, protection, shake and the impact countdown.
    for offset in [804, 806, 208, 162] {
        r.set_u16(pilot + offset, 0);
    }
}

impl Driver<'_> {
    fn companion(&self, initialize: impl FnOnce(u32, u32)) {
        let r = self.r;
        let model = self.live() + 680;
        // A single-frame model with one box, immediately after its
        // frame directory. The instance copies the body pose and bounds.
        for i in 0..12 {
            r.set_u32(model + 4 * i, if i == 3 { 0x0801_0001 } else { 0 });
        }
        r.set_u32(model + 56, 0);
        r.set_u32(model + 48, 0);
        r.set_u32(model + 52, model + 60);
        r.set_u32(model + 60, 1);
        r.set_u32(model + 64, 16);
        initialize(self.live() + COLLIDER, model);
        copy_words::<15>(
            r,
            self.body.key() + fields::BASIS,
            self.live() + COLLIDER + 4,
        );
    }

    pub fn reset(&self, world: &mut impl Services, initialize: impl FnOnce(u32, u32)) {
        let r = self.r;
        let actor = self.body.key();
        let pilot = self.pilot;
        r.set_u8(actor + CLIP, 0);
        store_vector(r, pilot + PUSH, [0; 3]);
        store_vector(r, pilot + NORMAL, [0, 65536, 0]);
        r.set_u8(actor + TURN, 0);
        self.set_flags(1);
        r.set_u8(actor + super::MODE, 0);
        r.set_u8(actor + DELAY, 0);
        r.set_u16(actor + MARKER, 0);
        for offset in [RESPAWN, HOVER_IDLE, STEERING] {
            r.set_u16(pilot + offset, 0);
        }
        r.set_u8(actor + IDLE, 0);
        self.companion(initialize);

        // Only byte 1 means hover at spawn. Select the proxy clip using
        // the form visible after the body animation call returns.
        let hover = || r.u8(pilot + FORM) == 1;
        let proxy = || Actor::at(r.u32(actor + PROXY)).expect("player proxy");
        r.set_u16(actor + HEIGHT, if hover() { 4096 } else { 0 });
        r.set_u32(pilot + BLEND, if hover() { 65536 } else { 0 });
        let body = Track::Body(self.body);
        world.select(body, if hover() { 13 } else { 0 }, Selection::Forward);
        world.select(Track::Proxy(proxy()), u8::from(hover()), Selection::Forward);
        let proxy = proxy();
        world.bounds(proxy, Track::Proxy(proxy).frame(r));
        world.bounds(self.body, body.frame(r));
        let blend = r.u32(pilot + BLEND);
        #[cfg(all(feature = "module-tests", not(test)))]
        crate::movement_ffi::observe_shape(self.body, blend);
        refresh_shape(r, self.body, blend as i32);
        store_vector(r, pilot + DISPLACEMENT, [0; 3]);
        store_vector(r, pilot + VELOCITY, [0; 3]);
        clear_transients(r, pilot);
    }
}

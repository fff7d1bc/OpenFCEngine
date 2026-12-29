//! One sample in a trail. Life counts visits. The atlas, fade and
//! velocity clocks advance by elapsed mission time, in different units.
use super::*;
pub(crate) const POSITION: u32 = 4;
pub(crate) const RADIUS: u32 = 16;
const LIFE: u32 = 18;
const STAGE: u32 = 20;
pub(crate) const COLOR: u32 = 21;
pub(crate) const STATUS: u32 = 24;
const VELOCITY: u32 = 28;
const FIRST_FRAME: u32 = 40;
const FRAMES: u32 = 41;
pub(crate) const FRAME: u32 = 42;
const INTERVAL: u32 = 44;
const TIMER: u32 = 46;
const FRAME_TIME: u16 = 75;

fn jitter(draw: u32, amplitude: i32) -> i32 {
    (((draw as i32) >> 20) * amplitude) >> 12
}
fn advance(frame: u8, first: u8, count: u8) -> u8 {
    let next = frame.wrapping_add(1);
    if i16::from(next as i8) >= i16::from(first as i8) + i16::from(count as i8) {
        first
    } else {
        next
    }
}
fn toward(current: u8, delta: i32, goal: u8) -> (u8, bool) {
    let sum = i32::from(current).wrapping_add(delta);
    let pending = if delta > 0 {
        sum < i32::from(goal)
    } else {
        delta < 0 && sum > i32::from(goal)
    };
    (
        if delta == 0 {
            current
        } else if pending {
            sum as u8
        } else {
            goal
        },
        pending,
    )
}
fn damp(velocity: i32, drag: i32) -> i16 {
    (velocity - ((velocity * drag) >> 12)) as i16
}

#[derive(Clone, Copy)]
struct Leaf<'a> {
    r: Records<'a>,
    id: u32,
}
impl Leaf<'_> {
    fn marked(self) -> bool {
        let Self { r, id } = self;
        let life = r.u8(id + LIFE) as i8;
        if life > 0 {
            r.set_u8(id + LIFE, (life - 1) as u8);
            if life == 1 {
                self.mark();
            }
        }
        r.u8(id + STATUS) & 1 != 0
    }
    fn mark(self) {
        let key = self.id + STATUS;
        self.r.set_u8(key, self.r.u8(key) | 1);
    }
    // An overdue frame advances only once. The replacement interval
    // starts from the current visit, without retaining overshoot.
    fn animate(self, ticks: u32) {
        let Self { r, id } = self;
        let timer = r.u16(id + TIMER).wrapping_sub(ticks as u16);
        r.set_u16(id + TIMER, timer);
        if timer as i16 > 0 {
            return;
        }
        r.set_u8(
            id + FRAME,
            advance(r.u8(id + FRAME), r.u8(id + FIRST_FRAME), r.u8(id + FRAMES)),
        );
        r.set_u16(id + TIMER, r.u16(id + INTERVAL));
    }
    fn tint(self, trail: Trail<'_>, stage: u8) {
        for channel in 0..3 {
            self.r.set_u8(
                self.id + COLOR + channel,
                self.r.u8(trail.color(stage, channel)),
            );
        }
    }
    fn fade(self, trail: Trail<'_>, ticks: u32) {
        let Self { r, id } = self;
        let stage = r.u8(id + STAGE);
        if stage >= STAGES {
            return;
        }
        let mut pending = false;
        for channel in 0..3 {
            let delta = signed(r, trail.slope(stage, channel)).wrapping_mul(ticks as i32) >> 8;
            if delta == 0 {
                continue;
            }
            let goal = if stage + 1 == STAGES {
                0
            } else {
                r.u8(trail.color(stage + 1, channel))
            };
            let field = id + COLOR + channel;
            let (value, more) = toward(r.u8(field), delta, goal);
            r.set_u8(field, value);
            pending |= more;
        }
        if !pending {
            r.set_u8(id + STAGE, stage + 1);
            if stage + 1 < STAGES {
                self.tint(trail, stage + 1);
            }
        }
    }
    fn motion(self, trail: Trail<'_>, elapsed: i32) {
        let Self { r, id } = self;
        let acceleration = signed(r, trail.owner + ACCELERATION);
        if acceleration != 0 {
            let delta = acceleration.wrapping_mul(elapsed) >> 12;
            let y = id + VELOCITY + 2;
            r.set_u16(y, r.u16(y).wrapping_add(delta as u16));
        }
        let drag = signed(r, trail.owner + DRAG);
        for axis in 0..3 {
            let speed = id + VELOCITY + 2 * axis;
            let position = id + POSITION + 4 * axis;
            let velocity = damp(signed(r, speed), drag);
            if drag != 0 {
                r.set_u16(speed, velocity as u16);
            }
            let distance = i32::from(velocity).wrapping_mul(elapsed) >> 8;
            r.set_u32(position, r.u32(position).wrapping_add_signed(distance));
        }
    }
    fn update(self, trail: Trail<'_>, host: &impl Services, ticks: u32, growth: i32) {
        self.animate(ticks);
        self.fade(trail, ticks);
        let radius = self.id + RADIUS;
        self.r
            .set_u16(radius, self.r.u16(radius).wrapping_add(growth as u16));
        if trail.has(MOVING) {
            self.motion(trail, (ticks << 4) as i32);
        }
        if trail.has(SPRITES) {
            host.move_sprite(self.r, self.id);
        }
    }
}

impl Trail<'_> {
    // Point effects can change the flow and the shape here. Sample both
    // after notification, before taking the three optional jitter draws.
    fn launch(self, host: &impl Services, leaf: u32, parent: Parent) {
        let Self { r, owner } = self;
        let flow = self.notify(host, 4, leaf + POSITION, 1);
        let flow = if flow != 0 { flow } else { owner + FLOW };
        let axes = if self.local() {
            basis(r, owner + POSE)
        } else {
            parent.axes(r)
        };
        for (i, speed) in model_vector(&axes, packed(r, flow)).into_iter().enumerate() {
            r.set_u16(leaf + VELOCITY + 2 * i as u32, speed as u16);
        }
        if r.u16(owner + JITTER) != 0 {
            for i in 0..3 {
                let draw = host.draw();
                let delta = jitter(draw, signed(r, owner + JITTER));
                let field = leaf + VELOCITY + 2 * i;
                r.set_u16(field, r.u16(field).wrapping_add(delta as u16));
            }
        }
    }
    pub(super) fn spawn(self, host: &impl Services, id: u32, point: Vec3, parent: Parent) {
        let r = self.r;
        r.set_u16(id + STATUS, 0);
        store_vector(r, id + POSITION, point);
        r.set_u16(id + RADIUS, r.u16(self.owner + WIDTH));
        r.set_u8(id + STAGE, 0);
        Leaf { r, id }.tint(self, 0);
        r.set_u8(id + LIFE, 0);
        if (r.u8(self.owner + TEXTURE) as i8) < 0 {
            r.set_u8(id + FRAMES, 4);
            r.set_u8(id + FIRST_FRAME, 1);
            r.set_u16(id + INTERVAL, FRAME_TIME);
            r.set_u8(id + FRAME, 1);
            r.set_u16(id + TIMER, FRAME_TIME);
        }
        if self.has(MOVING) {
            self.launch(host, id, parent);
        }
        if self.has(SPRITES) {
            host.spawn_sprite(r, id);
        }
    }
    pub(super) fn age(self, host: &impl Services, ticks: u32, growth: i32) {
        let r = self.r;
        let mut previous = 0;
        let mut id = self.head();
        let mut previous_stage = STAGES;
        let mut retire_tail = false;
        while id != 0 {
            let next = r.u32(id);
            let sample = Leaf { r, id };
            retire_tail |= sample.marked();
            sample.update(self, host, ticks, growth);
            if retire_tail
                || u16::from(previous_stage) + u16::from(r.u8(id + STAGE)) == 2 * u16::from(STAGES)
            {
                if self.has(SPRITES) {
                    host.release_sprite(r, id);
                }
                self.pool().give_back(r, previous, id);
                if self.head() == 0 && self.has(RETIRE_EMPTY) {
                    self.retire();
                    return;
                }
            } else {
                // Floor contact starts draining on the *next* visit.
                if self.has(CHECK_FLOOR) {
                    let height = host.floor(r, id + POSITION);
                    if (r.u32(id + POSITION + 4) as i32) < height {
                        sample.mark();
                    }
                }
                previous = id;
            }
            // A discarded neighbor still supplies its color stage.
            previous_stage = r.u8(id + STAGE);
            id = next;
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn jitter_and_resistance_keep_the_signed_high_bits() {
        for amplitude in i16::MIN..=i16::MAX {
            for draw in [
                0u32,
                1,
                1 << 20,
                0x7fff_ffff,
                0x8000_0000,
                0x800f_ffff,
                u32::MAX,
            ] {
                let whole = i64::from(draw as i32).div_euclid(1 << 20);
                assert_eq!(
                    i64::from(jitter(draw, amplitude.into())),
                    (whole * i64::from(amplitude)).div_euclid(4096)
                );
            }
            for drag in [i16::MIN, -3, 0, 9, 4096, i16::MAX] {
                let v = i64::from(amplitude);
                assert_eq!(
                    damp(amplitude.into(), drag.into()),
                    (v - (v * i64::from(drag)).div_euclid(4096)) as i16
                );
            }
        }
    }
    #[test]
    fn atlas_frames_use_a_signed_comparison_after_wrap() {
        assert_eq!(advance(4, 1, 4), 1);
        assert_eq!(advance(127, 122, 10), 128);
        assert_eq!(advance(255, 255, 1), 255);
    }
    #[test]
    fn colors_stop_on_arrival_and_wait_only_for_nonzero_motion() {
        assert_eq!(toward(240, -2, 32), (238, true));
        assert_eq!(toward(34, -2, 32), (32, false));
        assert_eq!(toward(37, 44, 55), (55, false));
        assert_eq!(toward(22, 0, 5), (22, false));
    }
}

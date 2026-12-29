//! The event thread publishes small changes. The main thread takes
//! pending transitions together, then samples held inputs separately
//! after reconciling attached controllers and resetting the active one.
pub(crate) const BUTTON_COUNT: u8 = 26;

#[derive(Clone, Copy)]
pub(crate) enum Change {
    Added,
    Remove(u32),
    Remap(u32),
    Axis(u32, u8, i16),
    Button(u32, u8, bool),
    Focus(u32, bool),
    Moved(u32, f32, f32),
}

#[derive(Clone, Copy, Debug, Default)]
pub(crate) struct Sample {
    pub axes: [i16; 6],
    pub buttons: u32,
}

#[derive(Clone, Copy, Default)]
pub(crate) struct Pending {
    pub removed: bool,
    pub rescan: bool,
    pub reset: bool,
    pub refresh: bool,
    pub other_input: bool,
    pub other_reset: bool,
    pub mouse: Option<(f32, f32)>,
}
#[derive(Default)]
pub(crate) struct Watch {
    pub window: u32,
    pub focused: bool,
    pub instance: u32,
    pub sample: Sample,
    pub pending: Pending,
}
impl Watch {
    pub fn clear(&mut self) {
        self.instance = 0;
        self.pending.removed = false;
        self.sample = Sample::default();
    }
    pub fn publish(&self) -> bool {
        self.focused && !self.pending.removed && !self.pending.reset
    }
    pub fn observe(&mut self, change: Change) {
        let p = &mut self.pending;
        match change {
            Change::Added => p.rescan = true,
            Change::Remove(id) => {
                p.rescan = true;
                p.removed |= id == self.instance;
            }
            Change::Remap(id) => {
                p.rescan = true;
                if id == self.instance {
                    p.reset = true;
                    p.refresh = true
                } else {
                    p.other_reset = true
                }
            }
            Change::Axis(id, axis, value) if usize::from(axis) < self.sample.axes.len() => {
                if id == self.instance {
                    self.sample.axes[usize::from(axis)] = value
                } else {
                    p.other_input = true
                }
            }
            Change::Button(id, button, down) if button < BUTTON_COUNT => {
                if id != self.instance {
                    p.other_input = true
                } else if down {
                    self.sample.buttons |= 1 << button
                } else {
                    self.sample.buttons &= !(1 << button)
                }
            }
            Change::Focus(w, focused) if w == self.window => {
                self.focused = focused;
                p.reset = true;
                p.refresh |= focused;
            }
            Change::Moved(w, x, y) if w == self.window => p.mouse = Some((x, y)),
            _ => {}
        }
    }
}

/// Sharing is based on dispatched edges. The gamepad might already
/// have queued another transition that has not reached the host yet.
#[derive(Default, Copy, Clone)]
pub(crate) struct Sources(u8);
impl Sources {
    pub const EMPTY: Self = Self(0);
    pub fn consume(&mut self, pad: bool, down: bool, held: bool, click: bool) -> bool {
        if !held {
            self.0 = 0
        }
        let source = if pad { 2 } else { 1 };
        if down {
            self.0 |= source;
            click && held
        } else {
            self.0 &= !source;
            self.0 != 0
        }
    }
}

#[derive(Default)]
pub(crate) struct Pointer {
    x: f64,
    y: f64,
    // Click at the last visible position. A mouse can land between
    // window points, while the stick only publishes whole-point moves.
    displayed: (f32, f32),
}
impl Pointer {
    pub fn centered(w: i32, h: i32) -> Self {
        Self {
            x: f64::from(w) / 2.,
            y: f64::from(h) / 2.,
            displayed: ((w / 2) as f32, (h / 2) as f32),
        }
    }
    pub fn from_mouse((x, y): (f32, f32)) -> Self {
        // Keep the stick's existing whole-point starting position.
        Self {
            x: f64::from(x as i32),
            y: f64::from(y as i32),
            displayed: (x, y),
        }
    }
    pub fn click(&self) -> (f32, f32) {
        self.displayed
    }
    pub fn position(&self) -> (i32, i32) {
        (self.x as i32, self.y as i32)
    }
    pub fn advance(
        &mut self,
        size: (i32, i32),
        direction: [i8; 2],
        elapsed: u32,
    ) -> Option<(i32, i32)> {
        let (w, h) = size;
        let old = self.position();
        let [mut x, mut y] = direction.map(f64::from);
        if x != 0. && y != 0. {
            // Retain the original rounded factor so a long diagonal
            // crosses the same pixel boundaries.
            const DIAGONAL: f64 = 0.707_106_781_186_547_5;
            x *= DIAGONAL;
            y *= DIAGONAL;
        }
        let step = (f64::from(w) * 0.75).min(f64::from(h)) * 0.625 * f64::from(elapsed) / 1000.;
        self.x = (self.x + x * step).clamp(0., f64::from(w.saturating_sub(1).max(0)));
        self.y = (self.y + y * step).clamp(0., f64::from(h.saturating_sub(1).max(0)));
        let next = self.position();
        if next == old {
            return None;
        }
        self.displayed = (next.0 as f32, next.1 as f32);
        Some(old)
    }
}

/// The device index may change at any disconnect. Derive a cycle and
/// ordinal from a single list of current attachment IDs, with Auto (0)
/// before the first and after the last.
#[derive(Default, Debug, PartialEq, Eq)]
pub(crate) struct Devices {
    pub count: i32,
    pub ordinal: i32,
    pub previous: u32,
    pub next: u32,
    pub at: u32,
}
impl Devices {
    pub fn read(ids: &[u32], target: u32, ordinal: i32) -> Self {
        let mut d = Self::default();
        let mut last = 0;
        for &id in ids {
            d.count += 1;
            if d.count == ordinal {
                d.at = id
            }
            if id == target {
                d.ordinal = d.count;
                d.previous = last
            }
            if last == target {
                d.next = id
            }
            last = id;
        }
        if target == 0 {
            d.previous = last
        }
        d
    }
}

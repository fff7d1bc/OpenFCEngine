//! Reconcile hotplug and focus before publishing one sample. A mode
//! change discards stale synthetic presses but leaves physical events
//! and all releases in queue order.
use super::*;

impl Adapter {
    pub(super) fn connected(&self) -> bool {
        self.device.as_ref().is_some_and(Controller::connected)
    }
    pub(super) fn open(&mut self, options: &Options) {
        if self.device.is_some() {
            return;
        }
        self.scanned = ticks();
        let Some(device) = Controller::select(options.choice) else {
            return;
        };
        self.id = device.id();
        inbox(|w| w.instance = self.id);
        self.held.gate = Gate::Wait;
        device.seed();
        options.log("attached", &device);
        self.device = Some(device);
        if options.choice == 0 {
            self.standby(options)
        }
    }
    pub(super) fn close(&mut self) {
        self.others.clear();
        inbox(Watch::clear);
        self.id = 0;
        self.device = None;
        self.held.navigate = false;
    }
    fn standby(&mut self, options: &Options) {
        self.others.retain(|p| {
            let connected = p.device.connected();
            if !connected {
                crate::log!("controller connection=standby-lost instance={}", p.id)
            }
            connected
        });
        gamepad::enumerate(|ids| {
            for &id in ids {
                if id == self.id || self.others.iter().any(|p| p.id == id) {
                    continue;
                }
                let Some(device) = Controller::open(id) else {
                    continue;
                };
                if self.others.try_reserve(1).is_err() {
                    continue;
                }
                options.log("standby", &device);
                // New arrivals have first choice on a simultaneous press.
                self.others.insert(
                    0,
                    Standby {
                        device,
                        id,
                        ready: false,
                    },
                );
            }
        });
    }
    fn follow(&mut self, options: &Options, idle: bool, reset: bool) -> bool {
        let eligible = idle || self.held.gate == Gate::Wait;
        let mut next = None;
        for (i, p) in self.others.iter_mut().enumerate() {
            let frame = options.sample(self.mode, p.device.sample());
            if reset {
                p.ready = false
            }
            let activity = frame.activity(Held::default(), self.mode, false);
            if activity.deliberate {
                if p.ready && eligible && next.is_none() {
                    next = Some(i)
                }
                // Never delay an old press until the active device goes idle.
                p.ready = false;
            } else if activity.idle {
                p.ready = true
            }
        }
        let Some(i) = next else { return false };
        if !self.others[i].device.connected() {
            return false;
        }
        self.release();
        gamepad::discard_presses();
        let active = self.device.as_mut().unwrap();
        let other = &mut self.others[i];
        mem::swap(active, &mut other.device);
        mem::swap(&mut self.id, &mut other.id);
        inbox(|w| w.instance = self.id);
        other.ready = idle;
        // A standby device has already demonstrated neutral input.
        self.held.gate = Gate::Armed;
        active.seed();
        options.log("active", active);
        true
    }

    fn set_keys(&mut self, keys: Keys) {
        for (i, word) in self.keys.0.iter_mut().enumerate() {
            let mut changed = *word ^ keys.0[i];
            while changed != 0 {
                let bit = changed.trailing_zeros();
                let mask = 1 << bit;
                // Retry a transition on the next sample if SDL filtered it.
                if events::key(self.window_id, i as u32 * 64 + bit, keys.0[i] & mask != 0) {
                    *word ^= mask
                }
                changed &= !mask;
            }
        }
    }
    fn set_click(&mut self, down: bool) {
        if down != self.click && events::click(self.window_id, self.pointer.position(), down) {
            self.click = down
        }
    }
    pub(super) fn release(&mut self) {
        self.actions = 0;
        self.set_keys(Keys::default());
        self.set_click(false);
        self.held = Held {
            gate: self.held.gate,
            navigate: self.held.navigate,
            ..Held::default()
        };
    }
    pub(super) fn disarm(&mut self) {
        self.release();
        gamepad::discard_presses();
        self.held.gate = Gate::Wait;
        for p in &mut self.others {
            p.ready = false
        }
    }
    fn move_pointer(&mut self, elapsed: u32) {
        if elapsed == 0 || self.held.left == [0, 0] {
            return;
        }
        let (mut width, mut height) = (0, 0);
        // SAFETY: the desktop retains this window throughout the visit.
        unsafe { SDL_GetWindowSize(self.window, &mut width, &mut height) };
        if let Some(old) = self
            .pointer
            .advance((width, height), self.held.left, elapsed)
        {
            // SAFETY: SDL copies coordinates synchronously on this same thread.
            unsafe { events::motion(self.window, self.window_id, self.pointer.position(), old) }
        }
    }
    fn deliver(&mut self, output: Output, elapsed: u32) {
        let keys = match output {
            Output::Idle => return,
            Output::Release => return self.release(),
            Output::Movement(actions) => {
                self.actions = actions;
                return;
            }
            Output::Direct(keys, actions) => {
                self.actions = actions;
                keys
            }
            Output::Menu(keys, click) => {
                self.move_pointer(elapsed);
                self.set_click(click);
                keys
            }
            Output::Keyboard(keys) => keys,
        };
        self.set_keys(keys)
    }
    pub(super) fn pump(&mut self, options: &Options, mode: Mode, begin: bool) {
        gamepad::update();
        let (mut pending, focused) = inbox(|w| (mem::take(&mut w.pending), w.focused));
        if let Some((x, y)) = pending.mouse {
            self.pointer = Pointer(x.into(), y.into())
        }
        if pending.reset {
            self.held.gate = Gate::Wait;
            gamepad::discard_presses()
        }
        if pending.removed || (self.device.is_some() && !self.connected()) {
            crate::log!("controller connection=lost device={}", options.selection());
            self.disarm();
            self.close()
        }
        // Only Auto scans for substitutes after a disconnect. Keep the
        // periodic scan as a fallback for missed connection events.
        if options.choice == 0
            && (pending.rescan || pending.removed || ticks().wrapping_sub(self.scanned) >= 1000)
        {
            self.scanned = ticks();
            if self.device.is_none() {
                self.open(options)
            } else {
                self.standby(options)
            }
            pending.other_input = true;
        }
        if pending.refresh
            && let Some(device) = &self.device
        {
            device.seed()
        }
        let mut frame = options.sample(mode, inbox(|w| w.sample));
        let now = ticks();
        let elapsed = now.wrapping_sub(self.last).min(50) as u32;
        self.last = now;
        let activity = frame.activity(self.held, self.mode, begin);
        if mode != self.mode || begin {
            self.disarm();
            self.mode = mode;
            self.held.gate = activity.gate;
            pending.reset = true;
            if mode == Mode::Setup {
                self.held.navigate = true
            }
        }
        if !focused || self.device.is_none() || mode == Mode::Off {
            self.release();
            self.held.gate = Gate::Wait;
            return;
        }
        if !self.others.is_empty()
            && (pending.other_input || pending.reset || self.held.gate != Gate::Armed)
            && self.follow(options, activity.idle, pending.reset || pending.other_reset)
        {
            frame = options.sample(mode, inbox(|w| w.sample));
        }
        let output = self.held.dispatch(frame, activity.idle);
        self.deliver(output, elapsed)
    }
}

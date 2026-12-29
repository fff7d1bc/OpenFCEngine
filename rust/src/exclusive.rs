//! A subsystem with one synchronous owner. No stacked callback can keep
//! the outer operation's mutable access while reacquiring the same state.
use core::cell::UnsafeCell;
use core::sync::atomic::{AtomicBool, Ordering};

/// A short, exclusive operation on engine state. The engine is
/// single-threaded, but host operations can synchronously call back into
/// the simulation. Never hold this gate while invoking such an operation.
pub struct State<T> {
    held: AtomicBool,
    value: UnsafeCell<T>,
}

// SAFETY: try_with serializes all access to value. T must itself be
// transferable, and the closure cannot return a borrow of the stored value.
unsafe impl<T: Send> Sync for State<T> {}

impl<T> State<T> {
    pub const fn new(value: T) -> Self {
        Self {
            held: AtomicBool::new(false),
            value: UnsafeCell::new(value),
        }
    }

    pub fn try_with<R>(&self, f: impl FnOnce(&mut T) -> R) -> Option<R> {
        if self.held.swap(true, Ordering::Acquire) {
            return None;
        }
        // SAFETY: a successful acquisition excludes all other borrowers.
        // On panic the player aborts rather than unwinding into the host.
        let result = f(unsafe { &mut *self.value.get() });
        self.held.store(false, Ordering::Release);
        Some(result)
    }
}

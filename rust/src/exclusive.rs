//! A host call can re-enter the simulation on the same thread. A callback
//! waiting for its caller to release the state would deadlock. Finish the
//! borrow before calling out if the callback needs the same state.
use core::cell::UnsafeCell;
use core::sync::atomic::{AtomicBool, Ordering};

/// `try_with` returns `None` immediately if the state is busy. The audio
/// callback and archive worker use separate locks or signals to order access.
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

#[test]
fn nested_access_fails_without_releasing_the_outer_borrow() {
    let state = State::new(0);
    state
        .try_with(|count| {
            for _ in 0..2 {
                assert_eq!(state.try_with(|_| ()), None);
                *count += 1;
            }
        })
        .unwrap();
    assert_eq!(state.try_with(|count| *count), Some(2));
}

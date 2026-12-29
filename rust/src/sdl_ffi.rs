//! SDL thread and clock primitives. The host opens the device after
//! publishing a lock. It must join all callback threads before retirement.
use crate::exclusive::State;
use core::{
    ffi::c_void,
    ptr,
    sync::atomic::{AtomicPtr, Ordering},
};

pub(crate) mod callbacks;
pub(crate) mod canvas;
pub(crate) mod events;
pub(crate) mod gamepad;
pub(crate) mod gpu;
pub(crate) mod monitor;
pub(crate) mod placement;
pub(crate) mod runtime;
pub(crate) mod screen;
pub(crate) mod video;
pub(crate) mod window;
unsafe extern "C" {
    fn SDL_CreateMutex() -> *mut c_void;
    fn SDL_DestroyMutex(mutex: *mut c_void);
    fn SDL_LockMutex(mutex: *mut c_void);
    fn SDL_UnlockMutex(mutex: *mut c_void);
    fn SDL_GetPerformanceCounter() -> u64;
    fn SDL_GetPerformanceFrequency() -> u64;
    fn SDL_GetTicks() -> u64;
    fn SDL_Delay(ms: u32);
}

pub fn counter() -> u64 {
    // SAFETY: SDL clock reads take no arguments and are thread-safe.
    unsafe { SDL_GetPerformanceCounter() }
}
pub fn clock() -> (u64, u64) {
    // SAFETY: the two readings use the same SDL performance counter.
    (counter(), unsafe { SDL_GetPerformanceFrequency() })
}
pub(crate) fn ticks() -> u64 {
    // SAFETY: SDL returns a millisecond count by value.
    unsafe { SDL_GetTicks() }
}

pub(crate) fn delay(ms: u32) {
    // SAFETY: SDL takes a millisecond count by value.
    unsafe { SDL_Delay(ms) }
}

pub struct Shared<T> {
    mutex: AtomicPtr<c_void>,
    value: State<T>,
}
impl<T> Shared<T> {
    pub const fn new(value: T) -> Self {
        Self {
            mutex: AtomicPtr::new(ptr::null_mut()),
            value: State::new(value),
        }
    }
    pub fn open(&self) -> bool {
        if !self.mutex.load(Ordering::Acquire).is_null() {
            return true;
        }
        // SAFETY: a fresh SDL mutex is unowned. Publish only one handle.
        let handle = unsafe { SDL_CreateMutex() };
        if handle.is_null() {
            return false;
        }
        if self
            .mutex
            .compare_exchange(ptr::null_mut(), handle, Ordering::AcqRel, Ordering::Acquire)
            .is_err()
        {
            // SAFETY: the unused handle was never visible to another thread.
            unsafe { SDL_DestroyMutex(handle) }
        }
        true
    }
    pub fn with<R>(&self, f: impl FnOnce(&mut T) -> R) -> Option<R> {
        let handle = self.mutex.load(Ordering::Acquire);
        if handle.is_null() {
            return None;
        }
        // SAFETY: close requires all users to have joined. SDL mutexes are
        // recursive, so State also rejects a nested borrow on this thread.
        unsafe { SDL_LockMutex(handle) };
        let out = self.value.try_with(f);
        unsafe { SDL_UnlockMutex(handle) };
        out
    }
    /// # Safety
    /// All threads that could be in open or with must have exited. No new
    /// accesses may begin until this operation has returned.
    pub unsafe fn close(&self) {
        let handle = self.mutex.swap(ptr::null_mut(), Ordering::AcqRel);
        if !handle.is_null() {
            // SAFETY: joined users cannot still hold or wait for this lock.
            unsafe { SDL_DestroyMutex(handle) };
        }
    }
}

//! The browser keeps the original read pin. A rewind beyond the cache
//! starts a fresh player with the same input and all notes so far.
use super::{
    Destination, Details, Edits, Request, Speed,
    playback::Shared,
    process::{FAILED, STOPPED},
};

impl Shared {
    fn prepare(&mut self, original: &Details, edits: &Edits, request: Request) -> bool {
        let Some(pending) = edits.pending() else {
            return false;
        };
        self.request = Request {
            prior: edits.count,
            ..request
        };
        self.details.ticks = original.ticks;
        self.details.elapsed = original.elapsed;
        self.details.custom_bytes = original.custom_bytes;
        self.details.count = original.count;
        self.details.total = original.total;
        self.details.marks.copy_from_slice(&original.marks);
        // Only the prefix up to count is ever read. Reset the returned
        // changes, preserving the earliest divergence across rewinds.
        self.edits.count = 0;
        self.edits.drift = edits.drift;
        self.details.merge(pending)
    }
}

/// The owner has exclusive use of the mapped payload between children.
/// The OS runner waits for exit and collects edits even on a failed seek.
/// Never borrow the mapping across that handoff.
pub(super) unsafe fn run(
    shared: *mut Shared,
    original: &Details,
    selected: u32,
    edits: &mut Edits,
    mut child: impl FnMut(u32, &mut Edits) -> i32,
) -> i32 {
    let Some(initial) = Destination::start(original, selected) else {
        return FAILED;
    };
    let mut seek = initial.point.tick;
    let mut request = Request {
        selected,
        rate: Speed::Normal as u32,
        ..Request::default()
    };
    loop {
        // SAFETY: the previous process has exited. The mapping is
        // disjoint from the browser's immutable details and edit list.
        if !unsafe { (*shared).prepare(original, edits, request) } {
            return FAILED;
        }
        // SAFETY: the caller keeps the channel and context alive and
        // the next player is now the sole writer until it returns.
        let status = child(seek, edits);
        if status != STOPPED {
            return status;
        }
        // SAFETY: the owner has regained exclusive access to the payload.
        let result = unsafe { &*shared };
        request = result.request;
        if request.back == 0 {
            return STOPPED;
        }
        let Some((_, destination)) = request.decode(&result.details) else {
            return FAILED;
        };
        seek = destination.point.tick;
    }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_review_children(
    shared: *mut Shared,
    original: &Details,
    selected: u32,
    edits: &mut Edits,
    context: *mut super::c_void,
    child: unsafe extern "C" fn(*mut super::c_void, u32, &mut Edits) -> i32,
) -> i32 {
    // SAFETY: the desktop fixture supplies the sole mapped payload and
    // returns from each scripted child before another visit starts.
    unsafe {
        run(shared, original, selected, edits, |seek, marks| {
            child(context, seek, marks)
        })
    }
}

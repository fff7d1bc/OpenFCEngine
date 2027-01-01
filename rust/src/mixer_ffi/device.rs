//! SDL holds the stream lock while the callback borrows the output buffers
//! and acquires the mixer mutex. The game thread must release that mutex
//! before locking the stream or joining the callback at shutdown.
use super::{AtomicBool, AtomicI32, Relaxed, State, sdl};
use crate::mixer::device::{Device, Frame, Output};

unsafe extern "C" {
    fn fc_audio_device_open(
        rate: i32,
        request: extern "C" fn(i32, i32) -> u32,
        measure: i32,
    ) -> i32;
    fn fc_audio_device_close();
    fn fc_movie_audio_read(pcm: *mut Frame, bytes: i32) -> i32;
    fn fc_audio_submit(pcm: *const Frame, bytes: i32) -> i32;
}

pub(super) struct Stats {
    pub frames: i32,
    pub longest_ms: i32,
    pub late_callbacks: i32,
}
static FRAMES: AtomicI32 = AtomicI32::new(0);
static LONGEST_MS: AtomicI32 = AtomicI32::new(0);
static LATE_CALLBACKS: AtomicI32 = AtomicI32::new(0);
static SILENT: AtomicBool = AtomicBool::new(false);

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_test_audio_frames() -> i32 {
    stats().frames
}

pub(super) fn stats() -> Stats {
    Stats {
        frames: FRAMES.load(Relaxed),
        longest_ms: LONGEST_MS.load(Relaxed),
        late_callbacks: LATE_CALLBACKS.load(Relaxed),
    }
}

pub(crate) fn silence(silent: bool) {
    SILENT.store(silent, Relaxed);
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_watch_silence(silent: i32) {
    silence(silent != 0);
}

#[cfg(feature = "module-tests")]
type Probe = unsafe extern "C" fn(i32, *mut i16, i32, i32);

struct Stream {
    measure: bool,
    #[cfg(feature = "module-tests")]
    probe: Option<Probe>,
}

impl Output for Stream {
    fn mix(&mut self, first: usize, pcm: &mut [Frame], reset: bool) {
        #[cfg(feature = "module-tests")]
        if let Some(probe) = self.probe {
            // SAFETY: the fixture supplies this mixer through device close
            // and borrows only the supplied block during the callback.
            unsafe {
                probe(
                    first as i32,
                    pcm.as_mut_ptr().cast(),
                    pcm.len() as i32,
                    reset.into(),
                )
            }
        } else {
            super::fill(first, pcm, reset);
        }
        #[cfg(not(feature = "module-tests"))]
        super::fill(first, pcm, reset);
        if self.measure {
            FRAMES.fetch_add(pcm.len() as i32, Relaxed);
        }
    }

    fn replace(&self, pcm: &mut [Frame]) -> usize {
        // SAFETY: the stream lock pins the movie converter. SDL writes at
        // most this many bytes and retains no references to the block.
        let bytes = size_of_val(pcm);
        let got = unsafe { fc_movie_audio_read(pcm.as_mut_ptr(), bytes as i32) }
            .clamp(0, bytes as i32) as usize;
        // SAFETY: i16 has no invalid representation or padding. Clear the
        // unread suffix even on a short read at a sub-frame boundary.
        let buffer =
            unsafe { core::slice::from_raw_parts_mut(pcm.as_mut_ptr().cast::<u8>(), bytes) };
        buffer[got..].fill(0);
        got / size_of::<Frame>()
    }

    fn silent(&self) -> bool {
        SILENT.load(Relaxed)
    }
    fn submit(&mut self, pcm: &[Frame]) -> bool {
        // SAFETY: SDL copies this input before returning from the call.
        unsafe { fc_audio_submit(pcm.as_ptr(), size_of_val(pcm) as i32) != 0 }
    }
}

static DEVICE: State<(Device, Option<Stream>)> = State::new((Device::new(), None));

extern "C" fn request(needed: i32, movie: i32) -> u32 {
    DEVICE
        .try_with(|(device, stream)| {
            let Some(stream) = stream else { return 0 };
            if stream.measure
                && let Some(gap) = device.gap(sdl::ticks())
            {
                LONGEST_MS.fetch_max(gap, Relaxed);
                if gap > 50 {
                    LATE_CALLBACKS.fetch_add(1, Relaxed);
                }
            }
            device.supply(needed, movie != 0, stream)
        })
        .unwrap_or(0)
}

fn start(rate: i32, stream: Stream) -> bool {
    let measure = stream.measure;
    if rate <= 0
        || DEVICE.try_with(|(device, owner)| {
            if owner.is_some() {
                return false;
            }
            device.start();
            *owner = Some(stream);
            FRAMES.store(0, Relaxed);
            LONGEST_MS.store(0, Relaxed);
            LATE_CALLBACKS.store(0, Relaxed);
            true
        }) != Some(true)
    {
        return false;
    }
    // SAFETY: callback state is ready before SDL starts, and any failed
    // open has already stopped its callback when this call returns.
    let ok = unsafe { fc_audio_device_open(rate, request, measure.into()) != 0 };
    if !ok {
        DEVICE.try_with(|(_, owner)| *owner = None);
    }
    ok
}

pub(super) fn open(rate: i32, measure: bool) -> bool {
    start(
        rate,
        Stream {
            measure,
            #[cfg(feature = "module-tests")]
            probe: None,
        },
    )
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
extern "C" fn fc_test_audio_open(rate: i32, probe: Option<Probe>, measure: i32) -> i32 {
    (probe.is_some()
        && start(
            rate,
            Stream {
                measure: measure != 0,
                probe,
            },
        ))
    .into()
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "fc_test_audio_close"))]
pub(super) extern "C" fn close() {
    // SAFETY: the main thread holds neither the callback state nor the
    // mixer lock. Destroying the SDL stream joins any active callback.
    unsafe { fc_audio_device_close() };
    DEVICE.try_with(|(_, owner)| {
        if owner.take().is_some() {
            silence(false);
        }
    });
}

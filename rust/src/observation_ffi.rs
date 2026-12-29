//! The desktop writer copies each row to its bounded disk queue. An
//! interactive viewer only needs position and stream evidence for drift.
#[cfg(not(feature = "module-tests"))]
pub(crate) mod events;
use crate::{
    actors,
    observation::{Audit, Evidence},
    random, records,
    replay::cursor::Pending,
    stdio::Text,
};

// Position, stream evidence and spawn fields consist solely of bounded
// numeric values. Even with the longest decimal strings they fit one row.
fn fields<const N: usize>(args: core::fmt::Arguments<'_>) -> [u8; N] {
    use core::fmt::Write;
    let mut buffer = [0; N];
    Text(&mut buffer)
        .write_fmt(args)
        .expect("recording fields exceed one row");
    buffer
}

pub(crate) fn emit(kind: u8, args: core::fmt::Arguments<'_>) {
    #[cfg(not(feature = "module-tests"))]
    crate::capture_ffi::push(kind, args);
    #[cfg(feature = "module-tests")]
    let _ = (kind, args);
}

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_observe_recording(
    tick: u32,
    flags: u32,
    previous: u32,
    live: *mut Pending,
) -> u32 {
    // SAFETY: the session owns the record pages for the duration of this
    // synchronous call. The sink only copies a string, never services play.
    unsafe {
        records::enter(|r| {
            let session = r.u32(actors::SESSION);
            if session == 0 {
                return previous;
            }
            let evidence = Evidence::read(r, tick, session, &random::snapshot());
            if let Some(viewer) = live.as_mut() {
                let [a, b] = evidence.rng;
                viewer.tick = tick;
                viewer.position = fields(format_args!("{}", evidence.position));
                viewer.rng = fields(format_args!(" rng1={a:08x} rng2={b:08x}"));
                return previous;
            }
            #[cfg(not(feature = "module-tests"))]
            events::player(r.player_key(0));
            let mut audit = Audit {
                last_id: previous,
                spawn_ceiling: (flags & 1 != 0).then(|| actors::SCHEDULER.last_issued()),
                debris: flags & 2 != 0,
                trace: flags & 4 != 0,
            };
            audit.write(r, &evidence, emit);
            audit.last_id
        })
    }
}

#[cfg(feature = "module-tests")]
use crate::{
    observation::start::{self, Error, Start},
    profile::progress::Progress,
    replay::Recording,
};

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_snapshot_initial(out: *mut Progress, replaying: i32) {
    // SAFETY: the session supplies a separate complete save for one visit.
    unsafe { out.write(records::enter(|r| start::snapshot(r, replaying != 0))) }
}
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_restore_recording(record: *const Recording) {
    // SAFETY: the desktop reader has validated the full header and retains
    // ownership until the progress transfer is complete.
    unsafe { records::enter(|r| start::restore(r, &*record)) }
}

#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_recording_fields(
    stage: *const Start,
    source: *const Recording,
    output: *mut [u8; 384],
) -> i32 {
    const _: () = assert!(size_of::<Start>() == 79);
    // SAFETY: setup is an immutable snapshot. The validated source is
    // optional and the writer supplies a distinct 384-byte output array.
    unsafe {
        records::enter(|r| {
            let header = match (*stage).header(r, source.as_ref()) {
                Err(Error::ChangedProgress) => return -1,
                Err(Error::MissingSession) => return -2,
                Err(Error::ChangedWord(i)) => return -(i as i32),
                Ok(h) => h,
            };
            output.write(fields(format_args!("{header}")));
            header.pads as i32 | (header.spawns as i32) << 1 | (header.debris as i32) << 2
        })
    }
}

use crate::observation::picture::{Picture, Pixels};

#[cfg_attr(feature = "module-tests", unsafe(no_mangle))]
pub(crate) unsafe extern "C" fn fc_record_picture(pixels: *const Pixels, tick: u32, us: u32) {
    if tick == 0 || (tick != 1 && !tick.is_multiple_of(15)) {
        return;
    }
    let media = crate::stream_ffi::STREAM.with(|s| (s.buffers.image, s.frame_start(), s.flags()));
    // SAFETY: unlock presents the complete 640x480 back buffer with a
    // 1280-byte pitch. Read the pixels before the writer can take control.
    let frame = unsafe { records::enter(|r| Picture::read(r, tick, us, &*pixels, media)) };
    emit(b'F', format_args!("{frame}"));
}

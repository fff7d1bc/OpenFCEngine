//! One movie borrows the active renderer until the synchronous visit ends.
//! pl_mpeg and the native YUV texture remain behind the decoder handle.
use crate::{
    audio_ffi,
    frontend_ffi::{self as frontend, Driver as Drive, Movie as Menu},
    input::controller::Mode,
    input_ffi::{self, pad},
    mixer_ffi,
    sdl_ffi::{
        self, events,
        video::{Rect, SDL_GetCurrentRenderOutputSize},
    },
    video::{self, Audio, Clip, Directory, Frame, Input, Playback, Presenter, Reason},
};
use alloc::ffi::CString;
use core::{
    ffi::{CStr, c_char, c_void},
    ptr::{self, NonNull},
};

#[repr(C)]
#[derive(Default)]
struct Source {
    renderer: *mut c_void,
    width: i32,
    height: i32,
    rate: i32,
}

#[repr(C)]
struct Status {
    frames: u32,
    ended: i32,
    error: i32,
}

type Samples = unsafe extern "C" fn(*mut f32, u32, f32) -> i32;

unsafe extern "C" {
    #[cfg(feature = "module-tests")]
    fn fc_game_movie_path(file: *const c_char, dest: *mut c_char, size: usize) -> i32;
    fn fc_movie_open(window: *mut c_void, path: *const c_char, source: *mut Source) -> *mut c_void;
    fn fc_movie_start(movie: *mut c_void, gain: f32, lead: f64, samples: Option<Samples>)
    -> Status;
    fn fc_movie_advance(movie: *mut c_void, seconds: f64) -> Status;
    fn fc_movie_paint(
        movie: *mut c_void,
        area: *const Rect,
        standalone: i32,
        capture: *const c_char,
    ) -> i32;
    fn fc_movie_close(movie: *mut c_void);
    fn fc_movie_audio_put(stereo: *const f32, frames: i32) -> i32;
    fn fc_movie_audio_start() -> i32;
    fn fc_movie_audio_pending() -> i32;
    fn fc_movie_audio_close() -> u32;
}

unsafe extern "C" fn samples(stereo: *mut f32, frames: u32, gain: f32) -> i32 {
    // SAFETY: pl_mpeg lends one interleaved stereo frame of at most
    // 1152 pairs for this callback. SDL copies it before returning.
    let pcm = unsafe { core::slice::from_raw_parts_mut(stereo, 2 * frames as usize) };
    Audio::scale(pcm, gain);
    unsafe { fc_movie_audio_put(pcm.as_ptr(), frames as i32) }
}

struct Decoder {
    handle: NonNull<c_void>,
    source: Source,
    drive: Drive,
    clip: Clip,
    capture: Option<CString>,
    frames: u32,
    shown: u32,
}

impl Decoder {
    fn paint(&mut self, fit: Rect) -> bool {
        let [x, y, w, h] = self.clip.fit([fit.x, fit.y, fit.w, fit.h]);
        let path = self.capture.as_deref().map_or(ptr::null(), CStr::as_ptr);
        // SAFETY: renderer, texture and optional capture path all remain
        // live for this synchronous draw. Only standalone clips swap here.
        let ok = unsafe {
            fc_movie_paint(
                self.handle.as_ptr(),
                &Rect { x, y, w, h },
                (!self.clip.inset()).into(),
                path,
            ) != 0
        };
        if ok {
            self.capture = None;
            self.shown = self.shown.wrapping_add(1);
        }
        ok
    }

    fn show(&mut self) -> bool {
        if self.clip.inset() {
            let mut shown = false;
            sdl_ffi::screen::present(|rect| shown = self.paint(rect));
            shown
        } else {
            let mut fit = Rect::default();
            // SAFETY: this is the renderer retained by the live decoder.
            let ok = unsafe {
                SDL_GetCurrentRenderOutputSize(self.source.renderer, &mut fit.w, &mut fit.h)
            };
            ok && self.paint(fit)
        }
    }

    fn prime(&mut self, audio: Option<Audio>) -> (bool, bool) {
        let movie = self.handle.as_ptr();
        // SAFETY: the decoder invokes samples only during synchronous
        // decode. Keep the stream detached from the mixer until primed.
        let (step, active) = unsafe {
            if let Some(sound) = audio {
                let ready = fc_movie_start(movie, sound.gain, sound.lead_seconds, Some(samples));
                let active = fc_movie_audio_start() != 0;
                if !active {
                    fc_movie_audio_close();
                    fc_movie_start(movie, 0.0, 0.0, None);
                }
                (ready, active)
            } else {
                (fc_movie_start(movie, 0.0, 0.0, None), false)
            }
        };
        self.frames = step.frames;
        (active, step.error != 0)
    }

    fn play(mut self, name: &CStr, volume: i32) -> bool {
        let rate = self.source.rate;
        let sound = mixer_ffi::begin_movie(rate).map(|period| Audio::new(volume, rate, period));
        let (active, error) = self.prime(sound);
        let q = self.clip;
        let label = name.to_str().unwrap_or("?");
        crate::log!(
            "movie open={} source={}x{} box={},{},{},{} rate={} sound={} volume={}",
            label,
            self.source.width,
            self.source.height,
            q.x,
            q.y,
            q.w,
            q.h,
            rate,
            i32::from(active),
            volume
        );
        input_ffi::clear_keys();
        // SAFETY: the main thread owns cursor changes throughout playback.
        let cursor = unsafe {
            let visible = events::SDL_CursorVisible();
            events::SDL_HideCursor();
            visible
        };
        let start = self.ticks();
        let wait = sound.filter(|_| active).map_or(0, |s| s.first_buffer_ms);
        let reason = if error {
            Reason::Error
        } else {
            video::play(&mut self, start, wait)
        };
        // SAFETY: the final decode has returned. Stop output before
        // releasing the decoder and restore input on every exit path.
        let pcm = if active {
            unsafe { fc_movie_audio_close() }
        } else {
            0
        };
        pad::pump(Mode::Off);
        unsafe {
            if cursor {
                events::SDL_ShowCursor();
            } else {
                events::SDL_HideCursor();
            }
            fc_movie_close(self.handle.as_ptr());
        }
        crate::log!(
            "movie close={} reason={} frames={} shown={} pcm={} ms={}",
            label,
            reason.name(),
            self.frames,
            self.shown,
            pcm,
            (sdl_ffi::ticks() as u32).wrapping_sub(start)
        );
        reason != Reason::Error
    }
}

impl Playback for Decoder {
    fn ticks(&self) -> u32 {
        sdl_ffi::ticks() as u32
    }
    fn advance(&mut self, seconds: f64, check_audio: bool) -> Option<Frame> {
        // SAFETY: the decoder is live until this playback loop returns.
        let step = unsafe { fc_movie_advance(self.handle.as_ptr(), seconds) };
        let changed = step.frames != self.frames;
        self.frames = step.frames;
        if step.error != 0 || (changed && !self.show()) {
            return None;
        }
        let ended = step.ended != 0;
        // SAFETY: the game thread owns the converter until playback ends.
        let pending = ended && check_audio && unsafe { fc_movie_audio_pending() != 0 };
        Some(Frame {
            shown: changed,
            ended,
            pending,
        })
    }
    fn drive(&self) -> bool {
        self.drive.is_none_or(|drive| drive() != 0)
    }
    fn input(&self, wait_ms: i32) -> Input {
        pad::pump(Mode::Panel);
        let Some(event) = events::Event::wait_window(wait_ms) else {
            return Input::Idle;
        };
        match event.kind() {
            events::QUIT | events::CLOSE => {
                input_ffi::fc_post_close();
                Input::Close
            }
            events::MOUSE_DOWN if matches!(event.mouse_button(), Some((1, ..))) => {
                Input::LeftButton
            }
            _ => match event.key_press() {
                Some((scan, modifiers, repeat)) if scan.opening_key().is_some() => Input::SkipKey {
                    repeat,
                    alt: modifiers.alt(),
                },
                _ => Input::Idle,
            },
        }
    }
}

struct Request<'a> {
    menu: Menu,
    clip: Clip,
    name: &'a CStr,
    path: &'a CStr,
}

impl Presenter for Request<'_> {
    fn guide(&self, campaign: bool, video: bool) -> bool {
        frontend::guide(campaign, video)
    }
    fn play(&self) -> bool {
        let volume = audio_ffi::movie_volume();
        if self.clip.w <= 0 || self.clip.h <= 0 {
            return false;
        }
        let mut source = Source::default();
        // SAFETY: this visit keeps the game window open and lends a
        // terminated path to pl_mpeg through the synchronous open.
        let Some(handle) = NonNull::new(unsafe {
            fc_movie_open(sdl_ffi::window::current(), self.path.as_ptr(), &mut source)
        }) else {
            return false;
        };
        let capture = self.menu.captures.as_deref().and_then(|dir| {
            let mut path = dir.to_bytes().to_vec();
            path.extend_from_slice(b"/movie-");
            path.extend_from_slice(self.name.to_bytes());
            path.extend_from_slice(b".bmp");
            path.truncate(2047);
            CString::new(path).ok()
        });
        Decoder {
            handle,
            source,
            drive: self.menu.drive,
            clip: self.clip,
            capture,
            frames: 0,
            shown: 0,
        }
        .play(self.name, volume)
    }
    fn unavailable(&self, found: bool) {
        crate::log!(
            "movie unavailable={} reason={}",
            self.name.to_str().unwrap_or("?"),
            if found { "playback" } else { "missing" }
        );
    }
    fn missing_guide(&self, campaign: bool) {
        crate::log!(
            "help missing={} guide={}",
            self.name.to_str().unwrap_or("?"),
            if campaign { "cw" } else { "pa" }
        );
    }
    fn notice(&self, found: bool) {
        let mut body = [0u8; 180];
        let prefix: &[u8] = if found { b"CANNOT PLAY " } else { b"MISSING " };
        let suffix = b"\nCOPY THE ORIGINAL PC FILE TO THE MOVIES FOLDER.";
        for (byte, src) in body[..179]
            .iter_mut()
            .zip(prefix.iter().chain(self.name.to_bytes()).chain(suffix))
        {
            *byte = *src;
        }
        frontend::notice(
            c"BRIEFING",
            CStr::from_bytes_until_nul(&body).expect("terminated briefing"),
        )
    }
}

#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_installed_movie"))]
unsafe extern "C" fn installed(name: *const c_char, dest: *mut c_char, capacity: usize) -> i32 {
    if name.is_null() || dest.is_null() {
        return 0;
    }
    // SAFETY: the caller keeps the file name live for both independent probes.
    let name = unsafe { CStr::from_ptr(name) };
    video::locate(name.to_bytes(), |directory| {
        let directory = match directory {
            Directory::Movies => crate::config::Directory::Movies,
            Directory::MediaVideo => crate::config::Directory::MediaVideo,
        };
        let mut probe = [0; video::REQUEST_BYTES];
        directory.path(name, &mut probe).is_some_and(|path| {
            // SAFETY: the resolver writes at most the caller-supplied capacity.
            #[cfg(feature = "module-tests")]
            unsafe {
                fc_game_movie_path(path.as_ptr(), dest, capacity) != 0
            }
            #[cfg(not(feature = "module-tests"))]
            unsafe {
                crate::game_files_ffi::paths::movie(path, dest, capacity)
            }
        })
    })
    .into()
}

/// Synchronous. A watched replay skips presentation without consuming Help.
#[cfg_attr(feature = "module-tests", unsafe(export_name = "real_movie_request"))]
pub(crate) unsafe extern "C" fn fc_movie_request(
    name: *const c_char,
    x: u32,
    y: u32,
    w: u32,
    h: u32,
) {
    sdl_ffi::delay(200);
    mixer_ffi::fc_play_menu_sound(0);
    let mut path = [0u8; video::PATH_BYTES];
    // SAFETY: caller lends a static or menu-record file name for the whole
    // request. The game thread holds the output path through decoder close.
    let found = unsafe { installed(name, path.as_mut_ptr().cast(), path.len()) } != 0;
    if !mixer_ffi::watching() {
        // Consume one Help action even if the intro follows a close.
        let menu = frontend::movie();
        if !name.is_null() && !crate::input_ffi::closing() {
            // The caller keeps this name live through the decoder.
            let name = unsafe { CStr::from_ptr(name) };
            let kind = video::presentation(name.to_bytes(), w, h, menu.automatic, menu.help);
            let clip = Clip {
                x: x as i32,
                y: y as i32,
                w: w as i32,
                h: h as i32,
            };
            let path = CStr::from_bytes_until_nul(&path).unwrap_or(c"");
            kind.show(
                &Request {
                    menu,
                    clip,
                    name,
                    path,
                },
                found,
            );
        }
    }
    // Repaint even after a skipped or missing clip.
    crate::input_ffi::invalidate();
}

//! Encode one complete camera pair. Both multisampled polygon prefixes
//! precede both single-sample tails. Publication only follows submission.
use super::*;
use crate::{render::atlas::scale::factor, render_ffi::camera};

#[derive(Clone, Copy)]
pub(super) enum Source {
    Frame,
    Rewind,
    Comparison,
    Preview { look: i32, mode: i32 },
}
impl Source {
    fn style(self, camera: &Camera) -> Presentation {
        match self {
            Self::Preview { look, mode } => camera.presentation.preview(look, mode),
            _ => camera.presentation,
        }
    }
}

fn rect([x, y, w, h]: [i32; 4]) -> Rect {
    Rect { x, y, w, h }
}

impl Renderer {
    fn multisample(&mut self, requested: bool, w: i32, h: i32) -> bool {
        if !requested || self.sample_size != (w, h) {
            self.samples = Texture::default()
        }
        if !requested || self.pipelines[1][BLENDS - 1].is_null() {
            return false;
        }
        if self.samples.handle.is_null() {
            // Remember a failed size so a constrained driver isn't asked
            // to allocate the same surface on every frame.
            if self.sample_size == (-w, h) {
                return false;
            }
            let Some(texture) = Texture::new(self.device, RGBA, w as u32, h as u32, true) else {
                self.sample_size = (-w, h);
                crate::log!("scene GPU cannot allocate MSAA: {}", error());
                return false;
            };
            self.samples = texture;
            self.sample_size = (w, h);
        }
        true
    }

    fn upload(
        &mut self,
        command: Handle,
        pair: &[Option<Pass<'_>>; 2],
        source: Source,
        stats: &mut Stats,
    ) -> Option<()> {
        // SAFETY: this command belongs to one camera submission. The
        // copy pass always ends, including on a failed allocation.
        let copy = unsafe { SDL_BeginGPUCopyPass(command) };
        if copy.is_null() {
            return None;
        }
        if matches!(source, Source::Comparison | Source::Preview { .. }) {
            let right = pair[0].as_ref().map(|p| &p.view);
            for (slot, pass) in pair.iter().enumerate().rev() {
                if let Some(pass) = pass {
                    self.sheets.preview(
                        self.device,
                        copy,
                        pass,
                        if slot == 1 { right } else { None },
                        stats,
                    );
                }
            }
        }
        let mut ok = Some(());
        if !matches!(source, Source::Preview { .. }) || self.restore {
            for (slot, view) in pair.iter().enumerate().rev() {
                if let Some(pass) = view {
                    ok = self.banks[slot].upload(self.device, copy, &pass.view, stats);
                    if ok.is_none() {
                        break;
                    }
                }
            }
        }
        unsafe { SDL_EndGPUCopyPass(copy) }
        ok
    }

    fn paint(
        &mut self,
        cmd: Handle,
        pass: Handle,
        index: usize,
        camera: &Pass<'_>,
        aa: bool,
        stats: &mut Stats,
    ) -> Option<()> {
        let bank = &self.banks[index];
        let f = camera.format;
        let mut runs = camera.runs(aa).peekable();
        if runs.peek().is_none() {
            return Some(());
        }
        let full = rect(f.viewport());
        let clip = rect(f.clip());
        let viewport = [full.x as f32, 0., full.w as f32, full.h as f32, 0., 1.];
        let buffer = Buffer {
            buffer: bank.vertices.handle,
            offset: 0,
        };
        let lights = camera.lighting();
        let mut params = camera.material();
        let mut bindings = [self.dummy.handle; 3];
        let mut bind = true;
        let (mut blend, mut hud) = (-1, 3);
        // SAFETY: these commands copy the fixed-size uniform blocks and
        // descriptors immediately. Every resource belongs to this device
        // and remains live through submission. Integer pages use storage
        // bindings so no filtering sampler is applied to an index.
        unsafe {
            SDL_SetGPUViewport(pass, &viewport);
            SDL_BindGPUVertexBuffers(pass, 0, &buffer, 1);
            SDL_PushGPUFragmentUniformData(
                cmd,
                1,
                ptr::from_ref(&lights).cast(),
                size_of_val(&lights) as u32,
            );
            for run in runs {
                let d = run.draw;
                if blend != d.blend {
                    blend = d.blend;
                    let pipeline = *self.pipelines[usize::from(aa)].get(blend as usize)?;
                    SDL_BindGPUGraphicsPipeline(pass, pipeline);
                }
                if hud != d.hud {
                    hud = d.hud;
                    let (seam, offset) = f.hud(hud);
                    let vertex = [full.w as f32, full.h as f32, offset, 0.];
                    SDL_SetGPUScissor(
                        pass,
                        if seam && clip.w != full.w {
                            &full
                        } else {
                            &clip
                        },
                    );
                    SDL_PushGPUVertexUniformData(cmd, 0, vertex.as_ptr().cast(), 16);
                }
                let mut detail = 0;
                if d.shade != 0 {
                    let t = camera.view.textures.get(d.tex as usize)?;
                    let page = bank.pages.get(t.slot as usize)?;
                    if bindings[0] != page.indices.handle {
                        bindings[0] = page.indices.handle;
                        bindings[1] = page.palette.handle;
                        bind = true;
                    }
                    if f.texture_mode != 0 && d.world_texture != 0 {
                        if let Some(art) = self.sheets.find(t, f.texture_mode) {
                            if bindings[2] != art {
                                bindings[2] = art;
                                bind = true
                            }
                            detail = factor(f.texture_mode) as i32;
                            stats.art_draws = stats.art_draws.wrapping_add(run.packets);
                        } else if !t.original.is_null() {
                            stats.art_deferred = stats.art_deferred.wrapping_add(run.packets);
                        }
                    }
                }
                if bind {
                    SDL_BindGPUFragmentStorageTextures(pass, 0, bindings.as_ptr(), 3);
                    bind = false;
                }
                let midtones = if d.world_texture != 0 {
                    f.midtones()
                } else {
                    0.
                };
                if params.shade != d.shade
                    || params.detail != detail
                    || params.alpha != d.alpha
                    || params.midtones != midtones
                {
                    params.shade = d.shade;
                    params.detail = detail;
                    params.alpha = d.alpha;
                    params.midtones = midtones;
                    SDL_PushGPUFragmentUniformData(
                        cmd,
                        0,
                        ptr::from_ref(&params).cast(),
                        size_of_val(&params) as u32,
                    );
                }
                SDL_DrawGPUPrimitives(pass, run.vertices, 1, d.first, 0);
                self.counts.draws = self.counts.draws.wrapping_add(1);
                self.counts.packets = self.counts.packets.wrapping_add(run.packets.into());
                self.counts.interleaved =
                    self.counts.interleaved.wrapping_add(run.interleaved.into());
            }
        }
        Some(())
    }

    fn render(
        &mut self,
        cmd: Handle,
        pair: &[Option<Pass<'_>>; 2],
        aa: bool,
        stats: &mut Stats,
    ) -> Option<()> {
        let color = self.pictures[1 - self.published].color;
        let clear = pair[0]
            .as_ref()?
            .format
            .clear_rgba
            .map(|c| f32::from(c) / 255.);
        let mut target = Target {
            texture: color,
            clear,
            load: CLEAR,
            ..Target::default()
        };
        if aa {
            target.texture = self.samples.handle;
            target.store = RESOLVE;
            target.resolve = color;
        }
        for sampled in [true, false] {
            if sampled && !aa {
                continue;
            }
            // SAFETY: color and every optional resolve target share size,
            // format and lifetime. The pass ends before command submission.
            let pass = unsafe { SDL_BeginGPURenderPass(cmd, &target, 1, ptr::null()) };
            if pass.is_null() {
                return None;
            }
            let mut ok = Some(());
            for (i, camera) in pair.iter().enumerate().rev() {
                if let Some(camera) = camera {
                    ok = self.paint(cmd, pass, i, camera, sampled, stats);
                    if ok.is_none() {
                        break;
                    }
                }
            }
            unsafe { SDL_EndGPURenderPass(pass) }
            ok?;
            target = Target {
                texture: color,
                ..Target::default()
            };
        }
        Some(())
    }

    /// SAFETY: both cameras and all their referenced arrays stay live
    /// through this draw. The renderer never stores a pointer to a preview.
    pub unsafe fn draw(
        &mut self,
        main: &Camera,
        left: Option<&Camera>,
        source: Source,
        stats: &mut Stats,
    ) -> Option<()> {
        let f = source.style(main);
        let (w, h) = (f.width, f.height);
        self.pictures[1 - self.published].resize(self.renderer, w, h)?;
        let aa = self.multisample(
            f.antialias != 0 || left.is_some_and(|c| source.style(c).antialias != 0),
            w,
            h,
        );
        // SAFETY: checked counts and synchronous camera borrows as above.
        let pair = unsafe {
            [
                Some(Pass::new(camera::borrow(main)?, f, aa, stats)),
                if let Some(c) = left {
                    Some(Pass::new(camera::borrow(c)?, source.style(c), aa, stats))
                } else {
                    None
                },
            ]
        };
        let command = Command::acquire(self.device)?;
        if self.upload(command.handle, &pair, source, stats).is_none()
            || self.render(command.handle, &pair, aa, stats).is_none()
        {
            drop(command);
            self.invalidate();
            return None;
        }
        // Keep one scene in flight. A fast replay may skip window swaps,
        // so swapchain throttling alone cannot bound these GPU submissions.
        if self.finish().is_some() {
            self.last = command.fence(self.device)
        }
        if self.last.is_none() {
            self.invalidate();
            return None;
        }
        self.restore = false;
        stats.msaa = aa.into();
        Some(())
    }
}

/// The startup fault fixture checks that a partial pipeline set cannot
/// begin a multisample pass, even if the driver advertises support.
#[cfg(feature = "module-tests")]
#[unsafe(no_mangle)]
unsafe extern "C" fn fc_test_gpu_msaa(state: Handle) -> bool {
    // SAFETY: the fixture passes a fresh scene until the backend closes it.
    unsafe { (*state.cast::<Renderer>()).multisample(true, 1280, 720) }
}

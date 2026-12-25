#ifndef FC_HD_RENDER_H
#define FC_HD_RENDER_H
#include "rendering/scene_data.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct hd_render hd_render;
typedef void *(*hd_get_proc)(const char *name);
/* Optional platform cache. Always fill the enlarged square and return
   whether it came from a verified entry. Never used during a live draw. */
typedef int (*hd_enlarge)(uint16_t *dst,const uint16_t *source,
                          const uint8_t *indices,const uint8_t *neutral,int mode);
/* All calls require the same current OpenGL >=3.3 core context, on one thread.
   No SDL/GL link dependency: pass SDL_GL_GetProcAddress as the loader. */
hd_render *hd_render_create(hd_get_proc loader,char *error,size_t error_size);
void hd_render_set_enlarger(hd_render *renderer,hd_enlarge enlarge);
/* The input frame and everything it references are borrowed until return.
   HD_BUFFERED snapshots a left view before the game reuses its command arena.
   1 publishes a complete GPU texture; 0 refuses this frame; -1 is GL failure.
   Refusal leaves the previously published texture intact. The implementation
   restores caller GL bindings/state. Never suppress the software fallback. */
int hd_render_frame(hd_render *renderer,const hd_frame *frame,hd_stats *stats);
hd_scene *hd_render_decoded(hd_render *renderer);
int hd_render_image_size(const hd_render *renderer,unsigned image,int *w,int *h);
unsigned hd_render_redraw(hd_render *renderer,const hd_camera *main,const hd_camera *left,hd_stats *preview);
/* Returns a temporary GL texture valid until the next render/preview.
   A pending or rejected submission leaves no complete draw list to preview
   and returns zero here. The last published texture stays available. */
unsigned hd_render_preview(hd_render *renderer,int look,int *msaa_unavailable);
unsigned hd_render_preview_mode(hd_render *renderer,int look,int mode,hd_stats *stats);
unsigned hd_render_texture(const hd_render *renderer);
/* Complete one mode outside live drawing, without touching the displayed
   or retained frame. All page views are borrowed only during this call. */
void hd_render_prepare(hd_render *renderer,int mode,
                       const fc_texture_page pages[FC_TEXTURE_SHEETS],hd_stats *stats);
/* Exercise the blend states on a scratch pixel at mission entry or in
   Pause. Returns draw count, zero when cached, or -1 on failure. */
int hd_render_prepare_effects(hd_render *renderer,int mode,int look);
void hd_render_reset(hd_render *renderer); /* resource epochs/context still alive */
/* Between visits only, after resetting the retained camera pair. */
void hd_render_drop_targets(hd_render *renderer);
void hd_render_shutdown(hd_render *renderer);
/* If the context was lost, let its owner destroy the GPU objects.
   Release only CPU memory here. Never use GL calls on a different context. */
void hd_render_abandon(hd_render *renderer);
#ifdef __cplusplus
}
#endif
#endif

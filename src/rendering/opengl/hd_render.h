#ifndef FC_HD_RENDER_H
#define FC_HD_RENDER_H
#include <stddef.h>
#include <stdint.h>
#include "texture_mode.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct hd_render hd_render;
typedef void *(*hd_get_proc)(const char *name);
/* Optional platform cache. Always fill the enlarged square and return
   whether it came from a verified entry. Never used during a live draw. */
typedef int (*hd_enlarge)(uint16_t *dst,const uint16_t *source,
                          const uint8_t *indices,const uint8_t *neutral,int mode);
/* Return NULL for unreadable spans. The renderer never writes guest memory. */
typedef const uint8_t *(*hd_read)(void *opaque,uint32_t address,size_t bytes);
/* Resolve a PC bitmap only while decoding the live frame. Pause, capture
   and comparison must use owned snapshots, even across a camera change. */
typedef uint64_t (*hd_original)(unsigned slot,uint32_t pixels,const uint8_t *indices,
                                const uint8_t *palette,uint64_t known,uint16_t *out);
enum { HD_ASPECT_FIT=0, HD_ASPECT_EXPAND=1 };
enum { HD_VIEW_SINGLE=0, HD_VIEW_LEFT=1, HD_VIEW_RIGHT=2 };
enum { HD_BUFFERED=2 };
typedef struct hd_frame {
    hd_read read;
    void *opaque;
    uint32_t head;
    uint32_t world_begin;             /* zero, or first admitted arena packet */
    /* Exclusive guest arena address. Zero draws every packet. Nonzero
       excludes packets at/after this cursor (normally the HUD boundary). */
    uint32_t world_end;
    int width,height;                 /* physical output pixels */
    int source_width,source_height;   /* original software display mode */
    int aspect;                      /* FIT preserves 4:3; EXPAND adds side space */
    uint8_t clear_rgba[4];
    int smooth_textures,antialias; /* independent and opt-in */
    int surface_shadows;
    const struct fc_shadow_pass *shadows;
    int edge_hud;                    /* expand tagged groups to the output edges */
    int (*hud_side)(uint32_t va);    /* ±1 optional edges, ±2 fixed edges, 0 centered */
    const struct fc_occlusion_pass *occlusion; /* optional per-corner visibility evidence */
    int view;                         /* one camera, or two sequential local cameras */
    uint32_t serial;                  /* same game loop iteration for both halves */
    hd_original original;
    int texture_mode;
    int details;                     /* optional HD materials for this view */
    const struct fc_terrain_pass *terrain; /* borrowed only while decoding the camera */
    const struct fc_light_pass *lights;
} hd_frame;
typedef struct hd_stats {
    unsigned packets,triangles,lines,points,textures,uploads,cache_hits;
    unsigned skipped,msaa;
    unsigned art_uploads,art_draws,art_failures,art_bytes,art_deferred;
    unsigned light_sources,lit_faces,soft_glows,missing_details;
    uint32_t refused_address;
    char reason[160];
} hd_stats;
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
void hd_render_shutdown(hd_render *renderer);
#ifdef __cplusplus
}
#endif
#endif

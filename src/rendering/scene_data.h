#ifndef FC_SCENE_DATA_H
#define FC_SCENE_DATA_H

#include <stddef.h>
#include <stdint.h>
#include "rendering/opengl/texture_mode.h"
#include "rendering/opengl/shadow.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Return NULL for unreadable spans. The decoder only reads the game records. */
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
    /* Exclusive packet list limit. Zero draws every packet. Nonzero
       excludes packets at/after this cursor (normally the HUD boundary). */
    uint32_t world_end;
    int width,height;                 /* physical output pixels */
    int source_width,source_height;   /* original software display mode */
    int aspect;                      /* FIT preserves 4:3, EXPAND adds side space */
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
    const struct fc_impact_pass *impacts;
    const struct fc_fire_pass *fire;
    uint32_t radio_image;             /* owned stream allocation, zero outside a mission */
} hd_frame;

/* Follow a raw split-screen submission past its extent and origin.
   Return the first draw address, or zero for an invalid or empty list. */
uint32_t hd_split_head(const hd_frame *frame);

/* The decoder counts packets, primitives, skips and CPU cache hits for
   this submission. The renderer adds uploads and applied effects when
   it draws. Inspect the camera itself for all available textures and
   lights, even before a buffered pair has completed. */
typedef struct hd_stats {
    unsigned packets,triangles,lines,points,textures,uploads,cache_hits;
    unsigned skipped,msaa;
    unsigned art_uploads,art_draws,art_failures,art_bytes,art_deferred;
    unsigned light_sources,lit_faces,soft_glows,missing_details;
    uint32_t refused_address;
    char reason[160];
} hd_stats;

/* One texture per page used by this camera. Draws can select different
   lighting rows of a bank. Packed glyphs have been expanded to one byte
   per pixel. The optional original sheet has a separate generation. */
enum { HD_MAX_TEXTURES=128 };
enum hd_format { HD_PACKED_4BIT=3, HD_INDEXED_8BIT=7 };
typedef struct hd_texture {
    const uint8_t *indices;            /* FC_PAGE_PIXELS expanded indices */
    const uint16_t *palette;           /* 256 entries per row */
    unsigned format,rows,in_world;     /* original format from hd_format */
    unsigned slot;                     /* stable within this camera's cache */
    uint64_t revision;                 /* changes with index or palette bytes */
    unsigned sheet;
    uint64_t serial;                   /* zero when no original sheet is held */
    const uint16_t *original;          /* optional FC_PAGE_PIXELS RGB555 pixels */
} hd_texture;

/* The low twelve bits select lights. The high bit marks unit receivers
   in the same batch, including when comparing a paused frame. */
enum { HD_UNIT_LIGHT=0x8000 };
typedef struct hd_vertex {
    float x,y,u,v,r,g,b,row;          /* camera pixels, UV, tint, palette row */
    struct fc_shadow_vertex shadow;
    uint8_t bounds[4];                 /* minimum U,V followed by maximum U,V */
    uint16_t lights;                   /* lamp mask and receiver */
} hd_vertex;

/* MARKED modes take coverage from the palette. MASKED_ADD uses only
   the index-zero cutout. Keep the fragment programs in sync. */
enum hd_shade {
    HD_SOLID, HD_INDEXED, HD_TINTED, HD_FLAT_ADD_SUB, HD_MARKED, HD_MARKED_TINT,
    HD_MASKED_ADD
};
enum hd_blend { HD_OPAQUE, HD_OVER, HD_ADD, HD_SUBTRACT };
typedef struct hd_draw {
    unsigned first,count,tex;         /* tex applies to all but HD_SOLID */
    int shade,blend;                  /* hd_shade and hd_blend */
    int hud,polygon,world_texture,full_view;
    float alpha;
    uint32_t glow_packet;             /* packet key for effects and their receivers */
} hd_draw;

typedef struct hd_presentation {
    int width,height,aspect,view;
    uint8_t clear_rgba[4];
    int smooth_textures,antialias,surface_shadows,edge_hud,texture_mode,details;
} hd_presentation;

/* No pointers into the packet arena or temporary effect passes survive
   decoding. Draws are stored in packet order. Use hd_camera_draw for
   the final painting order after occlusion correction. */
/* One four-vector per wall. The sign of the first component selects
   the fixed axis (X or Z). The other three hold the start of a tile
   on the other axis, then the lower and upper height. Lamp masks fit
   exactly in floats and occupy three vec4s on every backend. */
enum { HD_WALL_LIMIT=20 };
typedef struct hd_light_walls {
    float panels[HD_WALL_LIMIT][4],masks[3][4];
} hd_light_walls;

typedef struct hd_camera {
    hd_presentation presentation;
    int source_width,source_height;
    uint32_t serial;
    const hd_vertex *vertices;
    const hd_draw *draws;
    const uint16_t *order;            /* NULL means packet order */
    const hd_texture *textures;
    unsigned vertex_count,draw_count,texture_count;
    const float (*casters)[8];
    const float (*lamps)[8];          /* XYZ, inverse reach squared, RGB, unit response */
    const hd_light_walls *walls;
    unsigned caster_count,lamp_count,lit_terrain,lit_units,soft_glows;
} hd_camera;

/* Camera capture keeps both kinds of receiver for Pause. Count only
   those requested by the current draw, using the shader's receiver bits. */
static inline unsigned hd_lit_faces(const hd_camera *camera,int receivers){
    return (receivers&1?camera->lit_terrain:0)+(receivers&2?camera->lit_units:0);
}
/* i ranges from zero to draw_count-1. */
static inline const hd_draw *hd_camera_draw(const hd_camera *camera,unsigned i){
    return &camera->draws[camera->order?camera->order[i]:i];
}
int hd_view_width(const hd_presentation *view);
int hd_source_extent(const hd_presentation *view);
float hd_view_scale(const hd_presentation *view);
hd_presentation hd_preview_style(const hd_camera *camera,int look,int mode);
/* Reframe a captured wide view without re-reading packets. The caller
   supplies space for camera->vertex_count vertices. All other data
   remains borrowed from the completed camera. */
void hd_reframe(hd_camera *out,hd_vertex *buffer,const hd_camera *camera,
                int width,int height,int look,int mode);

typedef struct hd_scene hd_scene;
/* max_size bounds both dimensions of the complete output. Storage is
   reused across submissions. No graphics context or game is needed. */
hd_scene *hd_scene_create(int max_size);
/* Inputs are borrowed until return. A left view returns HD_BUFFERED.
   A single view or matching right returns 1. Refusal returns 0 and
   invalidates the pair. A pending left view can already be inspected.
   A matching right keeps that exact view alive. Otherwise views expire
   on the next submission, reset or destruction. */
int hd_scene_decode(hd_scene *scene,const hd_frame *frame,hd_stats *stats);
/* Pass HD_VIEW_SINGLE, HD_VIEW_LEFT or HD_VIEW_RIGHT. Returns NULL
   for a view that is absent from the current submission. */
const hd_camera *hd_scene_camera(const hd_scene *scene,int view);
void hd_scene_reset(hd_scene *scene);
void hd_scene_destroy(hd_scene *scene);

#ifdef __cplusplus
}
#endif
#endif

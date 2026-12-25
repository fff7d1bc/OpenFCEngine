#ifndef FC_SCENE_BACKEND_H
#define FC_SCENE_BACKEND_H

#include <SDL3/SDL.h>
#include "scene_data.h"

/* The player owns the window, the saved settings and the choice of camera.
   The backend owns its drawing resources and two image slots. Image IDs
   are opaque and valid until that slot is reused. Zero means no picture. */
typedef enum {
    FC_PRESENT_FAILED = -1, /* Stop using HD for this session. */
    FC_PRESENT_RETRY,       /* Keep the last picture for Pause. */
    FC_PRESENT_SHOWN,
    FC_PRESENT_HIDDEN
} fc_present_result;

typedef struct {
    void *state;
    const char *name, *device;

    /* A backend sharing the SDL renderer needs no context switch.
       Close runs outside the begin/end pair, also on permanent failure. */
    bool (*begin)(void *);
    void (*end)(void *);
    void (*close)(void *);
    void (*reset)(void *);
    void (*drop_targets)(void *);
    /* True when an extra setup redraw won't queue behind older frames. */
    bool (*setup)(void *,bool active);

    int (*warm)(void *,int mode,int look); /* Optional before texture preparation. */
    void (*prepare)(void *,int mode,const fc_texture_page *,hd_stats *);
    /* 1 completes a picture, HD_BUFFERED retains a left camera, 0 refuses
       this frame and -1 requests permanent fallback to software. */
    int (*frame)(void *,const hd_frame *,hd_stats *);
    unsigned (*image)(void *);
    unsigned (*preview)(void *,int look,int mode,hd_stats *);
    /* A Classic pause can decode a camera without publishing an HD
       picture. Redraw borrows complete cameras and writes only to the
       spare slot. A comparison can request new art and coverage stats. */
    hd_scene *decoded;
    unsigned (*redraw)(void *,const hd_camera *main,const hd_camera *left,hd_stats *preview);
    bool (*ribbon)(void *,const SDL_Surface *,int x,int bottom);
    fc_present_result (*present)(void *,const SDL_Rect *);
    /* Both backends return caller-owned, bottom-up RGBA pixels. */
    SDL_Surface *(*read)(void *,unsigned image);
} fc_scene_backend;

bool fc_gl_backend(fc_scene_backend *out,SDL_Window *window,int w,int h,bool cache);

#endif

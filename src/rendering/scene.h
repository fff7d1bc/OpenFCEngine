#ifndef FC_PC_SCENE_H
#define FC_PC_SCENE_H
#include <stdint.h>
#include <stddef.h>
#include "platform/display_mode.h"
struct SDL_Surface;
struct hd_camera;
/* A finished pause image is top-down RGB565 or bottom-up RGBA32. */
struct SDL_Surface *fc_scene_pause_frame(void);
/* Keep an Original frame and the matching HD cameras when a pause is
   possible. Never present that extra camera during software play. */
void fc_scene_compare_arm(int on);
int fc_scene_capturing(void);
int fc_scene_compare_pending(void);
void fc_scene_compare_hold(const uint8_t *pixels,unsigned serial);
int fc_scene_compare_ready(unsigned tick); /* zero for a live pause */
/* Replay inspection borrows only fully decoded cameras. Invalidate
   copies when the level changes, along with its prepared textures. */
const struct hd_camera *fc_scene_cameras(unsigned tick,const struct hd_camera **left,unsigned *generation);
struct SDL_Surface *fc_scene_redraw(const struct hd_camera *main,const struct hd_camera *left);
/* Active HD upscaling choice, loaded from Preferences before mission entry. */
int fc_scene_texture(void);
void fc_scene_set_texture(int mode);
void fc_scene_prepare_textures(void);
enum fc_texture_status { FC_TEXTURE_READY, FC_TEXTURE_PARTIAL, FC_TEXTURE_UNAVAILABLE };
/* Original is the software frame, HD uses the selected viewport. The
   returned surface is top down, opaque and owned by the caller. */
typedef struct fc_picture {
    int height,aspect,look,texture;
} fc_picture;
int fc_scene_compare_start(int *height,int *aspect);
struct SDL_Surface *fc_scene_compare_frame(fc_picture picture,int *unavailable,
                                            enum fc_texture_status *coverage);
/* The driver draws the world in HD. In Original it only presents the
   finished software frame. Report the live view, never a pending edit. */
typedef struct {
    const char *driver;
    int hd;
    FcDisplayPixels game,view;
} fc_scene_display;
fc_scene_display fc_scene_sizes(void);
/* Use the saved IDs from display_mode.h. */
void fc_scene_request(int height,int aspect,int probe,const char *logs);
#ifdef FC_HAS_SDL_GPU
struct SDL_Renderer;
int fc_scene_accept_renderer(struct SDL_Renderer *renderer);
#endif
/* Only commit a new target after a successful Preferences save. */
int fc_scene_can_switch(void);
int fc_scene_change(int height,int aspect);
void fc_scene_open(const char *binary);
void fc_scene_close(void);
void fc_scene_report(unsigned visit);
void fc_scene_map(int enabled);
void fc_scene_clear(void);
/* Only the replay viewer can skip a window swap and the associated HD work. */
void fc_scene_viewer_step(unsigned tick,int omit);
/* Borrowed for this call only. Each camera has its own command list,
   both cameras share one frame serial. A null submission cancels a
   partially captured pair when the software surface is unavailable. */
typedef struct {
    const uint8_t *(*read)(void *context,uint32_t address,size_t bytes);
    void *context;
    uint32_t head,serial;
    unsigned cameras,index;
} FcSceneList;
void fc_scene_draw(const FcSceneList *list,unsigned tick);
int fc_scene_active(void);
/* Original needs only the finished software picture. HD also needs the
   complete scene for the same world update. */
int fc_scene_play_ready(unsigned tick);
int fc_scene_setup(int active);
/* A consumed refresh may deliberately hold the previous picture.
   The serial is nonzero only when the presenter accepted an HD image. */
int fc_scene_present(int w,int h,unsigned *image);
int fc_scene_wide(void);
#endif

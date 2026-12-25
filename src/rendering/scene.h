#ifndef FC_PC_SCENE_H
#define FC_PC_SCENE_H
#include <stdint.h>
#include <stddef.h>
struct SDL_Surface;
struct hd_camera;
struct SDL_Surface *fc_scene_pause_frame(void);
/* Replay inspection borrows only fully decoded cameras. Invalidate
   copies when the level changes, along with its prepared textures. */
const struct hd_camera *fc_scene_cameras(unsigned tick,const struct hd_camera **left,unsigned *generation);
struct SDL_Surface *fc_scene_redraw(const struct hd_camera *main,const struct hd_camera *left);
struct SDL_Surface *fc_scene_preview(int look,int *msaa_unavailable);
/* Active HD upscaling choice, loaded from Preferences before mission entry. */
int fc_scene_texture(void);
void fc_scene_set_texture(int mode);
void fc_scene_prepare_textures(void);
enum fc_texture_status { FC_TEXTURE_READY, FC_TEXTURE_PARTIAL, FC_TEXTURE_UNAVAILABLE };
/* Unavailable holds the appearance bits the GPU could not apply. */
struct SDL_Surface *fc_scene_texture_preview(int look,int mode,int *unavailable,
                                             enum fc_texture_status *coverage);
void fc_scene_sizes(char *text,size_t size);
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
void fc_scene_draw(uint32_t head,unsigned tick);
int fc_scene_active(void);
int fc_scene_setup(int active);
int fc_scene_present(int w,int h);
int fc_scene_wide(void);
#endif

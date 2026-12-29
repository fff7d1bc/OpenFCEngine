#ifndef FC_SCENE_GPU_H
#define FC_SCENE_GPU_H

#include <SDL3/SDL.h>
#include "rendering/scene_backend.h"

/* SDL owns the window, renderer and device. The game passes only borrowed
   packets and reads the GPU back for Pause, screenshots and diagnostics.
   An image is a slot identifier, valid until the slot is drawn again. */
typedef struct fc_gpu_scene fc_gpu_scene;
fc_gpu_scene *fc_gpu_open(SDL_Renderer *renderer);
fc_scene_backend fc_gpu_backend(fc_gpu_scene *gpu);
/* Exposed for the offscreen pixel test immediately before presentation. */
bool fc_gpu_blit(fc_gpu_scene *gpu,const SDL_FRect *dest);
#endif

/* The main executable and the offscreen fixture can link the same Rust
   object with or without the generated shader arrays. */
#include "gpu/gpu_program.h"

const FcGpuBuild *fc_built_gpu(void){
#ifdef FC_HAS_SDL_GPU
    return &fc_embedded_gpu;
#else
    return NULL;
#endif
}

_Static_assert(SDL_EVENT_DISPLAY_FIRST==0x151 && SDL_EVENT_DISPLAY_LAST==0x158,
               "display event range");

#ifndef FC_GPU_PROGRAM_H
#define FC_GPU_PROGRAM_H

#include <SDL3/SDL.h>

/* The build owns the embedded bytes and the host SDL descriptor layouts. */
typedef struct {
    const Uint8 *data;
    size_t size;
} FcGpuCode;

typedef struct {
    FcGpuCode vertex,fragment;
    SDL_GPUGraphicsPipeline *(*pipeline)(SDL_GPUDevice *,SDL_GPUShader *,SDL_GPUShader *,
                                         const SDL_GPUColorTargetBlendState *,SDL_GPUSampleCount);
    bool metal;
} FcGpuBuild;
extern const FcGpuBuild fc_embedded_gpu;
const FcGpuBuild *fc_built_gpu(void);

#ifndef FC_DESKTOP_PLAYER
/* Host-only probes inspect both program choices without opening a device. */
typedef struct {
    const char *driver,*label,*language,*entry;
    SDL_GPUShaderFormat format;
} FcGpuProgram;
FcGpuProgram fc_gpu_embedded_program(void);
FcGpuProgram fc_gpu_program(bool metal);
bool fc_gpu_compatible(bool metal,const char *driver,SDL_GPUShaderFormat formats,
                       bool index_sheet,bool palette);
SDL_GPUShaderCreateInfo fc_gpu_shader(bool metal,SDL_GPUShaderStage stage,
                                       const Uint8 *code,size_t size);
#endif
#endif

#ifndef FC_GPU_PROGRAM_H
#define FC_GPU_PROGRAM_H

#include <SDL3/SDL.h>

/* SDL's "gpu" renderer can wrap several APIs. The driver, the language
   passed to SDL and both entry points must agree with the embedded code. */
typedef struct {
    const char *driver,*label,*language,*entry;
    SDL_GPUShaderFormat format;
} FcGpuProgram;

static inline FcGpuProgram fc_gpu_program(bool metal){
    if(metal)return (FcGpuProgram){"metal","METAL","MSL","main0",SDL_GPU_SHADERFORMAT_MSL};
    return (FcGpuProgram){"vulkan","VULKAN","SPIR-V","main",SDL_GPU_SHADERFORMAT_SPIRV};
}

FcGpuProgram fc_gpu_embedded_program(void);

typedef enum { FC_RENDER_GL, FC_RENDER_GPU, FC_RENDER_UNAVAILABLE } FcRendererChoice;
/* Start with the backend built for this platform. An explicit renderer
   choice takes precedence over the older automatic-selection switch. */
static inline FcRendererChoice fc_gpu_select(FcGpuProgram p,const char *choice){
    if(!choice || !*choice || !SDL_strcasecmp(choice,"auto"))
        return SDL_GetHintBoolean("FC_SDL_GPU",true)?FC_RENDER_GPU:FC_RENDER_GL;
    if(!SDL_strcasecmp(choice,"opengl"))return FC_RENDER_GL;
    return !SDL_strcasecmp(choice,p.driver)?FC_RENDER_GPU:FC_RENDER_UNAVAILABLE;
}

/* The driver can be selected by an SDL hint outside the game. Fail early
   if it cannot run this build's shaders or read its two indexed formats. */
static inline bool fc_gpu_compatible(FcGpuProgram p,const char *driver,SDL_GPUShaderFormat formats,
                                     bool index_sheet,bool palette){
    if(!driver || SDL_strcasecmp(driver,p.driver))
        return SDL_SetError("Expected %s GPU driver, got %s",p.driver,driver?driver:"unknown");
    if(!(formats&p.format))
        return SDL_SetError("%s device does not accept %s shaders",p.driver,p.language);
    if(!index_sheet || !palette)
        return SDL_SetError("%s cannot read %s textures",p.driver,index_sheet?"R16_UINT":"R8_UINT");
    return true;
}

static inline SDL_GPUShaderCreateInfo fc_gpu_shader(FcGpuProgram p,SDL_GPUShaderStage stage,
                                                   const Uint8 *code,size_t size){
    bool vertex=stage==SDL_GPU_SHADERSTAGE_VERTEX;
    return (SDL_GPUShaderCreateInfo){
        .stage=stage,.code=code,.code_size=size,.entrypoint=p.entry,.format=p.format,
        .num_storage_textures=vertex?0:3,.num_uniform_buffers=vertex?1:2
    };
}

#endif

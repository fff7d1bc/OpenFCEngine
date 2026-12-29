/* Exercise both build choices without a display or shader compiler. */
#include <assert.h>
#include <string.h>
#include "rendering/gpu/gpu_program.h"

static void check(bool metal){
    FcGpuProgram p=fc_gpu_program(metal);
    FcGpuProgram other=fc_gpu_program(!metal);
    SDL_GPUShaderFormat format=metal?SDL_GPU_SHADERFORMAT_MSL:SDL_GPU_SHADERFORMAT_SPIRV;
    assert(!strcmp(p.driver,metal?"metal":"vulkan"));
    assert(!strcmp(p.label,metal?"METAL":"VULKAN"));
    assert(!strcmp(p.language,metal?"MSL":"SPIR-V"));
    assert(fc_gpu_compatible(metal,p.driver,format,true,true));
    assert(fc_gpu_compatible(metal,p.label,format,true,true));
    assert(fc_gpu_compatible(metal,p.driver,format|other.format,true,true));
    assert(!fc_gpu_compatible(metal,NULL,format,true,true));
    assert(strstr(SDL_GetError(),"unknown"));
    assert(!fc_gpu_compatible(metal,other.driver,format,true,true));
    assert(strstr(SDL_GetError(),other.driver));
    assert(!fc_gpu_compatible(metal,p.driver,other.format,true,true));
    assert(strstr(SDL_GetError(),p.language));
    assert(!fc_gpu_compatible(metal,p.driver,format,false,true));
    assert(strstr(SDL_GetError(),"R8_UINT"));
    assert(!fc_gpu_compatible(metal,p.driver,format,true,false));
    assert(strstr(SDL_GetError(),"R16_UINT"));

    const Uint8 code[]={1,2,3,4};
    for(int fs=0;fs<=1;fs++){
        SDL_GPUShaderStage stage=fs?SDL_GPU_SHADERSTAGE_FRAGMENT:SDL_GPU_SHADERSTAGE_VERTEX;
        SDL_GPUShaderCreateInfo info=fc_gpu_shader(metal,stage,code,sizeof code);
        assert(info.stage==stage && info.code==code && info.code_size==sizeof code);
        assert(!strcmp(info.entrypoint,metal?"main0":"main") && info.format==format);
        assert(info.num_uniform_buffers==(fs?2:1));
        assert(info.num_storage_textures==(fs?3:0));
        assert(!info.num_samplers && !info.num_storage_buffers && !info.props);
    }
}

int main(void){
    /* The fallback target never links a generated program. */
    assert(!fc_built_gpu());
    check(false);
    check(true);
    return 0;
}

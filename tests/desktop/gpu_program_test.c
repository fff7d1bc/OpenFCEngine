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
    assert(p.automatic==!metal);
    for(int automatic=0;automatic<=1;automatic++){
        FcRendererChoice want=automatic?FC_RENDER_GPU:FC_RENDER_GL;
        assert(fc_gpu_select(p,NULL,automatic)==want);
        assert(fc_gpu_select(p,"",automatic)==want);
        assert(fc_gpu_select(p,"AUTO",automatic)==want);
        assert(fc_gpu_select(p,p.driver,automatic)==FC_RENDER_GPU);
        assert(fc_gpu_select(p,p.label,automatic)==FC_RENDER_GPU);
        assert(fc_gpu_select(p,"opengl",automatic)==FC_RENDER_GL);
        assert(fc_gpu_select(p,other.driver,automatic)==FC_RENDER_UNAVAILABLE);
        assert(fc_gpu_select(p,"unknown",automatic)==FC_RENDER_UNAVAILABLE);
    }

    assert(fc_gpu_compatible(p,p.driver,format,true,true));
    assert(fc_gpu_compatible(p,p.driver,format|other.format,true,true));
    assert(!fc_gpu_compatible(p,NULL,format,true,true));
    assert(strstr(SDL_GetError(),"unknown"));
    assert(!fc_gpu_compatible(p,other.driver,format,true,true));
    assert(strstr(SDL_GetError(),other.driver));
    assert(!fc_gpu_compatible(p,p.driver,other.format,true,true));
    assert(strstr(SDL_GetError(),p.language));
    assert(!fc_gpu_compatible(p,p.driver,format,false,true));
    assert(strstr(SDL_GetError(),"R8_UINT"));
    assert(!fc_gpu_compatible(p,p.driver,format,true,false));
    assert(strstr(SDL_GetError(),"R16_UINT"));

    const Uint8 code[]={1,2,3,4};
    for(int fs=0;fs<=1;fs++){
        SDL_GPUShaderStage stage=fs?SDL_GPU_SHADERSTAGE_FRAGMENT:SDL_GPU_SHADERSTAGE_VERTEX;
        SDL_GPUShaderCreateInfo info=fc_gpu_shader(p,stage,code,sizeof code);
        assert(info.stage==stage && info.code==code && info.code_size==sizeof code);
        assert(!strcmp(info.entrypoint,metal?"main0":"main") && info.format==format);
        assert(info.num_uniform_buffers==(fs?2:1));
        assert(info.num_storage_textures==(fs?3:0));
        assert(!info.num_samplers && !info.num_storage_buffers && !info.props);
    }
}

int main(void){
    check(false);
    check(true);
    return 0;
}

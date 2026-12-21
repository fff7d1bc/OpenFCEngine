/* Transport between the 16-bit model format and 32-bit actor poses. */
#include "recomp_types.h"
#include "native_packed.h"
#include "rewrite_packed.h"

static uint32_t model_read_word(uint32_t p) {
    uint32_t v=MEM32(p);
    return v;
}
static uint16_t model_read_half(uint32_t p) {
    uint16_t v=MEM16(p);
    return v;
}
static void model_write_half(uint32_t p,uint16_t v) {
    MEM16(p)=v;
}
static void model_write_word(uint32_t p,uint32_t v) {
    MEM32(p)=v;
}
static const FcPackedIO model_io={model_read_half,model_read_word,model_write_half,model_write_word};

static void model_add(uint32_t left,uint32_t right) {
    g_flag_k=FK_ADD;
    g_flag_a=left;
    g_flag_b=right;
    g_flag_cf=left+right<left;
}

void fc_guest_model_point(void) {
    uint32_t sp=g_esp,in=MEM32(sp+8),pose=MEM32(sp+4),out=MEM32(sp+12);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_edi;
    FcModelPoint p=fc_model_point(&model_io,pose,in,out);
    g_eax=pose;
    g_ecx=p.translation;
    g_edx=p.x_term;
    model_add(p.projected,p.translation);
    g_esp=sp+4;
}

static void transform_models(FcPackedMode mode) {
    /* The three frame layouts retain different coefficients in the
       first argument slot. Each end cursor replaces the third argument. */
    static const int offsets[3][12]={
        {-40,-28,-16,  4,-32,-12,-44,-24,-8,-36,-20,-4},
        {  4,-28,-16,-44,-32,-12,-40,-24,-8,-36,-20,-4},
        {  4,-20,-12,-32,-16, -4,-28,-24,-8}
    };
    uint32_t sp=g_esp,count=MEM32(sp+16);
    unsigned frame=mode==FC_MODEL_VECTOR?32u:44u;
    g_eax=count;
    if (count && !(count>>31)) {
        uint32_t pose=MEM32(sp+4),in=MEM32(sp+8),out=MEM32(sp+12);
        MEM32(sp-frame-4)=g_edi;
        MEM32(sp-frame-8)=g_esi;
        if (mode!=FC_MODEL_WORLD) MEM32(sp-frame-12)=g_ebp;
        MEM32(sp-frame-(mode==FC_MODEL_WORLD?12:16))=g_ebx;
        FcModelBatch batch;
        fc_model_batch(&model_io,mode,pose,in,out,count,&batch);
        for (unsigned j=0;j<(mode==FC_MODEL_VECTOR?9u:12u);j++)
            MEM32(sp+offsets[mode][j])=batch.coefficient[j];
        MEM32(sp+12)=out+count*(mode==FC_MODEL_WORLD?12u:8u);
        MEM32(sp+16)=0;
        g_eax=0;
        g_ecx=batch.last_y;
        g_edx=batch.last_z;
    }
    model_add(sp-frame,frame);
    g_esp=sp+4;
}
void fc_guest_model_world(void) { transform_models(FC_MODEL_WORLD); }
void fc_guest_model_local(void) { transform_models(FC_MODEL_LOCAL); }
void fc_guest_model_vector(void) { transform_models(FC_MODEL_VECTOR); }

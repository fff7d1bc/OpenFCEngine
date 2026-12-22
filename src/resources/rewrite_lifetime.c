/* PC transport for resources owned by a mission or effect.
   Preserve the allocation category and order, the exact lifetime of the
   backing records, and any borrowed pointers in guest-visible memory. */
#include "native_lifetime.h"
#include "gameplay/missions/native_region.h"
#include "rendering/effects/rewrite_sprite_layout.h"
#include "gameplay/weapons/rewrite_pulse_layout.h"
#include "rendering/effects/rewrite_dome_layout.h"
#include "gameplay/weapons/rewrite_area_layout.h"
#include "gameplay/actors/rewrite_prop_layout.h"
#include "gameplay/missions/rewrite_region_layout.h"
#include "gameplay/scripts/rewrite_schedule_layout.h"
#include "rewrite_resource_layout.h"
#include "rendering/rewrite_draw_layout.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "rendering/effects/native_cloud.h"
#include "rendering/effects/native_strand.h"
#include "rendering/effects/rewrite_strand_layout.h"
#include "math/native_vector.h"
#include "rewrite_resources_frame.h"
#ifdef FC_DESKTOP_PLAYER
#include "rendering/opengl/texture_source.h"
#endif

enum {
    LIFE_ATTACHMENTS=0x4a13e4,
    LIFE_MODEL_FLAGS=0x511c04, LIFE_MODEL_VERTICES=0x4a0f58, LIFE_MODEL_AUX=0x4a074c,
    LIFE_CLOUD_TOTAL=0x511c00,
    LIFE_CAMERAS=0x4a1d44, LIFE_CAMERA_SERIAL=0x4a1d48, LIFE_FONT_COUNT=0x4a28c0,
    LIFE_FRAGMENT_BASE=0x4a2900, LIFE_FRAGMENT_HEAD=0x4a2904, LIFE_STRANDS=0x4a2ab0,
    LIFE_NORM_TABLE=0x4a2b58, LIFE_PYR_TABLE=0x4a2bfc, LIFE_PYR_COUNT=0x4a2c00,
    LIFE_SPAWNS=0x4a2fbc, LIFE_VIEW_ARRAYS=0x4a31a0, LIFE_VIEW_WORK=0x4a3ab4,
    LIFE_CPTC=0x4a31a8, LIFE_PAIRS=0x4a31b0, LIFE_FLIGHT=0x4a3ae4
};

static inline void life_save_pair(uint32_t sp) {
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
}

static inline void life_return_pair(uint32_t sp) {
    g_edi=MEM32(sp-8);
    fc_frame_return_esi(sp);
}

static inline void life_save_list(uint32_t sp) {
    MEM32(sp-4)=g_ebx;
    life_save_pair(sp-4);
}

static inline void life_return_list(uint32_t sp) {
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* Release a nullable pointer without implicitly clearing its owner.
   Some owners deliberately leave the old value until the next init. */
static inline void life_release_if(uint32_t frame,uint32_t site,uint32_t cell) {
    g_eax=resources_word(cell);
    player_test(g_eax);
    if (g_eax) RESOURCES_INVOKE(frame,site,FC_ENTRY(fc_guest_poolfree),g_eax);
}

static inline void life_release_chain(uint32_t root,uint32_t link,uint32_t site,void (*release)(void)) {
    uint32_t sp=g_esp;
    g_eax=resources_word(root);
    player_test(g_eax);
    if (g_eax) {
        MEM32(sp-4)=g_esi;
        do {
            g_esi=resources_word(g_eax+link);
            RESOURCES_INVOKE(sp-4,site,release,g_eax);
            g_eax=g_esi;
            player_test(g_eax);
        } while (g_eax);
        g_esi=MEM32(sp-4);
    }
    resources_store(root,0);
    g_esp=sp+4;
}

static inline void life_descriptor(uint32_t record) {
    g_eax=resources_word(record+0x1c);
    g_ecx=resources_word(record+0x20);
    g_edx=resources_word(record);
}

void fc_guest_tosretain(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    RESOURCES_INVOKE(sp-4,0x417296,FC_ENTRY(fc_guest_descriptoradd),g_esi);
    life_descriptor(g_esi);
    RESOURCES_INVOKE(sp-4,0x4172ae,FC_ENTRY(fc_guest_chunkbody),g_edx,g_ecx,0x74544f53,g_eax);
    resources_store(0x4a0408,g_eax);
    fc_frame_return_esi(sp);
}

void fc_guest_areameshcreate(void) {
    uint32_t sp=g_esp,frame=sp-16;
    int16_t requested=(int16_t)MEM16(sp+4);
    fc_frame_save(sp);
    FcAreaMeshLayout mesh=fc_area_mesh_layout(requested);
    if (requested>0 && requested<=512) g_ecx=512u/requested;
    g_edi=mesh.step;
    g_ebx=mesh.rows;
    g_eax=mesh.rows-1;
    g_edx=512%mesh.step;
    player_flags(FK_INC,g_eax,1,0);
    RESOURCES_INVOKE(frame,0x417d21,FC_ENTRY(fc_guest_poolalloc),PC_DOME_BYTES,1);
    g_esi=g_eax;
    player_test(g_esi);
    if (!g_esi) {
        fc_frame_return(sp);
        return;
    }
    g_ebp=mesh.rows-1;
    resources_store16(g_esi+PC_DOME_VERTEX_COUNT,mesh.vertices);
    resources_store8(g_esi+PC_DOME_COLUMN_STEPS,mesh.columns-1);
    g_eax=fc_frame_low8(mesh.columns,g_ebp);
    g_ecx=(uint32_t)(int16_t)mesh.vertices*8;
    g_edx=mesh.faces;
    resources_store16(g_esi+PC_DOME_FACE_COUNT,g_edx);
    resources_store8(g_esi+PC_DOME_ROW_STEPS,g_eax);
    player_flags(FK_NARROW(FK_DEC,24),mesh.rows<<24,1u<<24,0);
    RESOURCES_INVOKE(frame,0x417d6b,FC_ENTRY(fc_guest_poolalloc),g_ecx,1);
    resources_store(g_esi+PC_DOME_VERTICES,g_eax);
    player_test(g_eax);
    if (g_eax) {
        g_eax=resources_i16(g_esi+PC_DOME_FACE_COUNT);
        g_edx=5*g_eax;
        RESOURCES_INVOKE(frame,0x417d93,FC_ENTRY(fc_guest_poolalloc),g_edx,1);
        resources_store(g_esi+PC_DOME_FACES,g_eax);
        player_test(g_eax);
        if (!g_eax) {
            g_eax=resources_word(g_esi+PC_DOME_VERTICES);
            RESOURCES_INVOKE(frame,0x417da5,FC_ENTRY(fc_guest_poolfree),g_eax);
            RESOURCES_INVOKE(frame,0x417dae,FC_ENTRY(fc_guest_poolfree),g_esi);
            player_test(g_eax=0);
            fc_frame_return(sp);
            return;
        }
    } else {
        RESOURCES_INVOKE(frame,0x417d7a,FC_ENTRY(fc_guest_poolfree),g_esi);
        player_test(g_eax=0);
        fc_frame_return(sp);
        return;
    }
    /* The projection buffers are shared. Only vertices and faces belong
       to this instance. The two child calls retain the unused high lanes. */
    unsigned mode=MEM8(sp+8);
    resources_store8(g_esi+PC_DOME_FLAGS,mode);
    if (mode&FC_DOME_HALF_COLUMN_STEPS) {
        int8_t steps=(int8_t)resources_byte(g_esi+PC_DOME_COLUMN_STEPS);
        resources_store8(g_esi+PC_DOME_COLUMN_STEPS,steps>>1);
    }
    g_ecx=resources_word(PC_TERRAIN_POINTS);
    g_eax=fc_frame_low16(g_eax,mode&FC_DOME_SHAPED);
    player_flags(FK_NARROW(FK_TEST,24),mode<<24,(uint32_t)FC_DOME_SHAPED<<24,0);
    resources_store(g_esi+PC_DOME_POINTS,g_ecx);
    g_ecx=resources_word(g_esi+PC_DOME_VERTICES);
    g_edx=resources_word(LIFE_MODEL_FLAGS);
    MEM32(frame-4)=g_eax;
    MEM32(frame-8)=g_edi;
    MEM32(frame-12)=g_ecx;
    resources_store(g_esi+PC_DOME_MASKS,g_edx);
    resources_call(0x417de8,FC_ENTRY(fc_guest_ringmesh),frame-16,3);
    g_edx=fc_frame_low16(g_edx,resources_half(g_esi+PC_DOME_VERTEX_COUNT));
    MEM32(frame-4)=g_edx;
    MEM32(frame-8)=mesh.columns;
    g_eax=resources_word(g_esi+PC_DOME_FACES);
    MEM32(frame-12)=g_ebx;
    MEM32(frame-16)=g_eax;
    resources_call(0x417dff,FC_ENTRY(fc_guest_domerow),frame-20,4);
    g_eax=g_esi;
    fc_frame_return(sp);
}

void fc_guest_areameshfree(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    g_eax=resources_word(g_esi+PC_DOME_VERTICES);
    RESOURCES_INVOKE(sp-4,0x418058,FC_ENTRY(fc_guest_poolfree),g_eax);
    g_ecx=resources_word(g_esi+PC_DOME_FACES);
    RESOURCES_INVOKE(sp-4,0x418064,FC_ENTRY(fc_guest_poolfree),g_ecx);
    RESOURCES_INVOKE(sp-4,0x41806d,FC_ENTRY(fc_guest_poolfree),g_esi);
    fc_frame_return_esi(sp);
}

void fc_guest_regionclear(void) {
    life_release_chain(PC_REGION_HEAD,PC_REGION_NEXT,0x41fd2e,FC_ENTRY(fc_guest_poolfree));
}

void fc_guest_load_mission_region(void) {
    uint32_t sp=g_esp,f=sp-12;
    MEM32(sp-4)=g_ebp;
    g_ebp=MEM32(sp+4);
    life_save_pair(sp-4);
    life_descriptor(g_ebp);
    RESOURCES_INVOKE(f,0x41fd68,FC_ENTRY(fc_guest_chunkbody),g_edx,g_ecx,0x74414354,g_eax);
    g_edi=g_eax-4;
    player_sub(g_eax,4);
    RESOURCES_INVOKE(f,0x41fd79,FC_ENTRY(fc_guest_poolalloc),PC_REGION_BYTES,3);
    g_esi=g_eax;
    /* Publish the new head before terrain lookup. Reused storage has an
       untouched halfword between the Z center and the region ID. */
    g_eax=resources_word(PC_REGION_HEAD);
    resources_store(g_esi+PC_REGION_NEXT,g_eax);
    resources_store(PC_REGION_HEAD,g_esi);
    resources_store(g_esi+PC_REGION_SCRIPT,resources_word(g_ebp+PC_REGION_DESCRIPTOR_SCRIPT));
    resources_store(g_esi+PC_REGION_ID,resources_word(g_edi+PC_REGION_DATA_ID));
    g_ecx=g_edi+PC_REGION_DATA_X;
    resources_store16(g_esi+PC_REGION_X,resources_word(g_ecx)>>8);
    g_edx=fc_shift_signed(resources_word(g_edi+PC_REGION_DATA_Z),8);
    resources_store16(g_esi+PC_REGION_Z,g_edx);
    int8_t selector=(int8_t)resources_byte(g_edi+PC_REGION_LAYER);
    g_eax=fc_region_layer(selector);
    if (selector==0) player_test(g_eax);
    else if (selector==1) player_sub(1,1);
    else player_sub((uint32_t)selector,2);
    RESOURCES_INVOKE(f,0x41fdcf,FC_ENTRY(fc_guest_floorshift),g_ecx,g_eax);
    resources_store16(g_esi+PC_REGION_Y,g_eax>>8);
    int16_t width=(int16_t)resources_half(g_edi+PC_REGION_LENGTH_X);
    resources_store16(g_esi+PC_REGION_HALF_X,fc_region_half_extent(width));
    int16_t height=(int16_t)resources_half(g_edi+PC_REGION_LENGTH_Y);
    resources_store16(g_esi+PC_REGION_HALF_Y,fc_region_half_extent(height));
    int16_t extent=(int16_t)resources_half(g_edi+PC_REGION_LENGTH_Z);
    g_edx=extent<0?UINT32_MAX:0;
    g_eax=(uint32_t)fc_region_half_extent(extent);
    player_shift(g_eax,((uint32_t)extent-g_edx)&1);
    resources_store16(g_esi+PC_REGION_HALF_Z,g_eax);
    g_eax=fc_frame_low16(g_eax,resources_half(g_edi+PC_REGION_DATA_FILTER));
    resources_store16(g_esi+PC_REGION_FILTER,g_eax);
    g_ecx=fc_frame_low8(g_ecx,resources_byte(g_edi+PC_REGION_DATA_FLAGS));
    resources_store8(g_esi+PC_REGION_FLAGS,g_ecx);
    resources_store(g_esi+PC_REGION_ACTOR,0);
    resources_store(g_esi+PC_REGION_ACTOR_ID,UINT32_MAX);
    resources_store8(g_esi+PC_REGION_PENDING,0);
    resources_call(0x41fe25,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    player_flags(FK_TEST,g_eax,255,0);
    g_eax&=255;
    MEM32(f-4)=g_ebp;
    resources_store16(g_esi+PC_REGION_DELAY,g_eax);
    resources_call(0x41fe34,FC_ENTRY(fc_guest_poolfree),f-8,1);
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebp=MEM32(f+8);
    g_esp=sp+4;
}

void fc_guest_modelworkinit(void) {
    uint32_t sp=g_esp;
    RESOURCES_INVOKE(sp,0x426d67,FC_ENTRY(fc_guest_poolalloc),1024,2);
    resources_store(LIFE_MODEL_FLAGS,g_eax);
    RESOURCES_INVOKE(sp,0x426d7b,FC_ENTRY(fc_guest_poolalloc),2048,2);
    resources_store(LIFE_MODEL_VERTICES,g_eax);
    RESOURCES_INVOKE(sp,0x426d8f,FC_ENTRY(fc_guest_poolalloc),256,2);
    resources_store(LIFE_MODEL_AUX,g_eax);
    resources_store16(0x4a0750,0);
    g_esp=sp+4;
}

void fc_guest_modelworkfree(void) {
    uint32_t sp=g_esp;
    g_eax=resources_word(LIFE_MODEL_FLAGS);
    RESOURCES_INVOKE(sp,0x426dd6,FC_ENTRY(fc_guest_poolfree),g_eax);
    g_ecx=resources_word(LIFE_MODEL_VERTICES);
    RESOURCES_INVOKE(sp,0x426de5,FC_ENTRY(fc_guest_poolfree),g_ecx);
    g_edx=resources_word(LIFE_MODEL_AUX);
    RESOURCES_INVOKE(sp,0x426df4,FC_ENTRY(fc_guest_poolfree),g_edx);
    g_esp=sp+4;
}

void fc_guest_cloudcreate(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    RESOURCES_INVOKE(sp-4,0x42ad58,FC_ENTRY(fc_guest_poolalloc),0xac,1);
    g_esi=g_eax;
    player_test(g_esi);
    if (g_esi) {
        g_eax=MEM32(sp+4);
        RESOURCES_INVOKE(sp-4,0x42ad6e,FC_ENTRY(fc_guest_cloudprepare),g_esi,g_eax);
        fc_frame_test_value8(g_eax);
        if ((uint8_t)g_eax) {
            g_ecx=fc_frame_low16(g_ecx,resources_half(g_esi+0x8a));
            resources_store(g_esi+0x24,0x42b1e0);
            resources_store16(g_esi+8,g_ecx);
            resources_store16(g_esi+10,0);
            g_eax=g_esi;
        } else {
            RESOURCES_INVOKE(sp-4,0x42ad7b,FC_ENTRY(fc_guest_poolfree),g_esi);
            player_test(g_eax=0);
        }
    }
    fc_frame_return_esi(sp);
}

static int life_cloud_limits(uint32_t frame,uint32_t d) {
    /* The definition itself is edited. Pressure only halves a burst
       above ten, after resolving the sentinel and the 700 point cap. */
    if (resources_half(d+0x36)==65535) resources_store16(d+0x36,resources_half(d+0x34));
    if ((int16_t)resources_half(d+0x36)>700) resources_store16(d+0x36,700);
    g_eax=resources_half(d+0x36);
    g_ebx=0;
    if ((int16_t)g_eax<=0) return 0;
    uint32_t burst=resources_half(d+0x34);
    player_flags(FK_NARROW(FK_CMP,16),burst<<16,g_eax<<16,burst<g_eax);
    if ((int16_t)burst>(int16_t)g_eax) resources_store16(d+0x34,g_eax);
    resources_call(0x42ae04,FC_ENTRY(fc_guest_poolpressure),frame-4,0);
    if (g_eax==1) {
        burst=resources_half(d+0x34);
        if ((int16_t)burst>10) {
            resources_store16(d+0x36,(int16_t)resources_half(d+0x36)>>1);
            resources_store16(d+0x34,burst>>1);
        }
    }
    return 1;
}

static void life_cloud_style(uint32_t owner,uint32_t d) {
    resources_store16(owner+0x8a,resources_half(d+0x36));
    resources_store16(owner+0x88,resources_half(d+0x34));
    resources_store(owner+0x6c,0);
    resources_store(owner+0x68,0);
    resources_store16(owner+0x7c,resources_half(d+0x44));
    resources_store16(owner+0x72,resources_half(d+0x3c));
    for (unsigned i=0;i<6;i++) resources_store8(owner+0x8f+i,resources_byte(d+0x51+i));
    static const uint8_t fields[][2]={
        {0x80,0x38},{0x82,0x3a},{0x7e,0x46},{0x9c,0x48},{0x9e,0x4a},{0x84,0x4c},{0x86,0x4e}
    };
    for (unsigned i=0;i<sizeof fields/sizeof *fields;i++)
        resources_store16(owner+fields[i][0],resources_half(d+fields[i][1]));
    resources_store8(owner+0xa2,resources_byte(d+0x5e)&15);
    resources_store8(owner+0xa3,resources_byte(d+0x5f)&15);
    int magnitude=(int16_t)resources_half(d+0x58);
    resources_store16(owner+0xa6,magnitude);
    if (magnitude<0) resources_store16(owner+0xa6,-magnitude);
    int8_t bands=(int8_t)resources_byte(d+0x50);
    resources_store8(owner+0x8e,bands);
    int limited=fc_cloud_bands(bands);
    if (limited!=bands) resources_store8(owner+0x8e,limited);
    resources_store8(owner+0x8c,resources_byte(d+0x5a));
    resources_store8(owner+0x8d,resources_byte(d+0x5b));
    resources_store16(owner+0xa0,resources_half(d+0x5c));
}

static int life_cloud_points(uint32_t frame,uint32_t owner,uint32_t d) {
    g_edx=frame+12;
    uint32_t pitch=resources_i16(d+0x40);
    g_ecx=resources_i16(d+0x3e);
    g_eax=0u-pitch;
    player_sub(0,pitch);
    RESOURCES_INVOKE(frame,0x42af5a,FC_ENTRY(fc_guest_worldbasis),g_ecx,g_eax,0,g_edx);
    uint32_t x=MEM32(frame+36),y=MEM32(frame+40);
    resources_store16(owner+0x76,fc_cloud_component(x,resources_i16(d+0x42)));
    uint32_t z=MEM32(frame+44);
    resources_store16(owner+0x78,fc_cloud_component(y,resources_i16(d+0x42)));
    g_ecx=resources_i16(d+0x42);
    resources_store16(owner+0x7a,fc_cloud_component(z,g_ecx));
    MEM32(frame-4)=1;
    g_eax=resources_i16(owner+0x8a);
    g_edx=g_eax*28;
    player_shift(g_edx,(g_eax*7>>30)&1);
    MEM32(frame-8)=g_edx;
    resources_call(0x42afb5,FC_ENTRY(fc_guest_poolalloc),frame-12,2);
    resources_store(owner+0x6c,g_eax);
    if (!g_eax) return 0;

    /* Link consecutive 28-byte slots, retaining the current root and
       count reads as links become visible. */
    uint32_t last=resources_i16(owner+0x8a)-1;
    uint32_t i=0;
    while ((int32_t)i<(int32_t)last) {
        uint32_t point=resources_word(owner+0x6c)+28*i;
        g_edi=point+28;
        resources_store(point,g_edi);
        ++i;
        last=resources_i16(owner+0x8a)-1;
    }
    uint32_t base=resources_word(owner+0x6c);
    MEM32(frame-4)=owner;
    resources_store(base+28*i,0);
    uint32_t head=resources_word(owner+0x6c);
    g_ecx=resources_i16(owner+0x72)<<12;
    resources_store(owner+0x64,head);
    resources_store(owner+0x68,0);
    g_eax=(int32_t)g_ecx>0;
    g_edx=fc_cloud_gravity(g_ecx,-1);
    player_add(g_edx-g_eax,g_eax);
    resources_store16(owner+0xa4,0);
    resources_store16(owner+0x74,0);
    resources_store16(owner+0x70,0);
    resources_store16(owner+0x72,g_edx);
    resources_call(0x42b039,FC_ENTRY(fc_guest_particle_initialize),frame-8,1);

    /* Initial points can be cached separately. Failure of this optional
       allocation does not turn a successfully prepared owner into failure. */
    g_eax=fc_frame_low16(g_eax,resources_half(owner+0x88));
    if ((int16_t)g_eax<(int16_t)resources_half(owner+0x8a)) {
        g_eax=(uint32_t)(int16_t)g_eax;
        g_ecx=g_eax*28;
        player_shift(g_ecx,(g_eax*7>>30)&1);
        RESOURCES_INVOKE(frame,0x42b061,FC_ENTRY(fc_guest_poolalloc),g_ecx,1);
        resources_store(owner+0xa8,g_eax);
    } else resources_store(owner+0xa8,0);
    return 1;
}

void fc_guest_cloudprepare(void) {
    uint32_t sp=g_esp,f=sp-48;
    life_save_list(sp-36);
    g_esi=MEM32(sp+4);
    g_edi=MEM32(sp+8);
    player_sub(sp,36);
    RESOURCES_INVOKE(f,0x42adc0,FC_ENTRY(fc_guest_effectinit),g_esi,g_edi);
    int ready=life_cloud_limits(f,g_edi);
    if (ready) {
        life_cloud_style(g_esi,g_edi);
        ready=life_cloud_points(f,g_esi,g_edi);
    }
    g_eax=fc_frame_low8(g_eax,ready);
    life_return_list(sp-36);
    player_add(sp-36,36);
    g_esp=sp+4;
}

void fc_guest_cloudfree(void) {
    uint32_t sp=g_esp;
    g_edx=resources_word(LIFE_CLOUD_TOTAL);
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    g_eax=resources_i16(g_esi+0xa4);
    g_edx-=g_eax;
    resources_store(LIFE_CLOUD_TOTAL,g_edx);
    life_release_if(sp-4,0x42b335,g_esi+0xa8);
    g_ecx=resources_word(g_esi+0x6c);
    RESOURCES_INVOKE(sp-4,0x42b341,FC_ENTRY(fc_guest_poolfree),g_ecx);
    RESOURCES_INVOKE(sp-4,0x42b34a,FC_ENTRY(fc_guest_poolfree),g_esi);
    fc_frame_return_esi(sp);
}

void fc_guest_load_effect_aggregate(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    life_descriptor(g_esi);
    RESOURCES_INVOKE(sp-4,0x42bda5,FC_ENTRY(fc_guest_chunkbody),g_edx,g_ecx,0x74414354,g_eax);
    player_sub(g_eax,4);
    g_eax-=4;
    RESOURCES_INVOKE(sp-4,0x42bdb1,FC_ENTRY(fc_guest_aggregatebind),g_eax);
    RESOURCES_INVOKE(sp-4,0x42bdba,FC_ENTRY(fc_guest_poolfree),g_esi);
    fc_frame_return_esi(sp);
}

void fc_guest_aggregatebind(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    life_release_if(sp-4,0x42bde6,PC_FX_AGGREGATES+4*resources_byte(g_esi+20));
    RESOURCES_INVOKE(sp-4,0x42bdf2,FC_ENTRY(fc_guest_poolalloc),28,2);
    g_ecx=resources_byte(g_esi+20);
    resources_store(PC_FX_AGGREGATES+4*g_ecx,g_eax);
    g_edx=resources_byte(g_esi+20);
    uint32_t first=resources_byte(g_esi+24);
    g_eax=resources_word(PC_FX_AGGREGATES+4*g_edx);
    resources_store8(g_eax,first);
    for (unsigned i=1;i<4;i++) resources_store8(g_eax+i,resources_byte(g_esi+24+i));
    resources_store8(g_eax+26,resources_byte(g_esi+21));
    for (unsigned i=4;i<=20;i+=4) {
        uint32_t word=resources_word(g_esi+24+i);
        resources_store(g_eax+i,word);
        if (i==16) g_ecx=word;
        if (i==20) g_edx=word;
    }
    g_ecx=fc_frame_low16(g_ecx,resources_half(g_esi+22));
    resources_store16(g_eax+24,g_ecx);
    fc_frame_return_esi(sp);
}

void fc_guest_proximityplace(void) {
    uint32_t sp=g_esp,f=sp-52;
    fc_frame_save(sp-36);
    g_esi=MEM32(sp+4);
    int reuse=0;
    uint32_t status=g_esi?resources_byte(g_esi+0x32):0;
    if (status&1) {
        player_flags(FK_NARROW(FK_TEST,24),status<<24,1u<<24,0);
        RESOURCES_INVOKE(f,0x42c1b1,FC_ENTRY(fc_guest_poolalloc),76,2);
        g_edi=g_eax;
        g_eax=f+16;
        resources_store8(g_edi+0x49,4);
        MEM32(f-4)=g_eax;
        uint32_t pitch=resources_i16(g_esi+0x1a);
        g_edx=resources_i16(g_esi+0x18);
        g_ecx=0u-pitch;
        player_sub(0,pitch);
        MEM32(f-8)=0;
        MEM32(f-12)=g_ecx;
        MEM32(f-16)=g_edx;
        resources_call(0x42c1d2,FC_ENTRY(fc_guest_worldbasis),f-20,4);
        /* Offset the horizontal coordinates in a private packet. The
           terrain sample still uses the original, unshifted position. */
        g_ecx=g_esi+8;
        g_eax=g_edi+16;
        resources_store(g_eax,resources_word(g_ecx));
        MEM32(f-4)=0;
        g_ebp=resources_word(g_ecx+4);
        MEM32(f-8)=0;
        resources_store(g_eax+4,g_ebp);
        MEM32(f-12)=0;
        uint32_t z=resources_word(g_ecx+8);
        MEM32(f-16)=g_ecx;
        resources_store(g_eax+8,z);
        uint32_t axis=MEM32(f+40);
        g_edx=fc_cloud_inherit(axis,resources_i16(g_esi+0x1c));
        g_ebx=resources_word(g_eax);
        player_add(g_ebx,g_edx);
        g_ebx+=g_edx;
        resources_store(g_eax,g_ebx);
        resources_call(0x42c212,FC_ENTRY(fc_guest_floorquery),f-20,4);
        axis=MEM32(f+44);
        g_ebx=resources_word(g_edi+24);
        g_eax+=fc_cloud_inherit(axis,resources_i16(g_esi+0x1c));
        resources_store(g_edi+20,g_eax);
        axis=MEM32(f+48);
        g_ecx=resources_i16(g_esi+0x1c);
        g_eax=fc_cloud_inherit(axis,g_ecx);
        player_add(g_ebx,g_eax);
        g_ebx+=g_eax;
        MEM32(f-4)=g_edi;
        resources_store(g_edi+24,g_ebx);
        g_edx=resources_word(PC_FX_BANK);
        g_eax=fc_frame_low8(g_eax,resources_byte(g_esi+20));
        MEM32(f-8)=0;
        MEM32(f-12)=g_edx;
        MEM32(f-16)=g_eax;
        resources_call(0x42c257,FC_ENTRY(fc_guest_proximityqueue),f-20,4);
        /* Even a reused definition receives its own placement request. */
        g_ecx=resources_word(PC_FX_BANK);
        g_edx=resources_byte(g_esi+20);
        g_ecx=(g_ecx<<8)+g_edx;
        g_eax=resources_word(PC_FX_DEFINITIONS+4*g_ecx);
        reuse=g_eax && (resources_byte(g_eax+0x32)&1);
    }
    g_eax=fc_frame_low8(g_eax,reuse);
    fc_frame_return(sp-36);
    player_add(sp-36,36);
    g_esp=sp+4;
}

void fc_guest_proximityqueue(void) {
    uint32_t sp=g_esp;
    RESOURCES_INVOKE(sp,0x42e524,FC_ENTRY(fc_guest_poolalloc),PC_FX_REQUEST_BYTES,1);
    player_test(g_eax);
    if (g_eax) {
        uint32_t id=MEM8(sp+4);
        g_edx=MEM32(sp+8);
        resources_store8(g_eax+PC_FX_REQUEST_ID,id);
        g_ecx=MEM32(sp+12);
        player_test(g_ecx);
        resources_store(g_eax+PC_FX_REQUEST_NEXT,0);
        resources_store8(g_eax+PC_FX_REQUEST_FLAGS,0);
        resources_store(g_eax+PC_FX_REQUEST_BANK,g_edx);
        resources_store(g_eax+PC_FX_REQUEST_OWNER,g_ecx);
        if (g_ecx) resources_store(g_eax+PC_FX_REQUEST_OWNER_ID,resources_word(g_ecx+PC_ACTOR_ID));
        g_edx=MEM32(sp+16);
        resources_store(g_eax+PC_FX_REQUEST_OVERRIDES,g_edx);
        g_ecx=resources_word(PC_FX_PROXIMITY);
        resources_store(g_eax+PC_FX_REQUEST_NEXT,g_ecx);
        resources_store(PC_FX_PROXIMITY,g_eax);
    }
    g_esp=sp+4;
}

/* An expired actor identity can leave a borrowed socket behind. Keep
   a private model while needed, otherwise settle the socket in place. */
static void life_fixed_attachment(uint32_t f,uint32_t link) {
    uint32_t actor=resources_word(link+4);
    g_ebx=link+0x28;
    MEM32(f-4)=g_ebx;
    MEM32(f-8)=0;
    g_eax=actor+0x28;
    player_add(actor,0x28);
    MEM32(f-12)=UINT32_MAX;
    MEM32(f-16)=g_eax;
    g_esi=actor+0x2c;
    g_edi=f+24;
    for (unsigned i=0;i<12;i++,g_esi+=4,g_edi+=4)
        resources_store(g_edi,resources_word(g_esi));
    g_ecx=0;
    resources_call(0x42d9a3,FC_ENTRY(fc_guest_socketselect),f-20,4);
    /* Save translation before overwriting the socket's attached fields
       with the basis from the twelve-word snapshot. */
    g_edx=MEM32(f+64);
    g_eax=MEM32(f+68);
    resources_copy(link+4,f+24,9);
    g_ecx=MEM32(f+60);
    g_edi=resources_word(g_ebx);
    g_esi=resources_word(link+0x2c);
    g_edi+=g_ecx;
    g_ecx=resources_word(link+0x30)+g_eax;
    g_esi+=g_edx;
    resources_store(g_ebx,g_edi);
    g_ebx=MEM32(f+20);
    resources_store(link+0x2c,g_esi);
    resources_store(link+0x30,g_ecx);
    resources_store(link+0x34,0);
}

static void life_detach_model(uint32_t f,uint32_t link) {
    g_eax=resources_word(link+4);
    if (!g_eax) return;
    g_eax=resources_word(g_eax+8);
    g_ecx=resources_word(link+8);
    if (g_eax==g_ecx) return;
    uint32_t flags=resources_byte(link+0x39);
    int copy=!(flags&4);
    if (copy) {
        player_flags(FK_NARROW(FK_TEST,24),flags<<24,4u<<24,0);
        RESOURCES_INVOKE(f,0x42d962,FC_ENTRY(fc_guest_poolalloc),76,1);
        resources_store(link+0x34,g_eax);
        copy=g_eax!=0;
    }
    if (copy) {
        g_esi=resources_word(link+4)+0x28;
        g_edi=g_eax;
        resources_copy(g_edi,g_esi,19);
        g_ecx=0;
        g_esi+=76;
        g_edi+=76;
        resources_store8(link+0x39,resources_byte(link+0x39)|2);
    } else life_fixed_attachment(f,link);
    g_eax=fc_frame_low8(g_eax,resources_byte(link+0x39)|1);
    resources_store8(link+0x38,1);
    resources_store8(link+0x39,g_eax);
}

static void life_settle_model(uint32_t f,uint32_t link) {
    if (!resources_half(link+0x3e))
        resources_store8(link+0x39,resources_byte(link+0x39)|8);
    g_eax=resources_word(link+0x34);
    if (!g_eax) return;
    g_eax=fc_frame_low8(g_eax,resources_byte(link+0x39));
    if ((g_eax&10)!=10) return;
    player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,8u<<24,0);
    g_eax=resources_word(link+0x34);
    resources_copy(link+4,g_eax+4,12);
    g_ecx=0;
    g_edi=link+52;
    g_esi=link+0x28;
    RESOURCES_INVOKE(f,0x42da28,FC_ENTRY(fc_guest_socketselect),g_eax,UINT32_MAX,0,g_esi);
    g_eax=resources_word(link+0x34);
    g_edx=resources_word(g_esi);
    g_edi=resources_word(link+0x30);
    g_edx+=resources_word(g_eax+0x28);
    g_ecx=resources_word(link+0x2c);
    resources_store(g_esi,g_edx);
    g_edx=resources_word(g_eax+0x2c);
    g_ecx+=g_edx;
    MEM32(f-4)=g_eax;
    resources_store(link+0x2c,g_ecx);
    g_ecx=resources_word(g_eax+0x30);
    player_add(g_edi,g_ecx);
    g_edi+=g_ecx;
    resources_store(link+0x30,g_edi);
    resources_call(0x42da53,FC_ENTRY(fc_guest_poolfree),f-8,1);
    uint32_t flags=resources_byte(link+0x39);
    resources_store(link+0x34,0);
    g_edx=fc_frame_low8(g_edx,(flags&0xf5)|1);
    resources_store8(link+0x38,1);
    resources_store8(link+0x39,g_edx);
}

void fc_guest_attachmenttick(void) {
    uint32_t sp=g_esp,f=sp-72;
    MEM32(f+12)=g_ebp;
    g_ebp=resources_word(LIFE_ATTACHMENTS);
    MEM32(f+16)=0;
    if (g_ebp) {
        MEM32(f+8)=g_edi;
        MEM32(f+4)=g_esi;
        MEM32(f)=g_ebx;
        do {
            g_eax=fc_frame_low8(g_eax,resources_byte(g_ebp+0x38));
            g_ebx=resources_word(g_ebp);
            MEM32(f+20)=g_ebx;
            if (!(uint8_t)g_eax) life_detach_model(f,g_ebp);
            life_settle_model(f,g_ebp);
            if (!resources_half(g_ebp+0x3a)) {
                g_eax=MEM32(f+16);
                player_test(g_eax);
                if (g_eax) {
                    g_ecx=resources_word(g_ebp);
                    resources_store(g_eax,g_ecx);
                } else {
                    g_edx=resources_word(g_ebp);
                    resources_store(LIFE_ATTACHMENTS,g_edx);
                }
                MEM32(f-4)=g_ebp;
                resources_store(g_ebp,0);
                resources_call(0x42da99,FC_ENTRY(fc_guest_attachmentfree),f-8,1);
            } else MEM32(f+16)=g_ebp;
            g_ebp=g_ebx;
        } while (g_ebp);
        g_ebx=MEM32(f);
        g_esi=MEM32(f+4);
        g_edi=MEM32(f+8);
    }
    g_ebp=MEM32(f+12);
    player_add(sp-56,56);
    g_esp=sp+4;
}

void fc_guest_attachmentfree(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    uint32_t flags=resources_byte(g_esi+0x39);
    player_flags(FK_NARROW(FK_TEST,24),flags<<24,2u<<24,0);
    if (flags&2) {
        g_eax=resources_word(g_esi+0x34);
        RESOURCES_INVOKE(sp-4,0x42dacf,FC_ENTRY(fc_guest_poolfree),g_eax);
    }
    RESOURCES_INVOKE(sp-4,0x42dad8,FC_ENTRY(fc_guest_poolfree),g_esi);
    fc_frame_return_esi(sp);
}

void fc_guest_attachmentclear(void) {
    life_release_chain(LIFE_ATTACHMENTS,0,0x42e11d,FC_ENTRY(fc_guest_attachmentfree));
}

void fc_guest_proppoolfree(void) {
    uint32_t sp=g_esp;
    g_eax=resources_word(PC_PROP_POOL);
    RESOURCES_INVOKE(sp,0x42f466,FC_ENTRY(fc_guest_poolrelease),g_eax);
    g_eax=resources_word(PC_PROP_GRID);
    player_test(g_eax);
    resources_store(PC_PROP_POOL,0);
    if (g_eax) RESOURCES_INVOKE(sp,0x42f482,FC_ENTRY(fc_guest_poolfree),g_eax);
    g_eax=resources_word(PC_PROP_AUDIO);
    resources_store(PC_PROP_GRID,0);
    player_test(g_eax);
    if (g_eax) RESOURCES_INVOKE(sp,0x42f49e,FC_ENTRY(fc_guest_poolfree),g_eax);
    g_esp=sp+4;
}

void fc_guest_proppoolinit(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=2;
    player_test(g_eax=0);
    MEM32(sp-8)=PC_PROP_BYTES;
    MEM32(sp-12)=250;
    resources_store(0x4a1404,0);
    resources_store(PC_PROP_GRID,0);
    resources_call(0x42f4c5,FC_ENTRY(fc_guest_poolcreate),sp-16,3);
    resources_store(PC_PROP_POOL,g_eax);
    RESOURCES_INVOKE(sp,0x42f4d9,FC_ENTRY(fc_guest_poolalloc),260,2);
    resources_store(PC_PROP_AUDIO,g_eax);
    resources_store(g_eax,UINT32_MAX);
    g_esp=sp+4;
}

/* A prop cell holds a chain head and the mission time of its last
   insertion or visit. Decal cells hold just the head. Clear both grids
   in reverse order, reloading the base between stores. */
static void life_grid(int props) {
    uint32_t sp=g_esp,root=props?PC_PROP_GRID:PC_SPRITE_GRID;
    uint32_t height=MEM32(sp+8);
    g_ecx=MEM32(sp+4);
    resources_store(props?PC_PROP_ROWS:PC_SPRITE_ROWS,height);
    MEM32(sp-4)=g_esi;
    g_esi=height*g_ecx;
    MEM32(sp-8)=2;
    resources_store(props?PC_PROP_COLUMNS:PC_SPRITE_STRIDE,g_ecx);
    g_eax=g_esi*(props?PC_PROP_CELL_BYTES:4);
    MEM32(sp-12)=g_eax;
    resources_call(props?0x42f513:0x436d23,FC_ENTRY(fc_guest_poolalloc),sp-16,2);
    resources_store(root,g_eax);
    g_eax=g_esi-1;
    if (props) {
        g_ecx=0;
        player_sub(g_eax,0);
    } else player_test(g_eax);
    while ((int32_t)g_eax>=0) {
        if (props) {
            g_edx=resources_word(root);
            --g_eax;
            resources_store(pc_prop_cell(g_edx,g_eax+1)+PC_PROP_CELL_HEAD,0);
            g_edx=resources_word(root);
            resources_store(pc_prop_cell(g_edx,g_eax+1)+PC_PROP_CELL_STAMP,0);
        } else {
            g_ecx=resources_word(root);
            --g_eax;
            resources_store(g_ecx+4*(g_eax+1),0);
        }
        player_flags(FK_DEC,g_eax+1,1,0);
    }
    fc_frame_return_esi(sp);
}

void fc_guest_propgridinit(void) { life_grid(1); }
void fc_guest_decalgridinit(void) { life_grid(0); }

void fc_guest_load_mission_prop(void) {
    uint32_t sp=g_esp,f=sp-12;
    life_save_list(sp);
    g_esi=MEM32(sp+4);
    life_descriptor(g_esi);
    RESOURCES_INVOKE(f,0x42fc97,FC_ENTRY(fc_guest_chunkheader),g_edx,g_ecx,0x6152534c,g_eax);
    g_edi=g_eax;
    /* aRSL becomes a count followed by resolved references. This
       loader resolves the first entry and passes its data to the prop. */
    uint32_t bytes=resources_word(g_edi+4)-12;
    g_ecx=resources_word(g_edi+16);
    g_edx=resources_word(g_edi+12);
    g_eax=bytes>>3;
    player_shift(g_eax,(bytes>>2)&1);
    MEM32(f-4)=g_ecx;
    MEM32(f-8)=g_edx;
    resources_store(g_edi+8,g_eax);
    resources_call(0x42fcb5,FC_ENTRY(fc_guest_descriptorfind),f-12,2);
    g_ebx=g_eax;
    resources_store(g_edi+16,g_ebx);
    life_descriptor(g_esi);
    RESOURCES_INVOKE(f,0x42fcd2,FC_ENTRY(fc_guest_chunkbody),g_edx,g_ecx,0x74414354,g_eax);
    g_ecx=resources_word(g_ebx);
    player_sub(g_eax,4);
    g_eax-=4;
    RESOURCES_INVOKE(f,0x42fce5,FC_ENTRY(fc_guest_propcreate),g_eax,g_ecx,UINT32_MAX,0);
    RESOURCES_INVOKE(f,0x42fcee,FC_ENTRY(fc_guest_poolfree),g_esi);
    life_return_list(sp);
}

void fc_guest_cameraclear(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=resources_word(LIFE_CAMERAS);
    player_test(g_esi);
    while (g_esi) {
        g_eax=g_esi;
        g_esi=resources_word(g_esi+0x8c);
        RESOURCES_INVOKE(sp-4,0x4346b4,FC_ENTRY(fc_guest_poolfree),g_eax);
        player_test(g_esi);
    }
    resources_store(LIFE_CAMERAS,0);
    fc_frame_return_esi(sp);
}

void fc_guest_cameracreate(void) {
    uint32_t sp=g_esp;
    life_save_pair(sp);
    RESOURCES_INVOKE(sp-8,0x434849,FC_ENTRY(fc_guest_poolalloc),0x94,2);
    uint32_t camera=g_eax;
    resources_copy(camera+0x28,0x48c158,12);
    resources_copy(camera+0x58,0x48c158,12);
    g_ecx=resources_word(LIFE_CAMERA_SERIAL);
    resources_store(camera+0x88,g_ecx);
    resources_store(LIFE_CAMERA_SERIAL,resources_word(LIFE_CAMERA_SERIAL)+1);
    resources_store(camera+0x8c,0);
    resources_store(camera+0x90,0);
    g_edx=resources_word(LIFE_CAMERAS);
    if (g_edx) {
        while ((g_ecx=resources_word(g_edx+0x8c))!=0) g_edx=g_ecx;
        resources_store(g_edx+0x8c,camera);
        resources_store(camera+0x90,g_edx);
    } else resources_store(LIFE_CAMERAS,camera);
    player_sub(0,0);
    g_eax=resources_word(camera+0x88);
    life_return_pair(sp);
}

void fc_guest_fontrelease(void) {
    uint32_t sp=g_esp;
    g_eax=resources_word(LIFE_FONT_COUNT);
    MEM32(sp-4)=g_esi;
    g_esi=0;
    player_test(g_eax);
    if ((int32_t)g_eax>0) {
        MEM32(sp-8)=g_edi;
        g_edi=0x4a1ff0;
        do {
            g_eax=resources_word(g_edi);
            RESOURCES_INVOKE(sp-8,0x435f25,FC_ENTRY(fc_guest_poolfree),g_eax);
            g_eax=resources_word(LIFE_FONT_COUNT);
            ++g_esi;
            g_edi+=0x11c;
            player_sub(g_esi,g_eax);
        } while ((int32_t)g_esi<(int32_t)g_eax);
        g_edi=MEM32(sp-8);
    }
    fc_frame_return_esi(sp);
}
void fc_guest_resume_fontrelease_0(void) { fc_guest_fontrelease(); }

static void prepare_scheduled_rules(uint32_t f,int resume_offsets) {
    /* Each tFUN row carries two offsets into the tEXT body in EDI.
       On the second resume path the timer has already been prepared. */
    do {
        if (!resume_offsets) {
            FcRuleStart start=fc_rule_start(resources_word(g_esi));
            g_eax=start.scaled;
            player_test(g_eax);
            resources_store(g_esi,g_eax);
            if (!start.take_draw) {
                g_eax=start.period;
                resources_store(g_esi,g_eax);
                resources_store(pc_rule_from_period(g_esi,FC_COUNTDOWN),g_eax);
            } else {
                resources_call(0x436b8f,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
                uint32_t period=resources_word(g_esi);
                resources_store(pc_rule_from_period(g_esi,FC_COUNTDOWN),period?g_eax%period:0);
            }
        }
        resume_offsets=0;
        uint32_t condition=pc_rule_from_period(g_esi,FC_CONDITION);
        uint32_t action=pc_rule_from_period(g_esi,FC_ACTION_PROGRAM);
        g_eax=resources_word(condition)+g_edi;
        g_edx=resources_word(action)+g_edi;
        resources_store(condition,g_eax);
        resources_store(action,g_edx);
        g_esi+=PC_RULE_BYTES;
        player_flags(FK_DEC,g_ebx,1,g_esi<PC_RULE_BYTES);
    } while (--g_ebx);
    life_return_list(f+12);
}

void fc_guest_resume_load_scheduled_rules_0(void) { prepare_scheduled_rules(g_esp,0); }
void fc_guest_resume_load_scheduled_rules_1(void) { prepare_scheduled_rules(g_esp,1); }

void fc_guest_load_scheduled_rules(void) {
    uint32_t sp=g_esp,f=sp-12;
    life_save_list(sp);
    g_esi=MEM32(sp+4);
    RESOURCES_INVOKE(f,0x436b18,FC_ENTRY(fc_guest_descriptoradd),g_esi);
    life_descriptor(g_esi);
    RESOURCES_INVOKE(f,0x436b30,FC_ENTRY(fc_guest_chunkheader),g_edx,g_ecx,0x7446554e,g_eax);
    g_ecx=resources_word(g_esi+0x20);
    g_edx=resources_word(g_esi);
    g_ebx=g_eax;
    g_eax=resources_word(g_esi+0x1c);
    RESOURCES_INVOKE(f,0x436b4a,FC_ENTRY(fc_guest_chunkbody),g_edx,g_ecx,0x74455854,g_eax);
    g_ecx=resources_word(g_ebx+PC_CHUNK_SPAN)-PC_CHUNK_HEADER_BYTES;
    g_edi=g_eax;
    g_edx=g_ecx/PC_RULE_BYTES;
    g_eax=g_ebx+PC_CHUNK_HEADER_BYTES;
    player_test(g_edx);
    resources_store(PC_RULE_COUNT,g_edx);
    resources_store(PC_RULE_TABLE,g_eax);
    if (g_edx) {
        g_esi=pc_rule_field(g_eax,0,FC_PERIOD);
        g_ebx=g_edx;
        prepare_scheduled_rules(f,0);
    } else life_return_list(sp);
}

void fc_guest_decalpoolfree(void) {
    uint32_t sp=g_esp;
    life_release_if(sp,0x436c6a,PC_SPRITE_ANIMATIONS);
    g_eax=resources_word(PC_SPRITE_POOL);
    resources_store(PC_SPRITE_ANIMATIONS,0);
    RESOURCES_INVOKE(sp,0x436c82,FC_ENTRY(fc_guest_poolrelease),g_eax);
    g_eax=resources_word(PC_SPRITE_GRID);
    player_test(g_eax);
    resources_store(PC_SPRITE_POOL,0);
    if (g_eax) RESOURCES_INVOKE(sp,0x436c9e,FC_ENTRY(fc_guest_poolfree),g_eax);
    resources_store(PC_SPRITE_GRID,0);
    g_esp=sp+4;
}

void fc_guest_decalpoolinit(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=2;
    player_test(g_esi=0);
    MEM32(sp-12)=PC_SPRITE_BYTES;
    MEM32(sp-16)=PC_SPRITE_CAPACITY;
    resources_store(PC_SPRITE_LAST_GC,0);
    resources_store(PC_SPRITE_TYPE_COUNT,0);
    resources_store(PC_SPRITE_BITMAPS,0);
    resources_store(PC_SPRITE_GRID,0);
    resources_call(0x436ce4,FC_ENTRY(fc_guest_poolcreate),sp-20,3);
    resources_store(PC_SPRITE_ANIMATIONS,0);
    resources_store(PC_SPRITE_POOL,g_eax);
    fc_frame_return_esi(sp);
}

void fc_guest_fragmentpoolinit(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_edi;
    MEM32(sp-8)=2;
    MEM32(sp-12)=200*88;
    resources_store(0x50e8d8,0);
    resources_call(0x437a42,FC_ENTRY(fc_guest_poolalloc),sp-16,2);
    g_edi=g_eax;
    player_test(g_edi);
    resources_store(LIFE_FRAGMENT_HEAD,g_edi);
    resources_store(LIFE_FRAGMENT_BASE,g_edi);
    if (g_edi) {
        for (unsigned i=0;i<200*88;i+=4) resources_store(g_edi+i,0);
        for (g_eax=0;g_eax<199*88;g_eax+=88) {
            g_ecx=resources_word(LIFE_FRAGMENT_HEAD);
            g_edx=g_ecx+g_eax+88;
            resources_store(g_ecx+g_eax+0x48,g_edx);
        }
        player_sub(g_eax,199*88);
    }
    g_edi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_fragmentpoolfree(void) {
    uint32_t sp=g_esp;
    g_eax=resources_word(LIFE_FRAGMENT_BASE);
    RESOURCES_INVOKE(sp,0x437a86,FC_ENTRY(fc_guest_poolfree),g_eax);
    resources_store(LIFE_FRAGMENT_BASE,0);
    g_esp=sp+4;
}

/* A negative authored angle or phase requests a fresh remainder from
   the primary RNG. Positive values consume no draw. */
static uint32_t life_glow_sample(uint32_t frame,uint32_t site,uint32_t field) {
    g_eax=fc_frame_low16(g_eax,resources_half(field));
    fc_frame_test_value16(g_eax);
    if ((int16_t)g_eax>=0) return (uint16_t)g_eax;
    resources_call(site,FC_ENTRY(fc_guest_rng_draw_primary),frame-4,0);
    g_ecx=0u-resources_i16(field);
    g_edx=g_ecx?g_eax%g_ecx:0;
    g_eax=g_ecx?g_eax/g_ecx:0;
    return g_edx;
}

static void life_glow_setup(uint32_t f,uint32_t owner,uint32_t d) {
    resources_store(owner+0x24,0x43cf70);
    resources_store16(owner+0x12,resources_half(d+0x34));
    resources_store16(owner+0x66,resources_half(d+0x38));
    g_edx=fc_frame_low16(g_edx,resources_half(d+0x3a));
    resources_store16(owner+0x68,g_edx);
    resources_store16(owner+0x6a,resources_half(d+0x3c));
    for (unsigned i=0;i<12;i++) resources_store8(owner+0x6c+i,resources_byte(d+0x3e + i));
    g_ecx=fc_frame_low16(g_ecx,resources_half(d+0x56));
    resources_store16(owner+0x8c,g_ecx);
    g_edx=fc_frame_low8(g_edx,resources_byte(d+0x36));
    resources_store8(owner+0x8e,g_edx);
    g_ebx=life_glow_sample(f,0x43ce8a,d+0x4a);
    uint32_t pitch=life_glow_sample(f,0x43cea9,d+0x4c);
    g_eax=f+12;
    g_edx=0u-pitch;
    player_sub(0,pitch);
    RESOURCES_INVOKE(f,0x43cec8,FC_ENTRY(fc_guest_worldbasis),g_ebx,g_edx,0,g_eax);
    uint32_t x=MEM32(f+36);
    resources_store16(owner+0x94,fc_cloud_component(x,resources_i16(d+0x4e)));
    uint32_t y=MEM32(f+40);
    g_ecx=resources_i16(d+0x4e);
    resources_store16(owner+0x96,fc_cloud_component(y,g_ecx));
    uint32_t z=MEM32(f+44);
    g_eax=resources_i16(d+0x4e);
    g_edx=fc_cloud_component(z,g_eax);
    resources_store16(owner+0x98,g_edx);
    g_ecx=fc_frame_low8(g_ecx,resources_byte(d+0x52));
    resources_store8(owner+0x8f,g_ecx);
    uint32_t phase=life_glow_sample(f,0x43cf2a,d+0x54);
    resources_store16(owner+0x90,phase);
    uint32_t count=resources_byte(owner+0x8e);
    g_edx=fc_frame_low16(g_edx,resources_half(d+0x50));
    resources_store16(owner+8,count);
}

void fc_guest_glowcreate(void) {
    uint32_t sp=g_esp,f=sp-48;
    player_sub(sp,36);
    MEM32(f+8)=g_esi;
    RESOURCES_INVOKE(f+8,0x43cddb,FC_ENTRY(fc_guest_poolalloc),156,1);
    g_esi=g_eax;
    player_test(g_esi);
    if (g_esi) {
        MEM32(f+4)=g_edi;
        g_edi=MEM32(sp+4);
        MEM32(f)=g_ebx;
        RESOURCES_INVOKE(f,0x43cdf6,FC_ENTRY(fc_guest_effectinit),g_esi,g_edi);
        life_glow_setup(f,g_esi,g_edi);
        g_ebx=MEM32(f);
        resources_store16(g_esi+0x9a,g_edx);
        resources_store16(g_esi+10,0);
        g_eax=g_esi;
        g_edi=MEM32(f+4);
    }
    g_esi=MEM32(f+8);
    player_add(sp-36,36);
    g_esp=sp+4;
}

void fc_guest_endpointfixed(void) {
    uint32_t sp=g_esp;
    RESOURCES_INVOKE(sp,0x43d244,FC_ENTRY(fc_guest_poolalloc),32,1);
    player_test(g_eax);
    if (g_eax) {
        uint32_t end=MEM16(sp+16);
        uint32_t start=MEM16(sp+8);
        resources_store16(g_eax+24,end);
        resources_store16(g_eax+28,MEM16(sp+12));
        g_ecx=MEM32(sp+4);
        resources_store16(g_eax+26,start);
        MEM32(sp-4)=g_esi;
        resources_store(g_eax,0);
        resources_store(g_eax+4,0);
        g_edx=g_eax+12;
        resources_store(g_edx,resources_word(g_ecx));
        resources_store(g_edx+4,resources_word(g_ecx+4));
        g_ecx=resources_word(g_ecx+8);
        g_esi=MEM32(sp-4);
        resources_store(g_edx+8,g_ecx);
    }
    g_esp=sp+4;
}

void fc_guest_endpointactor(void) {
    uint32_t sp=g_esp;
    RESOURCES_INVOKE(sp,0x43d2a4,FC_ENTRY(fc_guest_poolalloc),32,1);
    player_test(g_eax);
    if (g_eax) {
        uint32_t end=MEM16(sp+24);
        g_edx=fc_frame_low16(g_edx,MEM16(sp+16));
        MEM32(sp-4)=g_esi;
        g_esi=MEM32(sp+8);
        resources_store16(g_eax+24,end);
        resources_store16(g_eax+28,MEM16(sp+20));
        g_ecx=MEM32(sp+4);
        resources_store16(g_eax+26,g_edx);
        if (!g_esi && g_ecx) g_esi=g_ecx+0x28;
        g_edx=fc_frame_low8(g_edx,MEM8(sp+12));
        resources_store(g_eax,g_esi);
        player_test(g_ecx);
        resources_store8(g_eax+12,g_edx);
        resources_store(g_eax+4,g_ecx);
        if (g_ecx) {
            g_edx=resources_word(g_ecx+8);
            player_test(g_esi);
            resources_store(g_eax+8,g_edx);
            if (!g_esi) {
                player_add(g_ecx,0x28);
                g_ecx+=0x28;
                resources_store(g_eax,g_ecx);
            }
        }
        g_esi=MEM32(sp-4);
    }
    g_esp=sp+4;
}

void fc_guest_strandtick(void) {
    uint32_t sp=g_esp,f=sp-16;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    g_esi=resources_word(LIFE_STRANDS);
    g_ebx=0;
    player_test(g_esi);
    if (g_esi) {
        MEM32(f+4)=g_edi;
        MEM32(f)=g_ebp;
        g_ebp=MEM32(sp+4);
        do {
            g_eax=fc_frame_low16(g_eax,resources_half(g_esi+PC_STRAND_FLAGS));
            g_edi=resources_word(g_esi+PC_STRAND_NEXT);
            enum FcStrandService service=fc_strand_service(g_eax);
            if (service==FC_STRAND_FREE) {
                player_test(g_ebx);
                resources_store(g_ebx?g_ebx+PC_STRAND_NEXT:LIFE_STRANDS,g_edi);
                MEM32(f-4)=g_esi;
                resources_store(g_esi+PC_STRAND_NEXT,0);
                resources_call(g_ebx?0x43d33c:0x43d353,FC_ENTRY(fc_guest_strandfree),f-8,1);
            } else {
                if (service==FC_STRAND_STEP) {
                    fc_frame_test8(g_eax>>8,FC_STRAND_ARMED>>8);
                    RESOURCES_INVOKE(f,0x43d364,FC_ENTRY(fc_guest_strandstep),g_esi,g_ebp);
                } else {
                    /* First service only arms the link. */
                    g_eax|=FC_STRAND_ARMED;
                    resources_store16(g_esi+PC_STRAND_FLAGS,g_eax);
                }
                g_ebx=g_esi;
            }
            player_test(g_edi);
            g_esi=g_edi;
        } while (g_esi);
        g_ebp=MEM32(f);
        g_edi=MEM32(f+4);
    }
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_strandfree(void) {
    uint32_t sp=g_esp,f=sp-12;
    life_save_list(sp);
    g_esi=MEM32(sp+4);
    g_eax=resources_word(g_esi+PC_STRAND_HEAD);
    player_test(g_eax);
    if (g_eax) RESOURCES_INVOKE(f,0x43d39f,FC_ENTRY(fc_guest_endpointfree),g_eax);
    g_eax=resources_word(g_esi+PC_STRAND_TAIL);
    player_test(g_eax);
    if (g_eax) RESOURCES_INVOKE(f,0x43d3af,FC_ENTRY(fc_guest_endpointfree),g_eax);
    g_ebx=0;
    uint32_t count=resources_half(g_esi+PC_STRAND_ROW_COUNT);
    player_flags(FK_NARROW(FK_CMP,16),count<<16,0,0);
    if ((int16_t)count>0) {
        g_edi=0;
        do {
            uint32_t rows=resources_word(g_esi+PC_STRAND_ROWS);
            life_release_if(f,0x43d3cd,rows+g_edi+PC_STRAND_ROW_VELOCITIES);
            g_ecx=resources_word(g_esi+PC_STRAND_ROWS);
            g_edx=resources_word(g_ecx+g_edi+PC_STRAND_ROW_POINTS);
            RESOURCES_INVOKE(f,0x43d3dc,FC_ENTRY(fc_guest_poolfree),g_edx);
            g_eax=resources_i16(g_esi+PC_STRAND_ROW_COUNT);
            ++g_ebx;
            g_edi+=PC_STRAND_ROW_BYTES;
            player_sub(g_ebx,g_eax);
        } while ((int32_t)g_ebx<(int32_t)g_eax);
    }
    g_ecx=resources_word(g_esi+PC_STRAND_ROWS);
    RESOURCES_INVOKE(f,0x43d3f4,FC_ENTRY(fc_guest_poolfree),g_ecx);
    RESOURCES_INVOKE(f,0x43d3fd,FC_ENTRY(fc_guest_poolfree),g_esi);
    life_return_list(sp);
}

void fc_guest_endpointfree(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    RESOURCES_INVOKE(sp,0x43d415,FC_ENTRY(fc_guest_poolfree),g_eax);
    g_esp=sp+4;
}

void fc_guest_strandcreate(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    RESOURCES_INVOKE(sp-4,0x43f155,FC_ENTRY(fc_guest_poolalloc),104,1);
    g_esi=g_eax;
    player_test(g_esi);
    if (g_esi) {
        MEM32(sp-8)=g_edi;
        g_edi=MEM32(sp+4);
        RESOURCES_INVOKE(sp-8,0x43f16c,FC_ENTRY(fc_guest_effectinit),g_esi,g_edi);
        resources_store(g_esi+0x24,0x43f1a0);
        resources_store(g_esi+0x64,0);
        uint32_t interval=resources_half(g_edi+0x38);
        resources_store8(g_edi+0x4a,resources_byte(g_edi+0x4a)|16);
        uint32_t count=resources_half(g_edi+0x36);
        resources_store16(g_esi+10,interval*count);
        resources_store16(g_esi+8,0);
        g_eax=g_esi;
        g_edi=MEM32(sp-8);
    }
    fc_frame_return_esi(sp);
}

void fc_guest_normtableinit(void) {
    uint32_t sp=g_esp,f=sp-8;
    life_save_pair(sp);
    RESOURCES_INVOKE(f,0x43ff79,FC_ENTRY(fc_guest_poolalloc),2048,2);
    resources_store(LIFE_NORM_TABLE,g_eax);
    player_test(g_edi=0);
    do {
        RESOURCES_INVOKE(f,0x43ff89,FC_ENTRY(fc_guest_reciprocal),g_edi);
        RESOURCES_INVOKE(f,0x43ff92,FC_ENTRY(fc_guest_sqrt_q16),g_eax);
        g_esi=g_eax;
        player_test(g_esi);
        if (g_esi) {
            RESOURCES_INVOKE(f,0x43ffa1,FC_ENTRY(fc_guest_exponent),g_esi);
            g_edx=31-g_eax;
        } else g_edx=32;
        g_ecx=21-g_edx;
        g_eax=resources_word(LIFE_NORM_TABLE);
        g_esi=fc_norm_table_entry(g_esi,(int32_t)g_ecx);
        resources_store16(g_eax+2*g_edi,g_esi);
        ++g_edi;
        player_sub(g_edi,1024);
    } while (g_edi<1024);
    /* The original initializer also reseeds the primary random stream. */
    RESOURCES_INVOKE(f,0x43ffe0,FC_ENTRY(fc_guest_rng_seed_streams),1111);
    life_return_pair(sp);
}

void fc_guest_normtablefree(void) {
    uint32_t sp=g_esp;
    life_release_if(sp,0x43fffa,LIFE_NORM_TABLE);
    g_esp=sp+4;
}

void fc_guest_pyrrelease(void) {
    uint32_t sp=g_esp,f=sp-8;
    g_eax=resources_word(LIFE_PYR_TABLE);
    life_save_pair(sp);
    g_edi=0;
    player_sub(g_eax,0);
    if (g_eax) {
        g_eax=resources_word(LIFE_PYR_COUNT);
        g_esi=g_eax-1;
        player_sub(g_esi,0);
        while ((int32_t)g_esi>=0) {
            g_ecx=resources_word(LIFE_PYR_TABLE);
            g_edx=resources_word(g_ecx+4*g_esi);
            RESOURCES_INVOKE(f,0x448353,FC_ENTRY(fc_guest_poolfree),g_edx);
            player_flags(FK_DEC,g_esi,1,g_flag_cf);
            --g_esi;
        }
        g_eax=resources_word(LIFE_PYR_TABLE);
        RESOURCES_INVOKE(f,0x448364,FC_ENTRY(fc_guest_poolfree),g_eax);
        resources_store(LIFE_PYR_TABLE,0);
    }
    g_eax=resources_word(0x4a2c04);
    resources_store(LIFE_PYR_COUNT,0);
    player_sub(g_eax,0);
    if (g_eax) {
        RESOURCES_INVOKE(f,0x448382,FC_ENTRY(fc_guest_poolfree),g_eax);
        resources_store(0x4a2c04,0);
    }
    g_eax=resources_word(0x50e2d8);
    player_sub(g_eax,0);
    if (g_eax) {
        RESOURCES_INVOKE(f,0x44839a,FC_ENTRY(fc_guest_poolfree),g_eax);
        resources_store(0x50e2d8,0);
    }
    life_return_pair(sp);
}
void fc_guest_resume_pyrrelease_0(void) { fc_guest_pyrrelease(); }

void fc_guest_areastatefree(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    g_eax=resources_word(g_esi+PC_PULSE_DOME);
    RESOURCES_INVOKE(sp-4,0x44cd78,FC_ENTRY(fc_guest_areameshfree),g_eax);
    RESOURCES_INVOKE(sp-4,0x44cd81,FC_ENTRY(fc_guest_poolfree),g_esi);
    fc_frame_return_esi(sp);
}

void fc_guest_areapoolclear(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    RESOURCES_INVOKE(sp-4,0x44cea6,FC_ENTRY(fc_guest_recordrelease),PC_AREA_POINTS);
    RESOURCES_INVOKE(sp-4,0x44ceb3,FC_ENTRY(fc_guest_recordrelease),PC_AREA_CHAINS);
    for (g_esi=PC_PULSE_SLOTS;g_esi<PC_PULSE_SLOT_END;g_esi+=4) {
        g_eax=resources_word(g_esi);
        player_test(g_eax);
        if (g_eax) RESOURCES_INVOKE(sp-4,0x44cec7,FC_ENTRY(fc_guest_areastatefree),g_eax);
        player_sub(g_esi+4,PC_PULSE_SLOT_END);
    }
    fc_frame_return_esi(sp);
}

void fc_guest_spawnvectorinit(void) {
    uint32_t sp=g_esp;
    RESOURCES_INVOKE(sp,0x44efc7,FC_ENTRY(fc_guest_poolalloc),0x204,2);
    resources_store(LIFE_SPAWNS,g_eax);
    resources_store(g_eax,0);
    g_esp=sp+4;
}

void fc_guest_spawnvectorfree(void) {
    uint32_t sp=g_esp;
    g_eax=resources_word(LIFE_SPAWNS);
    RESOURCES_INVOKE(sp,0x44efe6,FC_ENTRY(fc_guest_poolfree),g_eax);
    g_esp=sp+4;
}

void fc_guest_viewlistsinit(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    resources_store(LIFE_PAIRS,0);
    for (g_esi=LIFE_VIEW_ARRAYS;g_esi<LIFE_CPTC;g_esi+=4) {
        RESOURCES_INVOKE(sp-4,0x44f5b7,FC_ENTRY(fc_guest_poolalloc),1024,2);
        resources_store(g_esi,g_eax);
        player_sub(g_esi+4,LIFE_CPTC);
    }
    RESOURCES_INVOKE(sp-4,0x44f5d3,FC_ENTRY(fc_guest_poolalloc),1024,2);
    resources_store(LIFE_VIEW_WORK,g_eax);
    for (g_eax=PC_CONTACT_RINGS;g_eax<PC_CONTACT_RING_END;g_eax+=PC_CONTACT_RING_BYTES) resources_store8(g_eax,0);
    player_sub(g_eax,PC_CONTACT_RING_END);
    fc_frame_return_esi(sp);
}

void fc_guest_viewlistsfree(void) {
    uint32_t sp=g_esp;
    g_eax=resources_word(LIFE_PAIRS);
    MEM32(sp-4)=g_esi;
    player_test(g_eax);
    if (g_eax) RESOURCES_INVOKE(sp-4,0x44f60b,FC_ENTRY(fc_guest_poolfree),g_eax);
    for (g_esi=LIFE_VIEW_ARRAYS;g_esi<LIFE_CPTC;g_esi+=4) {
        g_eax=resources_word(g_esi);
        RESOURCES_INVOKE(sp-4,0x44f61b,FC_ENTRY(fc_guest_poolfree),g_eax);
        player_sub(g_esi+4,LIFE_CPTC);
    }
    g_ecx=resources_word(LIFE_VIEW_WORK);
    RESOURCES_INVOKE(sp-4,0x44f635,FC_ENTRY(fc_guest_poolfree),g_ecx);
    fc_frame_return_esi(sp);
}

void fc_guest_terrainclear(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_texture_reset();
#endif
    uint32_t sp=g_esp;
    g_eax=resources_word(PC_TERRAIN_SECTIONS);
    MEM32(sp-4)=g_esi;
    player_test(g_eax);
    if (g_eax) RESOURCES_INVOKE(sp-4,0x450bdb,FC_ENTRY(fc_guest_poolfree),g_eax);
    life_release_if(sp-4,0x450bed,LIFE_CPTC);
    life_release_if(sp-4,0x450bff,PC_TERRAIN_POINTS);
    for (g_esi=FC_DRAW_SHEETS;g_esi<PC_TERRAIN_POINTS;g_esi+=4)
        life_release_if(sp-4,0x450c13,g_esi);
    life_release_if(sp-4,0x450c30,LIFE_FLIGHT);
    fc_frame_return_esi(sp);
}

void fc_guest_terrainretain(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    RESOURCES_INVOKE(sp-4,0x450f76,FC_ENTRY(fc_guest_descriptoradd),g_esi);
    life_descriptor(g_esi);
    RESOURCES_INVOKE(sp-4,0x450f89,FC_ENTRY(fc_guest_sectorbind),g_edx,g_ecx,g_eax);
    fc_frame_return_esi(sp);
}

static uint32_t life_grid_header(uint32_t descriptor) {
    /* The loader keeps the last GRDB in the descriptor and rewrites
       the origin in place. The archive owns the converted grid. */
    uint32_t p=resources_word(descriptor),grid=0;
    resources_store(PC_TERRAIN_GRID,0);
    for (;;) {
        if (resources_word(p)==0x47524442) {
            grid=p+12;
            resources_store(PC_TERRAIN_GRID,grid);
        }
        p+=resources_word(p+4);
        uint32_t base=resources_word(descriptor);
        if (p-base>=resources_word(descriptor+32)) return grid;
    }
}

static uint32_t life_scale(uint32_t half_span) {
    /* The caller's argument slot doubles as quotient scratch. */
    uint32_t quotient=half_span?0x80000000u/half_span:0;
    MEM32(g_ebp+8)=quotient;
    return 54*MEM32(g_ebp+8);
}

static uint32_t life_grid_bounds(uint32_t grid) {
    resources_store(grid+20,resources_word(grid+12));
    grid=resources_word(PC_TERRAIN_GRID);
    resources_store(grid+12,resources_word(grid+16));
    resources_store(resources_word(PC_TERRAIN_GRID)+16,0);
    uint32_t origin=resources_word(PC_TERRAIN_GRID)+12;
    uint32_t x=resources_word(origin);
    MEM32(g_ebp-8)=resources_word(origin+4);
    uint32_t z=resources_word(origin+8);
    resources_store(origin,0u-resources_word(origin));
    for (unsigned offset=16;offset<=20;offset+=4) {
        uint32_t address=resources_word(PC_TERRAIN_GRID)+offset;
        resources_store(address,0u-resources_word(address));
    }

    /* Preserve the PC convention: even the far X bound uses the
       original Z component. Leave asymmetric authored origins intact. */
    grid=resources_word(PC_TERRAIN_GRID);
    uint32_t low_z=(resources_word(grid+PC_TERRAIN_BORDER)<<17)+z;
    resources_store(0x4a3ae8,low_z);
    uint32_t width=resources_word(grid+PC_TERRAIN_WIDTH);
    uint32_t high_z=((width-resources_word(grid+PC_TERRAIN_BORDER)-1)<<17)+z;
    resources_store(0x4a3aec,high_z);
    g_ebx=(resources_word(grid+PC_TERRAIN_BORDER)<<17)+x;
    resources_store(0x4a3af0,g_ebx);
    uint32_t height=resources_word(grid+PC_TERRAIN_HEIGHT);
    uint32_t high_x=((height-resources_word(grid+PC_TERRAIN_BORDER)-1)<<17)+z;
    resources_store(0x4a3af4,high_x);
    g_esi=fc_shift_signed(high_z-low_z,1);
    uint32_t scale=life_scale(g_esi);
    high_x=resources_word(0x4a3af4);
    g_edi=resources_word(0x4a3af0);
    resources_store(0x4a3af8,scale);
    resources_store(0x4a3afc,life_scale(fc_shift_signed(high_x-g_edi,1)));
    return resources_word(PC_TERRAIN_GRID);
}

static void life_grid_dimensions(void) {
    g_eax=resources_word(PC_TERRAIN_GRID);
    g_ecx=resources_word(g_eax+PC_TERRAIN_HEIGHT)-1;
    g_edx=resources_word(g_eax+PC_TERRAIN_WIDTH)-1;
    player_flags(FK_DEC,g_edx+1,1,g_flag_cf);
}

void fc_guest_cellgridload(void) {
    uint32_t sp=g_esp,f=sp-28;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    MEM32(f+8)=g_ebx;
    MEM32(f+4)=g_esi;
    g_esi=MEM32(sp+4);
    resources_store(LIFE_CPTC,g_esi);
    MEM32(f)=g_edi;
    uint32_t grid=life_grid_bounds(life_grid_header(g_esi));
    MEM32(f-4)=2;
    resources_store(0x4a3038,4*(resources_word(grid+PC_TERRAIN_WIDTH)-1));
    g_ecx=4*(resources_word(grid+PC_TERRAIN_HEIGHT)-1);
    resources_store(0x4a303c,g_ecx);
    uint32_t rows=resources_word(grid+PC_TERRAIN_HEIGHT)-1;
    g_eax=16*(resources_word(grid+PC_TERRAIN_WIDTH)-1);
    player_sub(g_eax+16,16);
    g_edx=rows*g_eax;
    MEM32(f-8)=g_edx;
    resources_call(0x45168f,FC_ENTRY(fc_guest_poolalloc),f-12,2);
    resources_store(LIFE_PAIRS,g_eax);
    life_grid_dimensions();
    RESOURCES_INVOKE(f,0x4516ab,FC_ENTRY(fc_guest_decalgridinit),g_edx,g_ecx);
    life_grid_dimensions();
    RESOURCES_INVOKE(f,0x4516c2,FC_ENTRY(fc_guest_propgridinit),g_edx,g_ecx);
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    g_ebp=MEM32(g_ebp);
    g_esp=sp+4;
}

/* A section contributes an 8 by 8 block of signed maxima. The source
   has 17 columns but the last column and row belong to the seam. */
static void life_section(uint32_t f,uint32_t grid,uint32_t scratch,
                         uint32_t column,uint32_t margin) {
    uint32_t stride=resources_word(grid+PC_TERRAIN_WIDTH);
    MEM32(f+48)=8;
    uint32_t offset=pc_terrain_cell_offset(MEM32(f+60),column+margin,stride);
    uint32_t descriptor=resources_word(grid+offset);
    uint32_t sections=resources_word(PC_TERRAIN_SECTIONS);
    uint32_t section=resources_word(sections+pc_terrain_section_offset(descriptor));
    uint32_t block=column+MEM32(f+44);
    MEM32(f+36)=section+63;
    MEM32(f+28)=scratch+8*block;
    unsigned rows;
    do {
        uint32_t heights=MEM32(f+36)-51;
        uint32_t out=0;
        for (unsigned i=0;i<8;i++) {
            int32_t peak=fc_section_peak(resources_byte,heights+6*i);
            out=MEM32(f+28);
            resources_store8(out+i,peak);
        }
        uint32_t width=MEM32(f+56);
        rows=MEM32(f+48)-1;
        uint32_t next=MEM32(f+36)+102;
        MEM32(f+28)=out+width;
        MEM32(f+36)=next;
        MEM32(f+48)=rows;
    } while (rows);
}

static void life_sample_sections(uint32_t f) {
    g_eax=resources_word(PC_TERRAIN_GRID);
    g_ebp=0;
    uint32_t border=resources_word(g_eax+PC_TERRAIN_BORDER);
    MEM32(f+32)=g_esi;
    g_edx=border-1;
    MEM32(f+52)=g_edx;
    MEM32(f+16)=0;
    if ((int32_t)g_edi<=0) return;
    MEM32(f+44)=0;
    MEM32(f+56)=g_ebx*8;
    do {
        MEM32(f+40)=0;
        if ((int32_t)g_ebx>0) {
            MEM32(f+60)=g_ebp+g_edx;
            uint32_t column=0;
            for (;;) {
                life_section(f,g_eax,g_esi,column,g_edx);
                uint32_t after=MEM32(f+40)+1;
                g_ebx=MEM32(f+24);
                g_esi=MEM32(f+32);
                MEM32(f+40)=after;
                g_eax=resources_word(PC_TERRAIN_GRID);
                if (after>=g_ebx) break;
                g_edx=MEM32(f+52);
                column=MEM32(f+40);
            }
            g_edi=MEM32(f+20);
            g_edx=MEM32(f+52);
        }
        uint32_t row=MEM32(f+16);
        uint32_t start=MEM32(f+44);
        MEM32(f+16)=row+1;
        g_ecx=MEM32(f+56);
        MEM32(f+44)=start+g_ecx;
        g_ebp=MEM32(f+16);
    } while ((int32_t)g_ebp<(int32_t)g_edi);
}

static void life_filter_field(uint32_t f) {
    /* Use separate source and result fields. Each row clamps the row
       above and below, then handles the two border columns separately. */
    g_ecx=g_eax;
    player_test(g_edi);
    MEM32(f+52)=g_ecx;
    MEM32(f+16)=0;
    if ((int32_t)g_edi<=0) return;
    uint32_t row=g_esi;
    uint32_t distance=1;
    MEM32(f+28)=row;
    MEM32(f+44)=distance;
    MEM32(f+60)=g_ecx-g_esi;
    for (;;) {
        uint32_t i=MEM32(f+16);
        uint32_t above=(int32_t)distance<0?g_esi-distance*g_ebp:g_esi;
        uint32_t below=g_esi+(i+1<g_edi?i+1:g_edi-1)*g_ebp;
        FcFieldSample first=fc_field_sample(resources_byte,above,row,below,-1);
        uint32_t delta=MEM32(f+60);
        uint32_t start=MEM32(f+28);
        resources_store8(delta+start,fc_field_height(first));
        g_ebx=delta+row+1;
        uint32_t x=1;
        if ((int32_t)(g_ebp-1)>1) {
            MEM32(f+56)=g_ebp-2;
            uint32_t remaining;
            do {
                FcFieldSample value=fc_field_sample(resources_byte,above+x,row+x,below+x,0);
                resources_store8(g_ebx,fc_field_height(value));
                remaining=MEM32(f+56)-1;
                ++x;
                ++g_ebx;
                MEM32(f+56)=remaining;
            } while (remaining);
            g_ebp=MEM32(f+24);
        }
        FcFieldSample last=fc_field_sample(resources_byte,above+x,row+x,below+x,1);
        MEM32(f+56)=last.center;
        last.center=(int32_t)MEM32(f+56);
        distance=MEM32(f+44);
        g_edx=MEM32(f+28);
        g_ecx=MEM32(f+20);
        resources_store8(g_ebx,fc_field_height(last));
        g_eax=MEM32(f+16)+1;
        g_edx+=g_ebp;
        MEM32(f+44)=distance-1;
        g_esi=MEM32(f+32);
        player_sub(g_eax,g_ecx);
        MEM32(f+16)=g_eax;
        MEM32(f+28)=g_edx;
        g_edi=g_ecx;
        if (g_eax>=g_edi) break;
        row=MEM32(f+28);
        distance=MEM32(f+44);
    }
}

void fc_guest_flightfieldbuild(void) {
    uint32_t sp=g_esp,f=sp-64;
    g_ecx=resources_word(PC_TERRAIN_GRID);
    MEM32(f+12)=g_ebx;
    MEM32(f+8)=g_ebp;
    MEM32(f+4)=g_esi;
    uint32_t border=resources_word(g_ecx+PC_TERRAIN_BORDER);
    g_ebx=resources_word(g_ecx+PC_TERRAIN_WIDTH)-2*border+1;
    MEM32(f)=g_edi;
    g_edi=resources_word(g_ecx+PC_TERRAIN_HEIGHT)-2*border+1;
    MEM32(f-4)=1;
    uint32_t cells=g_edi*g_ebx;
    g_eax=cells<<6;
    player_shift(g_eax,(cells>>26)&1);
    MEM32(f-8)=g_eax;
    MEM32(f+24)=g_ebx;
    MEM32(f+20)=g_edi;
    resources_call(0x455e31,FC_ENTRY(fc_guest_poolalloc),f-12,2);
    g_esi=g_eax;
    life_sample_sections(f);
    player_shift(g_edi<<3,(g_edi>>29)&1);
    g_edi*=8;
    g_ebp=g_ebx*8;
    g_edx=g_edi*g_ebp;
    MEM32(f-4)=2;
    MEM32(f-8)=g_edx;
    MEM32(f+24)=g_ebp;
    MEM32(f+20)=g_edi;
    resources_call(0x455f8a,FC_ENTRY(fc_guest_poolalloc),f-12,2);
    life_filter_field(f);
    RESOURCES_INVOKE(f,0x45613a,FC_ENTRY(fc_guest_poolfree),g_esi);
    g_eax=MEM32(f+52);
    g_ecx=resources_word(PC_TERRAIN_GRID);
    resources_store(LIFE_FLIGHT,g_eax);
    g_edx=resources_word(g_ecx+PC_TERRAIN_BORDER);
    resources_store(0x4a3adc,g_ebp);
    g_edx=(g_edx<<17)-0x1e000;
    resources_store(0x4a3ae0,g_edi-2);
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebp=MEM32(f+8);
    resources_store(0x4a3ad8,g_edx);
    g_ebx=MEM32(f+12);
    player_add(sp-48,48);
    g_esp=sp+4;
}

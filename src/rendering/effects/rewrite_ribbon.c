/* Pools for visual records use one link for the free and active chains.
   Allocation, insertion and removal all have observable write order. */
#include "native_ribbon.h"
#include "native_effectsvc.h"
#include "rewrite_sprite_layout.h"
#include "rendering/rewrite_draw_layout.h"
#include "rewrite_ribbon_layout.h"
#include "gameplay/actors/rewrite_behavior_frame.h"
#ifdef FC_DESKTOP_PLAYER
#include "rendering/opengl/local_lights.h"
#endif

void fc_guest_recordcreate(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    g_ebx=MEM32(sp+8);
    g_edi=MEM32(sp+12);
    FcRibbonPool pool=fc_ribbon_pool(g_edi,g_ebx);
    g_eax=pool.bytes;
    BEHAVIOR_INVOKE(sp-12,0x42be93,FC_ENTRY(fc_guest_poolalloc),g_eax,1);
    g_esi=MEM32(sp+4);
    behavior_store(g_esi+PC_RECORD_STORAGE,g_eax);
    if (!g_eax) {
        player_flags(FK_NARROW(FK_TEST,24),0,0,0);
    } else {
        player_test(g_edi-1);
        uint32_t offset=0;
        if (pool.links) {
            MEM32(sp-16)=g_ebp;
            MEM32(sp+12)=pool.links;
            for (uint32_t i=0;i<pool.links;i++) {
                uint32_t head=behavior_word(g_esi+PC_RECORD_STORAGE);
                uint32_t next=offset+g_ebx;
                behavior_store(head+offset+PC_RECORD_NEXT,head+next);
                offset=next;
            }
            player_flags(FK_DEC,1,1,0);
            g_ebp=MEM32(sp-16);
            offset=MEM32(sp+12)*g_ebx;
        }
        g_ecx=behavior_word(g_esi+PC_RECORD_STORAGE);
        behavior_store(g_ecx+offset+PC_RECORD_NEXT,0);
        g_edx=behavior_word(g_esi+PC_RECORD_STORAGE);
        behavior_store(g_esi+PC_RECORD_FREE,g_edx);
        behavior_store(g_esi+PC_RECORD_ACTIVE,0);
        g_eax=behavior_al(offset,1);
    }
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_recordrelease(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    g_eax=behavior_word(g_esi+PC_RECORD_STORAGE);
    player_test(g_eax);
    if (g_eax) {
        BEHAVIOR_INVOKE(sp-4,0x42be6c,FC_ENTRY(fc_guest_poolfree),g_eax);
        behavior_store(g_esi+PC_RECORD_STORAGE,0);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_recordtake(void) {
    g_ecx=MEM32(g_esp+4);
    g_eax=behavior_word(g_ecx+PC_RECORD_FREE);
    player_test(g_eax);
    if (g_eax) {
        behavior_store(g_ecx+PC_RECORD_FREE,behavior_word(g_eax+PC_RECORD_NEXT));
        g_edx=behavior_word(g_ecx+PC_RECORD_ACTIVE);
        behavior_store(g_eax+PC_RECORD_NEXT,g_edx);
        behavior_store(g_ecx+PC_RECORD_ACTIVE,g_eax);
    }
    g_esp+=4;
}

void fc_guest_recordreturn(void) {
    uint32_t sp=g_esp;
    g_edx=MEM32(sp+8);
    g_ecx=MEM32(sp+4);
    player_test(g_edx);
    g_eax=MEM32(sp+12);
    if (g_edx) MEM32(sp-4)=g_esi;
    /* Unlink through the preceding active record, or the pool's head
       when returning the first record. Only then reuse its link. */
    uint32_t link=g_edx?g_edx+PC_RECORD_NEXT:g_ecx+PC_RECORD_ACTIVE;
    behavior_store(link,behavior_word(g_eax+PC_RECORD_NEXT));
    g_edx=behavior_word(g_ecx+PC_RECORD_FREE);
    behavior_store(g_eax+PC_RECORD_NEXT,g_edx);
    behavior_store(g_ecx+PC_RECORD_FREE,g_eax);
    g_esp=sp+4;
}

/* The owner's embedded pose is the last fallback. A link with no
   source carries its own pose and leaves the flags from ADD. */
void fc_guest_ribbonpose(void) {
    g_ecx=MEM32(g_esp+4);
    g_eax=behavior_word(g_ecx+PC_FX_ATTACHMENT);
    player_test(g_eax);
    if (!g_eax) g_eax=g_ecx+PC_FX_POSE;
    else {
        g_ecx=behavior_word(g_eax+PC_FX_LINK_SOURCE);
        if (g_ecx) {
            player_test(g_ecx);
            g_eax=g_ecx+4;
        } else {
            player_add(g_eax,4);
            g_eax+=4;
        }
    }
    g_esp+=4;
}

/* Compare the full request with the first matching signed 16-bit ID. */
void fc_guest_templateseek(void) {
    uint32_t sp=g_esp;
    g_edx=behavior_word(PC_PYR_COUNT);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    if ((int32_t)g_edx>0) {
        g_ecx=behavior_word(PC_PYR_DEFINITIONS);
        uint32_t id=MEM32(sp+4);
        for (g_eax=0;g_eax<g_edx;g_eax++,g_ecx+=4) {
            uint32_t key=behavior_i16(behavior_word(g_ecx));
            if (key==id) {
                player_sub(key,id);
                g_esp=sp+4;
                return;
            }
        }
    }
    player_test(g_eax=~0u);
    g_esp=sp+4;
}

void fc_guest_templateadd(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_edi=MEM32(sp+12);
    player_test(g_edi);
    if (g_edi) behavior_store(g_edi,0);
    g_eax=MEM32(sp+4);
    BEHAVIOR_INVOKE(sp-8,0x4488f5,FC_ENTRY(fc_guest_templateseek),g_eax);
    if ((int32_t)g_eax<0) player_test(g_eax=0);
    else {
        g_ecx=MEM32(sp+8);
        /* Encode the animation index as -1-index in the caller's
           template. Look up its frame count after publishing the key. */
        behavior_store8(g_ecx+PC_SPRITE_TEMPLATE_TYPE,~g_eax);
        uint32_t records=behavior_word(PC_PYR_DEFINITIONS);
        uint32_t entry=behavior_word(records+4*g_eax);
        player_test(0);
        g_edx=behavior_byte(entry+2);
        g_eax=behavior_i16(g_ecx+PC_SPRITE_TEMPLATE_INTERVAL);
        g_esi=fc_ribbon_template_duration(g_edx,(int16_t)g_eax);
        BEHAVIOR_INVOKE(sp-8,0x44892b,FC_ENTRY(fc_guest_spritecreate),g_ecx,g_esi);
        player_test(g_edi);
        if (g_edi) behavior_store(g_edi,g_eax);
        g_eax=g_esi; /* Return the duration even when sprite creation failed. */
    }
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* The count of unfinished components occupies the high byte of the
   saved ECX. A zero increment consumes no color operand and finishes
   that component even if its target differs. */
void fc_guest_ribbonpair(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    MEM32(sp-8)=g_ebx;
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_edi;
    uint32_t color=MEM32(sp+4)+PC_LEAF_RED;
    unsigned pending=3;
    MEM8(sp-1)=3;
    for (unsigned i=0;i<3;i++) {
        uint32_t increment=MEM32(sp+8+4*i);
        uint8_t target=MEM8(sp+20+4*i);
        uint8_t value=increment?behavior_byte(color+i):0;
        FcRibbonColor step=fc_ribbon_color(value,increment,target);
        if (increment) behavior_store8(color+i,step.value);
        if (i==2) {
            g_edx=behavior_al(increment,step.value);
            if (increment) g_eax=0;
            if (step.pending)
                player_flags(FK_NARROW(FK_ADD,24),increment<<24,(uint32_t)value<<24,
                             (increment&255)+value>255);
            else player_flags(FK_NARROW(FK_DEC,24),pending<<24,1u<<24,
                              increment && step.sum<target);
        }
        if (!step.pending) MEM8(sp-1)=--pending;
    }
    g_eax=behavior_al(g_eax,pending);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_ribbonupdate(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    uint32_t width=g_ecx=behavior_i16(g_eax+PC_LEAF_RADIUS)<<5;
    g_esi=behavior_word(g_eax+PC_LEAF_SPRITE);
    enum FcRibbonSpriteAction action=fc_ribbon_sprite_action(width,g_esi!=0);
    if (action==FC_RIBBON_UPDATE_SPRITE) {
        /* Reload the binding between color writes and again for placement. */
        player_test(g_esi);
        behavior_store8(g_esi+PC_SPRITE_RED,behavior_byte(g_eax+PC_LEAF_RED));
        g_edx=behavior_word(g_eax+PC_LEAF_SPRITE);
        g_ebx=behavior_al(g_ebx,behavior_byte(g_eax+PC_LEAF_GREEN));
        behavior_store8(g_edx+PC_SPRITE_GREEN,g_ebx);
        g_edx=behavior_word(g_eax+PC_LEAF_SPRITE);
        g_ebx=behavior_al(g_ebx,behavior_byte(g_eax+PC_LEAF_BLUE));
        behavior_store8(g_edx+PC_SPRITE_BLUE,g_ebx);
        uint32_t angle=behavior_i16(g_eax+PC_LEAF_ANGLE);
        uint32_t z=behavior_word(g_eax+PC_LEAF_Z);
        uint32_t y=behavior_word(g_eax+PC_LEAF_Y);
        g_ecx=behavior_word(g_eax+PC_LEAF_X);
        g_edx=behavior_word(g_eax+PC_LEAF_SPRITE);
        BEHAVIOR_INVOKE(sp-8,0x449a87,FC_ENTRY(fc_guest_spriteinsert),g_edx,g_ecx,z,y,width,width,angle,0,0);
    } else {
        player_sub(width,FC_RIBBON_RETRY_WIDTH);
        if (action==FC_RIBBON_RETRY_SPRITE)
            BEHAVIOR_INVOKE(sp-8,0x449a9b,FC_ENTRY(fc_guest_ribbonspawn),g_eax);
    }
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_ribbonspawn(void) {
    uint32_t sp=g_esp,f=sp-52;
    uint32_t request=f+8;
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    g_esi=MEM32(sp+4);
    MEM8(request+PC_SPRITE_TEMPLATE_FLAGS)=22;
    MEM32(request+PC_SPRITE_TEMPLATE_X)=g_edx=behavior_word(g_esi+PC_LEAF_X);
    uint32_t height=MEM32(request+PC_SPRITE_TEMPLATE_Y)=behavior_word(g_esi+PC_LEAF_Y);
    MEM32(request+PC_SPRITE_TEMPLATE_Z)=g_ecx=behavior_word(g_esi+PC_LEAF_Z);
    g_eax=fc_asr32(height,4);
    MEM16(request+PC_SPRITE_TEMPLATE_ELEVATION)=g_eax;
    player_shift(g_eax,(height>>3)&1);
    behavior_call(0x449adf,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    uint32_t red=behavior_byte(g_esi+PC_LEAF_RED);
    g_eax&=4095;
    behavior_store16(g_esi+PC_LEAF_ANGLE,g_eax);
    MEM16(request+PC_SPRITE_TEMPLATE_YAW)=g_eax;
    g_ecx=behavior_al(g_ecx,behavior_byte(g_esi+PC_LEAF_BLUE));
    MEM8(request+PC_SPRITE_TEMPLATE_FLOOR)=255;
    MEM16(request+PC_SPRITE_TEMPLATE_INTERVAL)=65535;
    uint32_t radius=behavior_half(g_esi+PC_LEAF_RADIUS);
    MEM8(request+PC_SPRITE_TEMPLATE_RED)=red;
    g_eax=behavior_lo(~0u,radius<<1);
    g_edi=g_esi+PC_LEAF_SPRITE;
    g_edx=request;
    MEM16(request+PC_SPRITE_TEMPLATE_WIDTH)=g_eax;
    MEM16(request+PC_SPRITE_TEMPLATE_HEIGHT)=g_eax;
    player_shift(g_eax<<16,radius>>15);
    g_eax=behavior_al(g_eax,behavior_byte(g_esi+PC_LEAF_GREEN));
    MEM16(request+PC_SPRITE_TEMPLATE_PITCH)=0;
    MEM16(request+PC_SPRITE_TEMPLATE_ROLL)=0;
    MEM8(request+PC_SPRITE_TEMPLATE_GREEN)=g_eax;
    MEM8(request+PC_SPRITE_TEMPLATE_BLUE)=g_ecx;
    /* The template call returns a duration. The leaf's output slot
       determines whether and where the live color can be written. */
    BEHAVIOR_INVOKE(f,0x449b3d,FC_ENTRY(fc_guest_templateadd),10,g_edx,g_edi);
    g_eax=behavior_word(g_edi);
    if (g_eax) {
        g_ecx=behavior_al(g_ecx,behavior_byte(g_esi+PC_LEAF_RED));
        behavior_store8(g_eax+PC_SPRITE_RED,g_ecx);
        g_edx=behavior_word(g_edi);
        g_eax=behavior_al(g_eax,behavior_byte(g_esi+PC_LEAF_GREEN));
        behavior_store8(g_edx+PC_SPRITE_GREEN,g_eax);
        g_ecx=behavior_word(g_edi);
        g_edx=behavior_al(g_edx,behavior_byte(g_esi+PC_LEAF_BLUE));
        behavior_store8(g_ecx+PC_SPRITE_BLUE,g_edx);
    }
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    player_add(f+8,44);
    g_esp=sp+4;
}

void fc_guest_ribbonrelease(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    g_eax=behavior_word(g_esi+PC_LEAF_SPRITE);
    player_test(g_eax);
    if (g_eax) {
        BEHAVIOR_INVOKE(sp-4,0x449b7d,FC_ENTRY(fc_guest_spriteunlink),g_eax);
        behavior_store(g_esi+PC_LEAF_SPRITE,0);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

static void ribbon_created(uint32_t f) {
    behavior_return(f+16);
    player_add(f+16,44);
    g_esp=f+64;
}

/* Signed angle fields request a draw only when negative. Reload
   the same field after the draw before computing the remainder. */
static uint32_t ribbon_angle(uint32_t f,uint32_t offset,uint32_t site) {
    uint32_t angle=behavior_half(g_edi+offset);
    g_eax=behavior_lo(g_eax,angle);
    if ((int16_t)angle>=0) return angle;
    player_flags(FK_NARROW(FK_TEST,16),angle<<16,angle<<16,0);
    behavior_call(site,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    g_ecx=0u-behavior_i16(g_edi+offset);
    g_edx=g_ecx?g_eax%g_ecx:0;
    if (g_ecx) g_eax/=g_ecx;
    return g_edx;
}

static void ribbon_parameters(uint32_t f) {
    behavior_store(g_esi+PC_FX_METHOD,0x449fb0);
    g_ecx=behavior_al(g_ecx,behavior_byte(g_edi+PC_RIBBON_DEF_TEXTURE));
    behavior_store8(g_esi+PC_RIBBON_TEXTURE,g_ecx);
    g_edx=behavior_lo(g_edx,behavior_half(g_edi+PC_RIBBON_DEF_WIDTH));
    behavior_store16(g_esi+PC_FX_WIDTH,g_edx);
    behavior_store16(g_esi+PC_RIBBON_SPACING,behavior_half(g_edi+PC_RIBBON_DEF_SPACING));
    g_ecx=behavior_lo(g_ecx,behavior_half(g_edi+PC_RIBBON_DEF_JITTER));
    behavior_store16(g_esi+PC_RIBBON_JITTER,g_ecx);
    g_edx=behavior_lo(g_edx,behavior_half(g_edi+PC_RIBBON_DEF_ACCELERATION));
    behavior_store16(g_esi+PC_RIBBON_ACCELERATION,g_edx);
    g_eax=behavior_lo(g_eax,behavior_half(g_edi+PC_RIBBON_DEF_DRAG));
    behavior_store16(g_esi+PC_RIBBON_DRAG,g_eax);
    g_ebp=ribbon_angle(f,PC_RIBBON_DEF_YAW,0x449d63);
    uint32_t pitch=ribbon_angle(f,PC_RIBBON_DEF_PITCH,0x449d82);
    player_sub(0,pitch);
    g_edx=0u-pitch;
    g_eax=f+24;
    BEHAVIOR_INVOKE(f,0x449da1,FC_ENTRY(fc_guest_worldbasis),g_ebp,g_edx,0,g_eax);
    for (unsigned i=0;i<3;i++) {
        uint32_t axis=MEM32(f+48+4*i);
        g_eax=behavior_i16(g_edi+PC_RIBBON_DEF_SPEED);
        g_edx=fc_ribbon_axis(axis,g_eax);
        behavior_store16(g_esi+PC_RIBBON_FLOW+2*i,g_edx);
    }
    uint32_t first=behavior_half(g_edi+PC_RIBBON_DEF_TIMES);
    g_edx=behavior_lo(g_edx,behavior_half(g_edi+PC_RIBBON_DEF_TIMES+2));
    g_eax=behavior_lo(g_eax,behavior_half(g_edi+PC_RIBBON_DEF_TIMES+4));
    MEM16(f+16)=first;
    MEM16(f+18)=g_edx;
    MEM16(f+20)=g_eax;
    /* Source colors are stage-major. The active record stores
       all three red values, then green, then blue. */
    for (unsigned i=0;i<9;i++) {
        uint32_t channel=behavior_byte(g_edi+PC_RIBBON_DEF_RGB+i);
        if (i%3==1) g_edx=behavior_al(g_edx,channel);
        if (i%3==2) g_eax=behavior_al(g_eax,channel);
        behavior_store8(pc_ribbon_color(g_esi,i/3,i%3),channel);
    }
    g_ebx=behavior_lo(g_ebx,MEM16(f+20));
    player_test(g_ecx=0);
}

static void ribbon_rate(uint32_t f) {
    unsigned stage=g_ecx;
    int16_t time=(int16_t)MEM16(f+16+2*stage);
    if (time<FC_RIBBON_MIN_FADE) {
        player_test(g_eax=0);
        behavior_store16(g_esi+PC_RIBBON_RED_RATE+2*stage,0);
        behavior_store16(g_esi+PC_RIBBON_GREEN_RATE+2*stage,0);
        return;
    }
    bool last=stage==FC_RIBBON_LAST_STAGE;
    g_ebp=last?(uint32_t)(int16_t)g_ebx:(uint32_t)time;
    for (unsigned channel=0;channel<3;channel++) {
        /* Red samples its target first. The last stage fades to black. */
        uint32_t input=pc_ribbon_color(g_esi,stage,channel);
        uint32_t next=0;
        if (!channel && stage<FC_RIBBON_LAST_STAGE) next=behavior_byte(input+1);
        uint32_t current=behavior_byte(input);
        if (channel && stage<FC_RIBBON_LAST_STAGE) next=behavior_byte(input+1);
        FcRibbonFade fade=fc_ribbon_fade(current,next,(int16_t)g_ebp);
        player_shift(fade.scaled,((next-current)>>20)&1);
        g_edx=fade.remainder;
        g_eax=fade.rate;
        if (channel!=2 || last) behavior_store16(pc_ribbon_rate(g_esi,stage,channel),g_eax);
    }
}

/* Only the low halfword of the combined times controls width.
   The travel test uses the full sum of three sign-extended times. */
static void ribbon_initial_width(uint32_t f) {
    uint32_t duration=0;
    for (unsigned i=0;i<3;i++) duration+=(uint32_t)(int16_t)MEM16(f+16+2*i);
    behavior_store16(g_esi+PC_RIBBON_WIDTH_RATE,duration);
    if ((int16_t)duration) {
        int16_t size=(int16_t)behavior_half(g_edi+PC_RIBBON_DEF_GROWTH);
        behavior_store16(g_esi+PC_RIBBON_WIDTH_RATE,fc_ribbon_width(size,(int16_t)duration));
    }
    int16_t acceleration=(int16_t)behavior_half(g_edi+PC_RIBBON_DEF_ACCELERATION);
    int16_t jitter=(int16_t)behavior_half(g_edi+PC_RIBBON_DEF_JITTER);
    int16_t speed=(int16_t)behavior_half(g_edi+PC_RIBBON_DEF_SPEED);
    uint16_t flags=fc_ribbon_motion_flags(behavior_half(g_edi+PC_RIBBON_DEF_FLAGS),
                                          speed,jitter,acceleration);
    behavior_store16(g_esi+PC_RIBBON_FLAGS,flags);

    /* Travel uses a new sample of speed and spacing after that store. */
    speed=(int16_t)behavior_half(g_edi+PC_RIBBON_DEF_SPEED);
    g_ecx=behavior_i16(g_edi+PC_RIBBON_DEF_SPACING);
    FcRibbonTravel travel=fc_ribbon_travel(duration,speed,(int16_t)g_ecx);
    g_edx=travel.distance;
    if (travel.swept) behavior_store16(g_esi+PC_RIBBON_FLAGS,flags|FC_RIBBON_SWEPT);
    behavior_store16(g_esi+10,10);
    behavior_store16(g_esi+8,0);
    g_eax=g_esi;
    ribbon_created(f);
}

enum RibbonRatePhase { RIB_RATE_COMPUTE, RIB_RATE_BLUE, RIB_RATE_NEXT };

static void ribbon_rates(uint32_t f,enum RibbonRatePhase phase) {
    do {
        if (phase==RIB_RATE_COMPUTE) {
            ribbon_rate(f);
            /* Only the full final fade writes its blue rate directly.
               The PC tests the saved duration again at this join. */
            phase=g_ecx==FC_RIBBON_LAST_STAGE && (int16_t)MEM16(f+20)>=FC_RIBBON_MIN_FADE
                  ?RIB_RATE_NEXT:RIB_RATE_BLUE;
        }
        if (phase==RIB_RATE_BLUE)
            behavior_store16(g_esi+PC_RIBBON_BLUE_RATE+2*g_ecx,g_eax);
        g_ecx++;
        player_sub(g_ecx,FC_RIBBON_STAGES);
        phase=RIB_RATE_COMPUTE;
    } while (g_ecx<FC_RIBBON_STAGES);
    ribbon_initial_width(f);
}

void fc_guest_ribbonanchor(void) {
    uint32_t f=g_esp-60;
    player_sub(g_esp,44);
    behavior_save(f+16);
    BEHAVIOR_INVOKE(f,0x449cce,FC_ENTRY(fc_guest_poolalloc),PC_RIBBON_BYTES,1);
    g_esi=g_eax;
    if (!g_esi) {
        ribbon_created(f);
        return;
    }
    player_test(g_esi);
    g_eax=g_esi+PC_RIBBON_POOL;
    BEHAVIOR_INVOKE(f,0x449cec,FC_ENTRY(fc_guest_recordcreate),g_eax,PC_LEAF_BYTES,PC_RIBBON_LEAVES);
    player_flags(FK_NARROW(FK_CMP,24),g_eax<<24,1u<<24,!(g_eax&255));
    if ((g_eax&255)!=1) {
        BEHAVIOR_INVOKE(f,0x449cf9,FC_ENTRY(fc_guest_poolfree),g_esi);
        g_eax=0;
        ribbon_created(f);
        return;
    }
    g_edi=MEM32(f+64);
    BEHAVIOR_INVOKE(f,0x449d11,FC_ENTRY(fc_guest_effectinit),g_esi,g_edi);
    ribbon_parameters(f);
    ribbon_rates(f,RIB_RATE_COMPUTE);
}
void fc_guest_resume_ribbonanchor_0(void) { ribbon_rates(g_esp,RIB_RATE_COMPUTE); }
void fc_guest_resume_ribbonanchor_1(void) { ribbon_rates(g_esp,RIB_RATE_BLUE); }
void fc_guest_resume_ribbonanchor_2(void) { ribbon_rates(g_esp,RIB_RATE_NEXT); }

static int ribbon_bit(uint32_t address,unsigned mask) {
    uint32_t bits=behavior_byte(address);
    player_flags(FK_NARROW(FK_TEST,24),bits<<24,mask<<24,0);
    return (bits&mask)!=0;
}

static bool ribbon_local(uint32_t owner) {
    return ribbon_bit(owner+PC_FX_POLICY_HIGH,RIBBON_LOCAL_POLICY>>8);
}

#include "math/native_vector.h"
enum RibbonPhase {
    RIB_OWNER, RIB_DONE, RIB_NEXT, RIB_POSE, RIB_SOCKET, RIB_DELTA, RIB_LOOKUP,
    RIB_LOCAL, RIB_ANCHOR, RIB_Z, RIB_EXTEND, RIB_LEAF, RIB_TINT, RIB_WIDTH,
    RIB_MOVE, RIB_SPRITE, RIB_ADVANCE
};

/* Step scratch survives calls and direct resumptions. The low byte of
   the incoming owner slot records whether to retire the rest of the chain. */
enum {
    RIB_ELAPSED=16, RIB_PREVIOUS_LEAF=20, RIB_PREVIOUS_STAGE=24, RIB_WIDTH_STEP=28,
    RIB_SAVED_NEXT=32, RIB_TIP=36, RIB_GAP=48,
    RIB_BASIS=60, RIB_TRANSLATION=RIB_BASIS+PC_RIBBON_ORIGIN,
    RIB_OWNER_ARG=112, RIB_RETIRE_TAIL=RIB_OWNER_ARG, RIB_TICKS=116
};

/* Subtract each pose component at use time, including the zero
   displacement path where both arguments reference the same pose. */
static void ribbon_delta(void) {
    uint32_t origin=g_eax+PC_RIBBON_ORIGIN;
    uint32_t base=g_ebx+PC_RIBBON_ORIGIN;
    g_ecx=behavior_word(origin);
    g_edi=behavior_word(base);
    g_ecx-=g_edi;
    behavior_store(g_ebp+PC_RIBBON_OFFSET,g_ecx);
    g_edx=behavior_word(origin+4);
    g_edx-=behavior_word(base+4);
    behavior_store(g_ebp+PC_RIBBON_OFFSET+4,g_edx);
    g_eax=behavior_word(origin+8);
    uint32_t z=behavior_word(base+8);
    player_sub(g_eax,z);
    g_eax-=z;
    behavior_store(g_ebp+PC_RIBBON_OFFSET+8,g_eax);
}

/* A socket supplies the translation before this copy. A fixed offset
   supplies it afterwards. Both copies stop at the translation slot. */
static void ribbon_step_basis(uint32_t f) {
    g_esi=g_ebp+PC_FX_POSE;
    g_edi=f+RIB_BASIS;
    behavior_copy(g_edi,g_esi,PC_RIBBON_BASIS_WORDS);
    g_esi+=PC_RIBBON_ORIGIN;
    g_edi+=PC_RIBBON_ORIGIN;
    g_ecx=0;
}

static void ribbon_socket(uint32_t f) {
    if (g_ecx) {
        unsigned index=behavior_byte(g_ebp+PC_FX_SELECTOR);
        if (index<=3) {
            g_eax=index;
            g_edx=f+RIB_TRANSLATION;
            player_flags(FK_NARROW(FK_CMP,24),index<<24,3u<<24,index<3);
            BEHAVIOR_INVOKE(f,0x44950f,FC_ENTRY(fc_guest_frame_socket),g_ecx,g_eax,g_edx);
            ribbon_step_basis(f);
            g_eax=f+RIB_BASIS;
            return;
        }
    }
    g_eax=g_ebx;
}

static void ribbon_lookup(void) {
    player_test(g_eax);
    g_ecx=g_eax?behavior_word(g_eax+PC_FX_LINK_SOURCE):0;
}
static void ribbon_local_pose(uint32_t f) {
    g_edx=g_ebp+PC_FX_POSE;
    uint32_t object=g_eax;
    g_eax=behavior_al(g_eax,behavior_byte(g_ebp+PC_FX_SELECTOR));
    BEHAVIOR_INVOKE(f,0x449564,FC_ENTRY(fc_guest_effectanchor),g_ecx,g_esi,g_eax,1,object,g_edx);
}

static enum RibbonPhase ribbon_pose(uint32_t f) {
    BEHAVIOR_INVOKE(f,0x44949a,FC_ENTRY(fc_guest_ribbonpose),g_ebp);
    g_ebx=g_eax;
    if (ribbon_bit(g_ebp+PC_RIBBON_FLAGS,FC_RIBBON_FIXED_OFFSET)) {
        ribbon_step_basis(f);
        MEM32(f+RIB_TRANSLATION)=g_ecx=behavior_word(g_ebp+PC_RIBBON_OFFSET);
        g_ebx=f+RIB_BASIS;
        MEM32(f+RIB_TRANSLATION+4)=g_edx=behavior_word(g_ebp+PC_RIBBON_OFFSET+4);
        MEM32(f+RIB_TRANSLATION+8)=g_eax=behavior_word(g_ebp+PC_RIBBON_OFFSET+8);
        return RIB_ANCHOR;
    }
    g_esi=behavior_lo(g_esi,behavior_half(g_ebp+PC_FX_POLICY));
    g_eax=behavior_word(g_ebp+PC_FX_ATTACHMENT);
    player_flags(FK_TEST,g_esi,RIBBON_LOCAL_POLICY,0);
    if (g_esi&RIBBON_LOCAL_POLICY) return RIB_LOOKUP;
    ribbon_lookup();
    return RIB_SOCKET;
}

static void ribbon_anchor_position(uint32_t f) {
    if (ribbon_local(g_ebp)) {
        g_ecx=f+RIB_TIP;
        g_edx=g_ebp+PC_RIBBON_TRANSLATION;
        BEHAVIOR_INVOKE(f,0x44957c,FC_ENTRY(fc_guest_transform_one),g_ebx,g_edx,g_ecx);
        g_edx=MEM32(f+RIB_TIP+8);
        g_ecx=MEM32(f+RIB_TIP+4);
        g_eax=MEM32(f+RIB_TIP);
        return;
    }
    if (ribbon_bit(g_ebp+PC_RIBBON_FLAGS,FC_RIBBON_FIXED_OFFSET)) {
        MEM32(f+RIB_TIP)=g_eax=behavior_word(g_ebp+PC_RIBBON_OFFSET);
        MEM32(f+RIB_TIP+4)=g_ecx=behavior_word(g_ebp+PC_RIBBON_OFFSET+4);
        g_edx=behavior_word(g_ebp+PC_RIBBON_OFFSET+8);
    } else {
        /* The PC computes the transformed offset before publishing
           the original offset relative to the pose translation. */
        g_eax=f+RIB_TIP;
        g_esi=g_ebp+PC_RIBBON_OFFSET;
        BEHAVIOR_INVOKE(f,0x4495be,FC_ENTRY(fc_guest_transform_many),g_ebx,g_esi,g_eax,1);
        uint32_t origin=g_ebx+PC_RIBBON_ORIGIN;
        g_eax=behavior_word(origin);
        g_ecx=behavior_word(g_esi);
        g_eax+=g_ecx;
        MEM32(f+RIB_TIP)=g_eax;
        g_ecx=behavior_word(origin+4);
        g_ecx+=behavior_word(g_ebp+PC_RIBBON_OFFSET+4);
        MEM32(f+RIB_TIP+4)=g_ecx;
        g_edx=behavior_word(g_ebp+PC_RIBBON_OFFSET+8);
        uint32_t z=behavior_word(origin+8);
        player_add(g_edx,z);
        g_edx+=z;
    }
    MEM32(f+RIB_TIP+8)=g_edx;
}

static void ribbon_extend(uint32_t f) {
    g_esi=behavior_word(g_ebp+PC_RIBBON_FIRST_LEAF);
    MEM32(f+RIB_GAP)=g_eax-behavior_word(g_esi+PC_LEAF_X);
    g_eax=behavior_word(g_ebp+PC_RIBBON_FIRST_LEAF);
    MEM32(f+RIB_GAP+4)=g_ecx-behavior_word(g_eax+PC_LEAF_Y);
    g_ecx=behavior_word(g_ebp+PC_RIBBON_FIRST_LEAF);
    uint32_t z=behavior_word(g_ecx+PC_LEAF_Z);
    player_sub(g_edx,z);
    MEM32(f+RIB_GAP+8)=g_edx-z;
    g_edx=f+RIB_GAP;
    BEHAVIOR_INVOKE(f,0x449608,FC_ENTRY(fc_guest_distance3),g_edx);
    g_esi=fc_shift_signed(g_eax,4);
    if (!ribbon_bit(g_ebp+PC_RIBBON_FLAGS_HIGH,FC_RIBBON_NO_EMISSION>>8)) {
        for (;;) {
            /* The high half of the distance call or the preceding child
               survives the load of the next spacing halfword. */
            g_eax=behavior_lo(g_eax,behavior_half(g_ebp+PC_RIBBON_SPACING));
            FcRibbonSpacing gap=fc_ribbon_spacing(g_esi,g_eax);
            if (!gap.take) break;
            g_edi=g_ebp+PC_RIBBON_POOL;
            player_sub(g_esi,g_eax);
            g_esi=gap.remaining;
            BEHAVIOR_INVOKE(f,0x449630,FC_ENTRY(fc_guest_recordtake),g_edi);
            if (g_eax) {
                player_test(g_eax);
                g_ecx=f+RIB_TIP;
                BEHAVIOR_INVOKE(f,0x449644,FC_ENTRY(fc_guest_ribbonbirth),g_ebp,g_eax,g_ecx,g_ebx);
            }
        }
    }
    g_esi=behavior_word(g_ebp+PC_RIBBON_FIRST_LEAF);
    player_test(g_esi);
}

/* Advance at most one frame on a due timer. The increment is visible
   even when the frame wraps and the first frame has to be read again. */
static void ribbon_animate(uint32_t f) {
    g_eax=behavior_lo(g_eax,MEM16(f+RIB_TICKS));
    behavior_store16(g_esi+PC_LEAF_TIMER,behavior_half(g_esi+PC_LEAF_TIMER)-g_eax);
    if ((int16_t)behavior_half(g_esi+PC_LEAF_TIMER)>0) return;
    uint8_t current=behavior_byte(g_esi+PC_LEAF_FRAME);
    g_ecx=behavior_i8(g_esi+PC_LEAF_FRAME_COUNT);
    g_edx=behavior_i8(g_esi+PC_LEAF_FIRST_FRAME);
    FcRibbonFrame frame=fc_ribbon_frame(current,(int8_t)g_edx,(int8_t)g_ecx);
    g_ecx=(uint32_t)frame.end;
    behavior_store8(g_esi+PC_LEAF_FRAME,(uint8_t)frame.advanced);
    g_eax=(uint32_t)frame.advanced;
    if (frame.wrap) {
        g_ecx=behavior_al(g_ecx,behavior_byte(g_esi+PC_LEAF_FIRST_FRAME));
        behavior_store8(g_esi+PC_LEAF_FRAME,g_ecx);
    }
    g_edx=behavior_lo(g_edx,behavior_half(g_esi+PC_LEAF_INTERVAL));
    behavior_store16(g_esi+PC_LEAF_TIMER,g_edx);
}

/* Countdown expiration retires the remainder of this chain now. The
   floor test runs after this point and can only mark a future visit. */
static void ribbon_begin_leaf(uint32_t f) {
    uint8_t life=behavior_byte(g_esi+PC_LEAF_LIFE);
    g_eax=behavior_al(g_eax,life);
    MEM32(f+RIB_SAVED_NEXT)=g_edx=behavior_word(g_esi+PC_LEAF_NEXT);
    FcRibbonCountdown count=fc_ribbon_countdown((int8_t)life);
    if (count.decrement) behavior_store8(g_esi+PC_LEAF_LIFE,count.remaining);
    if (count.mark)
        behavior_store8(g_esi+PC_LEAF_FLAGS,behavior_byte(g_esi+PC_LEAF_FLAGS)|FC_LEAF_MARKED);
    if (ribbon_bit(g_esi+PC_LEAF_FLAGS,FC_LEAF_MARKED)) MEM8(f+RIB_RETIRE_TAIL)=1;
    ribbon_animate(f);
}

static bool ribbon_tint_targets(uint32_t f) {
    uint8_t stage=behavior_byte(g_esi+PC_LEAF_STAGE);
    g_ebx=behavior_al(g_ebx,stage);
    enum FcRibbonTint target=fc_ribbon_tint_target(stage);
    if (target==FC_RIBBON_FADED) return false;
    uint32_t rate=g_ebp+2*stage;
    uint32_t ticks=MEM32(f+RIB_TICKS);
    g_ecx=fc_ribbon_tint_step(behavior_i16(rate+PC_RIBBON_RED_RATE),ticks);
    g_edi=fc_ribbon_tint_step(behavior_i16(rate+PC_RIBBON_GREEN_RATE),ticks);
    g_edx=fc_ribbon_tint_step(behavior_i16(rate+PC_RIBBON_BLUE_RATE),ticks);
    player_flags(FK_NARROW(FK_CMP,24),(uint32_t)stage<<24,2u<<24,stage<2);
    g_eax=stage;
    if (target==FC_RIBBON_TO_BLACK) {
        MEM32(f-4)=MEM32(f-8)=MEM32(f-12)=0;
    } else {
        /* Only the low bytes are colors. Keep the high lanes in the
           three arguments for a continuation inside this call frame. */
        uint32_t next=g_ebp+stage+1;
        MEM32(f-4)=g_ebx=behavior_al(g_ebx,behavior_byte(next+PC_RIBBON_BLUE));
        g_ebx=behavior_al(g_ebx,behavior_byte(next+PC_RIBBON_GREEN));
        g_eax=behavior_byte(next+PC_RIBBON_RED);
        MEM32(f-8)=g_ebx;
        MEM32(f-12)=g_eax;
    }
    return true;
}

static void ribbon_tint(uint32_t f) {
    MEM32(f-16)=g_edx;
    MEM32(f-20)=g_edi;
    MEM32(f-24)=g_ecx;
    MEM32(f-28)=g_esi;
    behavior_call(0x449721,FC_ENTRY(fc_guest_ribbonpair),f-32,7);
    g_eax=(uint8_t)g_eax==0;
    if (!g_eax) return;

    uint8_t stage=(uint8_t)(behavior_byte(g_esi+PC_LEAF_STAGE)+1);
    g_ecx=behavior_al(g_ecx,stage);
    behavior_store8(g_esi+PC_LEAF_STAGE,stage);
    g_eax=stage;
    if (stage>=FC_RIBBON_STAGES) return;
    g_eax=g_ebp+stage;
    g_edx=behavior_al(g_edx,behavior_byte(g_eax+PC_RIBBON_RED));
    behavior_store8(g_esi+PC_LEAF_RED,g_edx);
    g_ecx=behavior_byte(g_eax+PC_RIBBON_GREEN);
    behavior_store8(g_esi+PC_LEAF_GREEN,g_ecx);
    g_edx=behavior_al(g_edx,behavior_byte(g_eax+PC_RIBBON_BLUE));
    behavior_store8(g_esi+PC_LEAF_BLUE,g_edx);
}

static bool ribbon_step_width(uint32_t f) {
    g_eax=behavior_lo(g_eax,MEM16(f+RIB_WIDTH_STEP));
    behavior_store16(g_esi+PC_LEAF_RADIUS,behavior_half(g_esi+PC_LEAF_RADIUS)+g_eax);
    if (!ribbon_bit(g_ebp+PC_RIBBON_FLAGS_HIGH,FC_RIBBON_MOVING>>8)) return false;
    g_eax=behavior_lo(g_eax,behavior_half(g_ebp+PC_RIBBON_ACCELERATION));
    g_edx=MEM32(f+RIB_ELAPSED);
    if ((uint16_t)g_eax) {
        g_ecx=(uint32_t)(int16_t)g_eax;
        g_eax=fc_ribbon_accumulate(g_ecx,g_edx);
        behavior_store16(g_esi+PC_LEAF_VY,behavior_half(g_esi+PC_LEAF_VY)+g_eax);
    }
    return true;
}

static void ribbon_move(void) {
    int16_t drag=(int16_t)behavior_half(g_ebp+PC_RIBBON_DRAG);
    if (drag) {
        for (unsigned axis=0;axis<3;++axis) {
            uint32_t address=g_esi+PC_LEAF_VELOCITY+axis*2;
            int16_t speed=(int16_t)behavior_half(address);
            if (axis) drag=(int16_t)behavior_half(g_ebp+PC_RIBBON_DRAG);
            behavior_store16(address,fc_ribbon_damp(speed,drag));
        }
    }
    /* Use the stored, narrowed velocities. X is already published by the
       time the vertical component is sampled again. */
    uint32_t vx=behavior_i16(g_esi+PC_LEAF_VX);
    uint32_t x=behavior_word(g_esi+PC_LEAF_X);
    uint32_t y=behavior_word(g_esi+PC_LEAF_Y);
    uint32_t vz=behavior_i16(g_esi+PC_LEAF_VZ);
    behavior_store(g_esi+PC_LEAF_X,fc_ribbon_position(x,vx,g_edx));
    uint32_t vy=behavior_i16(g_esi+PC_LEAF_VY);
    g_edi=fc_ribbon_position(y,vy,g_edx);
    uint32_t z=behavior_word(g_esi+PC_LEAF_Z);
    g_eax=fc_ribbon_position(0,vz,g_edx);
    g_ecx=z+g_eax;
    behavior_store(g_esi+PC_LEAF_Y,g_edi);
    behavior_store(g_esi+PC_LEAF_Z,g_ecx);
}

static bool ribbon_retiring(uint32_t f) {
    g_eax=behavior_al(g_eax,MEM8(f+RIB_RETIRE_TAIL));
    if ((uint8_t)g_eax) return true;
    g_edx=behavior_byte(g_esi+PC_LEAF_STAGE);
    g_ecx=MEM8(f+RIB_PREVIOUS_STAGE)+g_edx;
    return fc_ribbon_expired(MEM8(f+RIB_PREVIOUS_STAGE),g_edx);
}

/* Sprite updates precede retirement. Recheck the mode before releasing
   the handle and unlink the leaf through the previous surviving link. */
static enum RibbonPhase ribbon_finish_leaf(uint32_t f) {
    if (ribbon_bit(g_ebp+PC_RIBBON_FLAGS,FC_RIBBON_SPRITES))
        BEHAVIOR_INVOKE(f,0x44982c,FC_ENTRY(fc_guest_ribbonupdate),g_esi);
    if (ribbon_retiring(f)) {
        if (ribbon_bit(g_ebp+PC_RIBBON_FLAGS,FC_RIBBON_SPRITES))
            BEHAVIOR_INVOKE(f,0x449888,FC_ENTRY(fc_guest_ribbonrelease),g_esi);
        g_ecx=MEM32(f+RIB_PREVIOUS_LEAF);
        g_edx=g_ebp+PC_RIBBON_POOL;
        BEHAVIOR_INVOKE(f,0x44989a,FC_ENTRY(fc_guest_recordreturn),g_edx,g_ecx,g_esi);
        g_eax=behavior_word(g_ebp+PC_RIBBON_FIRST_LEAF);
        if (!g_eax && ribbon_bit(g_ebp+PC_RIBBON_FLAGS,FC_RIBBON_RETIRE_EMPTY))
            return RIB_DONE;
        return RIB_ADVANCE;
    }

    /* A floor mark survives until ribbon_begin_leaf on the next visit. */
    if (ribbon_bit(g_ebp+PC_RIBBON_FLAGS,FC_RIBBON_CHECK_FLOOR)) {
        g_eax=g_esi+PC_LEAF_X;
        BEHAVIOR_INVOKE(f,0x449865,FC_ENTRY(fc_guest_floorquery),g_eax,0,0,0);
        g_ecx=behavior_word(g_esi+PC_LEAF_Y);
        if ((int32_t)g_ecx<(int32_t)g_eax)
            behavior_store8(g_esi+PC_LEAF_FLAGS,behavior_byte(g_esi+PC_LEAF_FLAGS)|FC_LEAF_MARKED);
    }
    MEM32(f+RIB_PREVIOUS_LEAF)=g_esi;
    return RIB_ADVANCE;
}

static enum RibbonPhase ribbon_owner(uint32_t f) {
    g_ecx=MEM32(f+RIB_ELAPSED);
    if (ribbon_bit(g_ebp+PC_FX_FLAGS,FC_FX_DEFER)) return RIB_NEXT;
    MEM32(f+RIB_WIDTH_STEP)=fc_ribbon_accumulate(behavior_i16(g_ebp+PC_RIBBON_WIDTH_RATE),g_ecx);
    g_eax=behavior_word(g_ebp+PC_RIBBON_FIRST_LEAF);
    player_test(g_eax);
    MEM8(f+RIB_PREVIOUS_STAGE)=FC_RIBBON_STAGES;
    MEM32(f+RIB_PREVIOUS_LEAF)=0;
    MEM8(f+RIB_RETIRE_TAIL)=0;
    if (g_eax) return RIB_POSE;
    return ribbon_bit(g_ebp+PC_RIBBON_FLAGS,FC_RIBBON_RETIRE_EMPTY)?RIB_DONE:RIB_NEXT;
}

static void ribbon_step_return(uint32_t f) {
    g_ebp=MEM32(f+12);
    player_add(f+16,92);
    g_esp=f+112;
}

static void ribbon_step(uint32_t f,enum RibbonPhase phase) {
    for (;;) {
        switch (phase) {
        case RIB_OWNER:
            phase=ribbon_owner(f);
            break;
        case RIB_DONE:
            behavior_store8(g_ebp+PC_FX_FLAGS,behavior_byte(g_ebp+PC_FX_FLAGS)|FC_FX_REMOVE);
            phase=RIB_NEXT;
            break;
        case RIB_NEXT:
            g_ebp=behavior_word(g_ebp+PC_FX_NEXT);
            if (!g_ebp) {
                g_ebx=MEM32(f);
                g_esi=MEM32(f+4);
                g_edi=MEM32(f+8);
                ribbon_step_return(f);
                return;
            }
            phase=RIB_OWNER;
            break;
        case RIB_POSE:
            phase=ribbon_pose(f);
            break;
        case RIB_SOCKET:
            ribbon_socket(f);
            /* fall through */
        case RIB_DELTA:
            ribbon_delta();
            phase=RIB_ANCHOR;
            break;
        case RIB_LOOKUP:
            ribbon_lookup();
            /* fall through */
        case RIB_LOCAL:
            ribbon_local_pose(f);
            phase=RIB_ANCHOR;
            break;
        case RIB_ANCHOR:
            ribbon_anchor_position(f);
            phase=RIB_EXTEND;
            break;
        case RIB_Z:
            MEM32(f+RIB_TIP+8)=g_edx;
            phase=RIB_EXTEND;
            break;
        case RIB_EXTEND:
            ribbon_extend(f);
            phase=g_esi?RIB_LEAF:RIB_NEXT;
            break;
        case RIB_LEAF:
            ribbon_begin_leaf(f);
            phase=ribbon_tint_targets(f)?RIB_TINT:RIB_WIDTH;
            break;
        case RIB_TINT:
            ribbon_tint(f);
            phase=RIB_WIDTH;
            break;
        case RIB_WIDTH:
            phase=ribbon_step_width(f)?RIB_MOVE:RIB_SPRITE;
            break;
        case RIB_MOVE:
            ribbon_move();
            phase=RIB_SPRITE;
            break;
        case RIB_SPRITE:
            phase=ribbon_finish_leaf(f);
            break;
        case RIB_ADVANCE:
            /* Use the visited node's stage even when it just retired. */
            g_eax=behavior_al(g_eax,behavior_byte(g_esi+PC_LEAF_STAGE));
            g_esi=MEM32(f+RIB_SAVED_NEXT);
            MEM8(f+RIB_PREVIOUS_STAGE)=g_eax;
            phase=g_esi?RIB_LEAF:RIB_NEXT;
            break;
        }
    }
}

void fc_guest_ribbonstep(void) {
    uint32_t f=g_esp-108;
    g_ecx=MEM32(f+RIB_TICKS)<<4;
    MEM32(f+12)=g_ebp;
    g_ebp=MEM32(f+RIB_OWNER_ARG);
    MEM32(f+RIB_ELAPSED)=g_ecx;
    if (!g_ebp) {
        ribbon_step_return(f);
        return;
    }
    MEM32(f+8)=g_edi;
    MEM32(f+4)=g_esi;
    MEM32(f)=g_ebx;
    ribbon_step(f,RIB_OWNER);
}

void fc_guest_resume_ribbonstep_0(void) { ribbon_step(g_esp,RIB_OWNER); }
void fc_guest_resume_ribbonstep_1(void) { ribbon_step(g_esp,RIB_DONE); }
void fc_guest_resume_ribbonstep_2(void) { ribbon_step(g_esp,RIB_NEXT); }
void fc_guest_resume_ribbonstep_3(void) { ribbon_step(g_esp,RIB_POSE); }
void fc_guest_resume_ribbonstep_4(void) { ribbon_step(g_esp,RIB_SOCKET); }
void fc_guest_resume_ribbonstep_5(void) { ribbon_step(g_esp,RIB_DELTA); }
void fc_guest_resume_ribbonstep_6(void) { ribbon_step(g_esp,RIB_LOOKUP); }
void fc_guest_resume_ribbonstep_7(void) { ribbon_step(g_esp,RIB_LOCAL); }
void fc_guest_resume_ribbonstep_8(void) { ribbon_step(g_esp,RIB_ANCHOR); }
void fc_guest_resume_ribbonstep_9(void) { ribbon_step(g_esp,RIB_Z); }
void fc_guest_resume_ribbonstep_10(void) { ribbon_step(g_esp,RIB_EXTEND); }
void fc_guest_resume_ribbonstep_11(void) { ribbon_step(g_esp,RIB_LEAF); }
void fc_guest_resume_ribbonstep_12(void) { ribbon_step(g_esp+12,RIB_TINT); }
void fc_guest_resume_ribbonstep_13(void) { ribbon_step(g_esp,RIB_WIDTH); }
void fc_guest_resume_ribbonstep_14(void) { ribbon_step(g_esp,RIB_MOVE); }
void fc_guest_resume_ribbonstep_15(void) { ribbon_step(g_esp,RIB_SPRITE); }
void fc_guest_resume_ribbonstep_16(void) { ribbon_step(g_esp,RIB_ADVANCE); }

#include "rendering/models/native_modelsvc.h"
#include "native_strand.h"
#include "rendering/view/rewrite_view_layout.h"

enum {
    TRAIL_START=0x4a2c08, TRAIL_CLIP=0x50e080, TRAIL_Y=0x50e0c0,
    TRAIL_POINT=0x50e120, TRAIL_X=0x50e280,
    TRAIL_CAMERA_BASIS=40, TRAIL_CAMERA_ORIGIN=124,
    TRAIL_SKIP_RANGE=1, TRAIL_RANGE=0x20000
};

/* The mesh frame has three successive uses. The saved pose slots
   become cursors only after projection. Direct entries inherit the
   current contents of these slots, including the last material. */
enum {
    TRAIL_COUNT=16, TRAIL_TEXTURE=20, TRAIL_ATTACHED=24, TRAIL_LOCAL=40,
    TRAIL_DELTA=56, TRAIL_TIP_POSITION=68, TRAIL_MATRIX=80,
    TRAIL_TRANSLATION=TRAIL_MATRIX+PC_RIBBON_ORIGIN,
    TRAIL_OWNER_ARG=132, TRAIL_ORIGIN_ARG=136,

    TRAIL_OFFSET=TRAIL_ATTACHED, TRAIL_PREVIOUS=28, TRAIL_SAMPLE=32,
    TRAIL_FOLLOWING=36, TRAIL_CURSOR=TRAIL_LOCAL, TRAIL_WIDTH=44,
    TRAIL_POINT_OFFSET=48, TRAIL_CLIP_BASE=52,

    TRAIL_NEXT_Y=TRAIL_COUNT, TRAIL_NEXT_X=TRAIL_OFFSET, TRAIL_INDEX=TRAIL_CURSOR,
    TRAIL_SEGMENTS=TRAIL_WIDTH, TRAIL_DEPTH=TRAIL_POINT_OFFSET,
    TRAIL_SPLIT_DEPTH=TRAIL_CLIP_BASE
};
enum TrailPhase {
    TRAIL_OWNER, TRAIL_POSE, TRAIL_TIP, TRAIL_BEGIN, TRAIL_LEAF, TRAIL_Z,
    TRAIL_BASIS, TRAIL_CAMERA, TRAIL_PROJECT, TRAIL_WIDTHS, TRAIL_PREV,
    TRAIL_NORMAL, TRAIL_NEXT, TRAIL_MATERIAL, TRAIL_SEGMENT, TRAIL_SELECT,
    TRAIL_EMIT, TRAIL_ADVANCE, TRAIL_DONE
};

/* Drawing resolves both poses before testing distance. The step and
   birth paths each have different scratch and lookup order. */
static bool trail_resolve(uint32_t f) {
    uint32_t object=g_eax;
    g_edx=behavior_lo(g_esi+PC_FX_POSE,behavior_half(g_esi+PC_FX_POLICY));
    g_eax=behavior_al(g_eax,behavior_byte(g_esi+PC_FX_SELECTOR));
    BEHAVIOR_INVOKE(f,0x4489cd,FC_ENTRY(fc_guest_effectanchor),g_ecx,g_edx,g_eax,1,object,g_esi+PC_FX_POSE);
    MEM32(f+TRAIL_LOCAL)=g_eax;
    BEHAVIOR_INVOKE(f,0x4489da,FC_ENTRY(fc_guest_ribbonpose),g_esi);
    MEM32(f+TRAIL_ATTACHED)=g_eax;
    g_eax=behavior_al(g_eax,behavior_byte(g_esi+PC_FX_MODE));
    if (g_eax&TRAIL_SKIP_RANGE) return true;

    uint32_t attached=MEM32(f+TRAIL_ATTACHED);
    uint32_t position=(attached?attached:MEM32(f+TRAIL_LOCAL))+PC_RIBBON_ORIGIN;
    uint32_t origin=MEM32(f+TRAIL_ORIGIN_ARG);
    for (unsigned i=0;i<2;++i) {
        uint32_t value=behavior_word(position+4*i);
        MEM32(f+TRAIL_DELTA+4*i)=value-behavior_word(origin+4*i);
    }
    g_eax=behavior_word(position+8);
    g_edx=behavior_word(origin+8);
    g_ecx=f+TRAIL_DELTA;
    player_sub(g_eax,g_edx);
    g_eax-=g_edx;
    MEM32(f+TRAIL_DELTA+8)=g_eax;
    if (attached) BEHAVIOR_INVOKE(f,0x448a24,FC_ENTRY(fc_guest_length),g_ecx);
    else BEHAVIOR_INVOKE(f,0x448a68,FC_ENTRY(fc_guest_length),g_ecx);
    return (int32_t)g_eax<TRAIL_RANGE;
}

static void trail_world_tip(uint32_t f) {
    uint32_t tip=f+TRAIL_TIP_POSITION;
    uint32_t offset=g_esi+PC_RIBBON_OFFSET;
    if (ribbon_bit(g_esi+PC_RIBBON_FLAGS,FC_RIBBON_FIXED_OFFSET)) {
        for (unsigned i=0;i<3;++i) MEM32(tip+4*i)=behavior_word(offset+4*i);
    } else {
        /* Preserve the multiply into scratch, then add the original
           offset to the pose origin in the mesh caller's read order. */
        g_eax=offset;
        g_edx=MEM32(f+TRAIL_ATTACHED);
        g_ecx=tip;
        BEHAVIOR_INVOKE(f,0x448b7e,FC_ENTRY(fc_guest_transform_many),g_edx,g_eax,g_ecx,1);
        uint32_t origin=MEM32(f+TRAIL_ATTACHED)+PC_RIBBON_ORIGIN;
        uint32_t x=behavior_word(offset);
        x+=behavior_word(origin);
        uint32_t y=behavior_word(offset+4);
        uint32_t z=behavior_word(offset+8);
        MEM32(tip)=x;
        MEM32(tip+4)=y+behavior_word(origin+4);
        MEM32(tip+8)=z+behavior_word(origin+8);
    }
    g_eax=behavior_word(PC_VIEW);
    for (unsigned i=0;i<3;++i) {
        g_edx=behavior_word(g_eax+TRAIL_CAMERA_ORIGIN+4*i);
        behavior_store16(TRAIL_POINT+2*i,fc_ribbon_packed(MEM32(tip+4*i),g_edx));
    }
}

/* A live owner contributes an extra point, with its initial radius and
   colors. After a stop both passes start directly at the first leaf. */
static void trail_tip(uint32_t f) {
    if (ribbon_bit(g_esi+PC_RIBBON_FLAGS_HIGH,FC_RIBBON_NO_EMISSION>>8)) {
        g_eax=behavior_word(PC_VIEW);
        return;
    }
    g_edx=behavior_lo(g_edx,behavior_half(g_esi+PC_FX_WIDTH));
    behavior_store16(TRAIL_START+PC_LEAF_RADIUS,g_edx);
    g_eax=behavior_al(g_eax,behavior_byte(g_esi+PC_RIBBON_RED));
    behavior_store8(TRAIL_START+PC_LEAF_RED,g_eax);
    g_ecx=behavior_al(g_ecx,behavior_byte(g_esi+PC_RIBBON_GREEN));
    behavior_store8(TRAIL_START+PC_LEAF_GREEN,g_ecx);
    g_edx=behavior_al(g_edx,behavior_byte(g_esi+PC_RIBBON_BLUE));
    behavior_store8(TRAIL_START+PC_LEAF_BLUE,g_edx);
    behavior_store(TRAIL_START+PC_LEAF_NEXT,g_edi);
    if (ribbon_local(g_esi)) {
        uint32_t tip=f+TRAIL_TIP_POSITION;
        g_edx=MEM32(f+TRAIL_ATTACHED);
        g_eax=tip;
        g_ecx=g_esi+PC_RIBBON_TRANSLATION;
        BEHAVIOR_INVOKE(f,0x448ac7,FC_ENTRY(fc_guest_transform_one),g_edx,g_ecx,g_eax);
        behavior_store16(TRAIL_POINT+PC_POINT_X,fc_ribbon_packed(MEM32(tip),0));
        g_eax=behavior_word(PC_VIEW);
        behavior_store16(TRAIL_POINT+PC_POINT_Y,fc_ribbon_packed(MEM32(tip+4),0));
        g_edx=fc_ribbon_packed(MEM32(tip+8),0);
        behavior_store16(TRAIL_POINT+PC_POINT_Z,g_edx);
    } else trail_world_tip(f);
    MEM32(f+TRAIL_COUNT)=1;
}

/* The point cursor addresses Y. The Z continuation already has a
   relative coordinate in EDX. A marked leaf ends the visible chain. */
static void trail_points(uint32_t f,enum TrailPhase phase) {
    if (phase==TRAIL_BEGIN) g_ecx=TRAIL_POINT+PC_POINT_Y+PC_POINT_BYTES*MEM32(f+TRAIL_COUNT);
    for (;;) {
        if (phase==TRAIL_Z) {
            behavior_store16(g_ecx+2,fc_ribbon_packed(g_edx,0));
        } else {
            if (ribbon_bit(g_edi+PC_LEAF_FLAGS,FC_LEAF_MARKED)) return;
            bool local=ribbon_local(g_esi);
            for (unsigned i=0;i<3;++i) {
                uint32_t value=behavior_word(g_edi+PC_LEAF_X+4*i);
                uint32_t origin=local?0:behavior_word(g_eax+TRAIL_CAMERA_ORIGIN+4*i);
                g_edx=fc_ribbon_packed(value,origin);
                behavior_store16(g_ecx-2+2*i,g_edx);
            }
        }
        g_edi=behavior_word(g_edi+PC_LEAF_NEXT);
        g_edx=++MEM32(f+TRAIL_COUNT);
        g_ecx+=PC_POINT_BYTES;
        if (!g_edi) return;
        phase=TRAIL_LEAF;
    }
}

static void trail_basis(uint32_t f) {
    bool local=ribbon_local(g_esi);
    uint32_t pose=MEM32(f+(local?TRAIL_ATTACHED:TRAIL_LOCAL));
    uint32_t origin=pose+PC_RIBBON_ORIGIN;
    uint32_t camera=g_eax;
    uint32_t eye=camera+TRAIL_CAMERA_ORIGIN;
    uint32_t x=behavior_word(eye);
    MEM32(f+TRAIL_DELTA)=behavior_word(origin)-x;
    uint32_t y=behavior_word(origin+4);
    MEM32(f+TRAIL_DELTA+4)=y-behavior_word(eye+4);
    uint32_t z=behavior_word(origin+8);
    g_edi=behavior_word(eye+8);
    player_sub(z,g_edi);
    MEM32(f+TRAIL_DELTA+8)=z-g_edi;
    if (local) {
        g_eax=camera+TRAIL_CAMERA_BASIS;
        g_ecx=pose;
        g_edx=f+TRAIL_MATRIX;
        BEHAVIOR_INVOKE(f,0x448ca5,FC_ENTRY(fc_guest_transform_many),g_eax,g_ecx,g_edx,3);
        g_eax=behavior_word(PC_VIEW);
    } else {
        behavior_copy(f+TRAIL_MATRIX,camera+TRAIL_CAMERA_BASIS,PC_RIBBON_BASIS_WORDS);
        g_ecx=0;
        g_edx=MEM32(f+TRAIL_DELTA+4);
        g_edi=f+TRAIL_TRANSLATION;
        g_esi=MEM32(f+TRAIL_OWNER_ARG);
    }
}

static void trail_camera(uint32_t f) {
    g_edx=f+TRAIL_TRANSLATION;
    g_ecx=f+TRAIL_DELTA;
    player_add(g_eax,TRAIL_CAMERA_BASIS);
    g_eax+=TRAIL_CAMERA_BASIS;
    BEHAVIOR_INVOKE(f,0x448d05,FC_ENTRY(fc_guest_transform_many),g_eax,g_ecx,g_edx,1);
    g_edi=MEM32(f+TRAIL_COUNT);
    bool local=ribbon_local(g_esi);
    MEM32(f-4)=g_edi;
    MEM32(f-8)=MEM32(f-12)=TRAIL_POINT;
    MEM32(f-16)=f+TRAIL_MATRIX;
    if (local) {
        g_edx=f+TRAIL_MATRIX;
        behavior_call(0x448d27,FC_ENTRY(fc_guest_model_local),f-20,0);
    } else {
        g_eax=f+TRAIL_MATRIX;
        behavior_call(0x448d33,FC_ENTRY(fc_guest_model_vector),f-20,0);
    }
}

/* The four transform arguments are still on the stack at this entry. */
static void trail_project(uint32_t f) {
    player_add(f-16,16);
    BEHAVIOR_INVOKE(f,0x448d46,FC_ENTRY(fc_guest_projectpoints),TRAIL_POINT,TRAIL_CLIP,g_edi);
    if (ribbon_bit(g_esi+PC_RIBBON_FLAGS_HIGH,FC_RIBBON_NO_EMISSION>>8))
        MEM32(f+TRAIL_SAMPLE)=g_ecx=behavior_word(g_esi+PC_RIBBON_FIRST_LEAF);
    else MEM32(f+TRAIL_SAMPLE)=TRAIL_START;
}

/* A joint sees three clip bytes. The drawing pass sees two. A skipped
   joint must leave both old offsets in place. */
static void trail_normal(uint32_t f) {
    uint32_t previous=MEM32(f+TRAIL_PREVIOUS),next=MEM32(f+TRAIL_FOLLOWING);
    uint32_t clip=behavior_byte(g_eax+MEM32(f+TRAIL_CURSOR));
    clip|=behavior_byte(TRAIL_CLIP+previous);
    clip|=behavior_byte(TRAIL_CLIP+next);
    if (!fc_ribbon_clip(clip)) return;

    /* Use the current radius with the previous sample's depth. */
    uint32_t a=TRAIL_POINT+PC_POINT_BYTES*previous,b=TRAIL_POINT+PC_POINT_BYTES*next;
    int16_t depth=(int16_t)behavior_half(a+PC_POINT_Z);
    uint32_t radius=behavior_i16(MEM32(f+TRAIL_SAMPLE)+PC_LEAF_RADIUS);
    MEM32(f+TRAIL_WIDTH)=fc_strand_projected_width(radius<<4,depth);

    /* Publish the raw normal before its scaled replacement. A collapsed
       chord zeros the same slots in reverse order. */
    uint32_t pos=MEM32(f+TRAIL_OFFSET);
    int16_t y1=(int16_t)behavior_half(b+PC_POINT_Y);
    int16_t y0=(int16_t)behavior_half(a+PC_POINT_Y);
    int16_t x0=(int16_t)behavior_half(a+PC_POINT_X);
    int16_t x1=(int16_t)behavior_half(b+PC_POINT_X);
    FcRibbonNormal normal=fc_ribbon_normal(x0,y0,x1,y1);
    behavior_store16(TRAIL_X+pos,normal.x);
    behavior_store16(TRAIL_Y+pos,normal.y);
    MEM32(f+TRAIL_FOLLOWING)=(uint32_t)normal.x;
    MEM32(f+TRAIL_PREVIOUS)=(uint32_t)normal.y;
    FcStrandOffset offset=fc_strand_offset(normal.x,normal.y,MEM32(f+TRAIL_WIDTH));
    if (offset.span) {
        behavior_store16(TRAIL_X+pos,offset.x);
        behavior_store16(TRAIL_Y+pos,offset.y);
    } else {
        behavior_store16(TRAIL_Y+pos,0);
        behavior_store16(TRAIL_X+pos,0);
    }
}

/* The cursor stays two points ahead. Clamp the outer neighbor to
   the final sample so the last chord uses just the final segment. */
static void trail_widths(uint32_t f,enum TrailPhase phase) {
    if (phase==TRAIL_WIDTHS) {
        if ((int32_t)g_edi<=0) return;
        MEM32(f+TRAIL_CURSOR)=2;
        MEM32(f+TRAIL_POINT_OFFSET)=MEM32(f+TRAIL_OFFSET)=0;
        MEM32(f+TRAIL_CLIP_BASE)=g_eax=TRAIL_CLIP-2;
        phase=TRAIL_NORMAL;
    }
    for (;;) {
        if (phase==TRAIL_PREV) g_eax=MEM32(f+TRAIL_CLIP_BASE);
        if (phase!=TRAIL_NEXT) trail_normal(f);
        uint32_t cursor=MEM32(f+TRAIL_CURSOR);
        /* Publish the unclamped pair before following the sample link. */
        MEM32(f+TRAIL_FOLLOWING)=cursor;
        MEM32(f+TRAIL_PREVIOUS)=cursor-2;
        MEM32(f+TRAIL_SAMPLE)=behavior_word(MEM32(f+TRAIL_SAMPLE)+PC_LEAF_NEXT);
        uint32_t count=MEM32(f+TRAIL_COUNT);
        if ((int32_t)cursor>=(int32_t)count) MEM32(f+TRAIL_FOLLOWING)=count-1;
        MEM32(f+TRAIL_POINT_OFFSET)+=PC_POINT_BYTES;
        MEM32(f+TRAIL_OFFSET)+=2;
        MEM32(f+TRAIL_CURSOR)=cursor+1;
        g_eax=cursor-1;
        if ((int32_t)g_eax>=(int32_t)count) return;
        phase=TRAIL_PREV;
    }
}

static enum FcRibbonMaterial trail_material(uint32_t owner,uint16_t flags) {
    int8_t key=(flags&FC_RIBBON_SPLIT)?0:(int8_t)behavior_byte(owner+PC_RIBBON_TEXTURE);
    return fc_ribbon_material(flags,key);
}

/* Restart from the first sample. Animated ribbons leave the material
   slot alone until a segment qualifies for emission. */
static void trail_start_material(uint32_t f) {
    uint16_t flags=behavior_half(g_esi+PC_RIBBON_FLAGS);
    g_edi=(flags&FC_RIBBON_NO_EMISSION)?behavior_word(g_esi+PC_RIBBON_FIRST_LEAF):TRAIL_START;
    enum FcRibbonMaterial material=trail_material(g_esi,flags);
    if (material==FC_RIBBON_ANIMATED) return;
    g_ebp=material==FC_RIBBON_UNTEXTURED?0:pc_ribbon_material(material);
    MEM32(f+TRAIL_TEXTURE)=g_ebp;
}

static bool trail_choose(uint32_t f) {
    unsigned bits=behavior_byte(TRAIL_CLIP+g_edx);
    bits|=behavior_byte(TRAIL_CLIP+g_edx+1);
    if (!fc_ribbon_clip(bits)) return false;
    uint32_t owner=MEM32(f+TRAIL_OWNER_ARG);
    uint8_t flags=behavior_byte(owner+PC_RIBBON_FLAGS);
    if (trail_material(owner,flags)==FC_RIBBON_ANIMATED) {
        uint32_t next=behavior_word(g_edi+PC_LEAF_NEXT);
        int8_t frame=(int8_t)behavior_byte((next?next:g_edi)+PC_LEAF_FRAME);
        MEM32(f+TRAIL_TEXTURE)=g_ebp=pc_ribbon_material(frame);
    }
    return true;
}

enum { TRAIL_RGB_COMMAND=0x5c, TRAIL_BLEND=2 };

/* Each field follows the live material and sheet pointers again. */
static uint32_t trail_sheet(uint32_t field) {
    uint32_t id=behavior_word(g_ebp+PC_RIBBON_SHEET);
    uint32_t sheet=behavior_word(fc_draw_sheet_slot(id));
    return behavior_word(sheet+field);
}

/* UVs wind from (u,v) to (endU,v), (endU,endV), (u,endV).
   Read each origin again after publishing its two starting bytes. */
static void trail_uv(uint32_t packet) {
    for (unsigned axis=0;axis<2;++axis) {
        uint32_t origin=g_ebp+(axis?PC_RIBBON_V:PC_RIBBON_U);
        unsigned start=behavior_byte(origin);
        behavior_store8(fc_draw_uv(packet,axis?1:3)+axis,start);
        behavior_store8(fc_draw_uv(packet,0)+axis,start);
        unsigned size=behavior_byte(g_ebp+(axis?PC_RIBBON_V_SIZE:PC_RIBBON_U_SIZE));
        unsigned end=fc_ribbon_uv(behavior_byte(origin),size);
        behavior_store8(fc_draw_uv(packet,2+axis)+axis,end);
        behavior_store8(fc_draw_uv(packet,1+axis)+axis,end);
    }
}

static void trail_rgb(uint32_t packet,unsigned vertex,uint32_t source) {
    uint32_t dest=fc_draw_colour(packet,vertex)+1;
    for (unsigned i=0;i<3;++i)
        behavior_store8(dest+i,source?behavior_byte(source+PC_LEAF_RED+i):0);
}

static void trail_textured(uint32_t f,uint32_t packet) {
    behavior_store8(packet+FC_DRAW_COMMAND,TRAIL_RGB_COMMAND|FC_MODEL_TEXTURED);
    behavior_store8(packet+FC_DRAW_BLEND,TRAIL_BLEND);
    behavior_store(packet+FC_DRAW_PALETTE,trail_sheet(PC_SPRITE_SHEET_PALETTE)+FC_MODEL_RGB_PALETTE);
    behavior_store8(packet+FC_DRAW_FORMAT,(trail_sheet(PC_SPRITE_SHEET_FORMAT)>>16)&15);
    behavior_store(packet+FC_DRAW_PIXELS,trail_sheet(PC_SPRITE_SHEET_PIXELS));
    behavior_store8(packet+FC_DRAW_SLOT,behavior_byte(g_ebp+PC_RIBBON_SHEET));
    trail_uv(packet);

    /* The link is sampled between reading and writing the first red. */
    unsigned red=behavior_byte(g_edi+PC_LEAF_RED);
    uint32_t next=behavior_word(g_edi+PC_LEAF_NEXT);
    behavior_store8(packet+FC_DRAW_COLOUR+1,red);
    behavior_store8(packet+FC_DRAW_COLOUR+2,behavior_byte(g_edi+PC_LEAF_GREEN));
    behavior_store8(packet+FC_DRAW_COLOUR+3,behavior_byte(g_edi+PC_LEAF_BLUE));
    trail_rgb(packet,1,g_edi);
    trail_rgb(packet,2,next);
    trail_rgb(packet,3,next);
    behavior_store(packet,fc_ribbon_packet_depth(MEM16(f+TRAIL_DEPTH)));
    behavior_store8(packet+FC_DRAW_COLOUR,0);
}

static uint16_t trail_coordinate(uint32_t offset_slot,enum FcRibbonFace face,unsigned index) {
    unsigned corner=index/2,axis=index%2;
    uint32_t point=g_esi+PC_POINT_BYTES*(corner/2)+2*axis;
    uint32_t value=behavior_half(point);
    int side=fc_ribbon_side(face,corner);
    if (side) {
        uint32_t offset=behavior_half(offset_slot);
        value+=side>0?offset:0-offset;
    }
    return (uint16_t)value;
}

static bool trail_visible(uint32_t packet,int16_t first_x,int16_t last_y) {
    for (unsigned i=0;i<4;++i) {
        int16_t x=i?(int16_t)behavior_half(fc_draw_x(packet,i)):first_x;
        if (!fc_ribbon_visible_x(x)) continue;
        int16_t y=i==3?last_y:(int16_t)behavior_half(fc_draw_y(packet,i));
        if (fc_ribbon_visible_y(y)) return true;
    }
    return false;
}

/* Reserve before reading coordinates. Textured quads write both Xs
   before both Ys at each end. The negative half samples the first X
   two writes earlier than the other faces. */
static bool trail_vertices(uint32_t f,uint32_t packet,enum FcRibbonFace face) {
    static const uint8_t textured_order[8]={0,2,1,3,4,6,5,7};
    unsigned sample=face==FC_RIBBON_NEGATIVE?5:7;
    /* Each endpoint keeps the two offset addresses, but reads the
       halfword again for every displaced corner. A write to the packet
       may overlap a saved address on direct entry. */
    uint32_t offsets[2]={TRAIL_X+2*g_edx,TRAIL_Y+2*g_edx};
    uint32_t next_x=face==FC_RIBBON_POSITIVE?MEM32(f+TRAIL_NEXT_X):0;
    behavior_store(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    int16_t first_x=0,last_y=0;
    for (unsigned i=0;i<8;++i) {
        unsigned index=face==FC_RIBBON_FULL?textured_order[i]:i;
        if (i==4) offsets[0]=face==FC_RIBBON_POSITIVE?next_x:MEM32(f+TRAIL_NEXT_X);
        if (face==FC_RIBBON_FULL && index==5) offsets[1]=MEM32(f+TRAIL_NEXT_Y);
        uint16_t value=trail_coordinate(offsets[index%2],face,index);
        /* The split faces fetch Y between computing and storing the
           displaced X at the far end. Their center line has no offset. */
        if (face!=FC_RIBBON_FULL && i+1==sample) offsets[1]=MEM32(f+TRAIL_NEXT_Y);
        if (i==sample) first_x=(int16_t)behavior_half(fc_draw_x(packet,0));
        behavior_store16(packet+FC_DRAW_XY+2*index,value);
        last_y=(int16_t)value;
    }
    if (trail_visible(packet,first_x,last_y)) return true;

    /* Rewind the live cursor without erasing the discarded vertices. */
    behavior_store(FC_DRAW_CURSOR,behavior_word(FC_DRAW_CURSOR)-FC_DRAW_PACKET_BYTES);
    return false;
}

/* The center line is colored and both outer edges are black. Only a
   visible positive half can start the second packet. Keep the saved link
   for both halves, even if a color write changes the live chain. */
static void trail_split(uint32_t f,uint32_t first) {
    uint32_t next=behavior_word(g_edi+PC_LEAF_NEXT);
    trail_rgb(first,0,0);
    behavior_store8(first+FC_DRAW_COMMAND,TRAIL_RGB_COMMAND);
    behavior_store8(first+FC_DRAW_BLEND,TRAIL_BLEND);
    trail_rgb(first,1,g_edi);
    trail_rgb(first,2,next);
    /* The depth is sampled while the last black corner is being written.
       Keep the word alive through any overlapping green and blue stores. */
    uint32_t edge=fc_draw_colour(first,3);
    behavior_store8(edge+1,0);
    uint32_t depth=fc_ribbon_packet_depth(MEM16(f+TRAIL_DEPTH));
    behavior_store8(edge+2,0);
    behavior_store8(edge+3,0);
    behavior_store(first,depth);

    uint32_t second=behavior_word(FC_DRAW_CURSOR);
    MEM32(f+TRAIL_SPLIT_DEPTH)=depth;
    if (!trail_vertices(f,second,FC_RIBBON_NEGATIVE)) {
        g_ebp=MEM32(f+TRAIL_TEXTURE);
        g_edx=MEM32(f+TRAIL_INDEX);
        return;
    }

    behavior_store8(second+FC_DRAW_COMMAND,TRAIL_RGB_COMMAND);
    behavior_store8(second+FC_DRAW_BLEND,TRAIL_BLEND);
    trail_rgb(second,0,g_edi);
    trail_rgb(second,1,0);
    trail_rgb(second,2,0);
    edge=fc_draw_colour(second,3);
    behavior_store8(edge+1,next?behavior_byte(next+PC_LEAF_RED):0);
    behavior_store8(edge+2,next?behavior_byte(next+PC_LEAF_GREEN):0);
    unsigned blue=next?behavior_byte(next+PC_LEAF_BLUE):0;
    g_ebp=MEM32(f+TRAIL_TEXTURE);
    behavior_store8(edge+3,blue);
    depth=MEM32(f+TRAIL_SPLIT_DEPTH);
    /* Both leading color bytes retain their old values on rejection. */
    behavior_store8(second+FC_DRAW_COLOUR,0);
    behavior_store(second,depth);
    g_edx=MEM32(f+TRAIL_INDEX);
    behavior_store8(first+FC_DRAW_COLOUR,0);
}

static void trail_packets(uint32_t f) {
    int16_t a=(int16_t)behavior_half(g_esi+PC_POINT_Z);
    int16_t b=(int16_t)behavior_half(g_esi+PC_POINT_BYTES+PC_POINT_Z);
    uint32_t first=behavior_word(FC_DRAW_CURSOR);
    MEM32(f+TRAIL_DEPTH)=fc_ribbon_depth(a,b);
    if (g_ebp) {
        bool visible=trail_vertices(f,first,FC_RIBBON_FULL);
        g_ebp=MEM32(f+TRAIL_TEXTURE);
        if (visible) trail_textured(f,first);
    } else if (trail_vertices(f,first,FC_RIBBON_POSITIVE)) {
        trail_split(f,first);
    } else g_ebp=MEM32(f+TRAIL_TEXTURE);
#ifdef FC_DESKTOP_PLAYER
    /* Only an admitted live tip can contribute. Vertex one carries
       its color in both materials. The observer checks world space. */
    if (g_edi==TRAIL_START && MEM32(FC_DRAW_CURSOR)>first)
        fc_light_trail(MEM32(f+TRAIL_OWNER_ARG),fc_light_position_at(f+TRAIL_TIP_POSITION),
                       MEM32(fc_draw_colour(first,1))&0xffffff00u,first);
#endif
}

static enum TrailPhase trail_start(uint32_t f) {
    if (ribbon_bit(g_esi+PC_FX_FLAGS,FC_FX_DEFER)) return TRAIL_DONE;
    g_edi=behavior_word(g_esi+PC_RIBBON_FIRST_LEAF);
    MEM32(f+TRAIL_COUNT)=MEM32(f+TRAIL_PREVIOUS)=0;
    MEM32(f+TRAIL_FOLLOWING)=1;
    if (!g_edi) return TRAIL_DONE;
    g_eax=behavior_word(g_esi+PC_FX_ATTACHMENT);
    if (g_eax) {
        player_sub(g_eax,g_ebx);
        g_ecx=behavior_word(g_eax+PC_FX_LINK_SOURCE);
    } else player_test(g_ecx=0);
    return TRAIL_POSE;
}

static enum TrailPhase trail_segments(uint32_t f) {
    g_ecx=MEM32(f+TRAIL_COUNT);
    MEM32(f+TRAIL_INDEX)=g_edx=0;
    MEM32(f+TRAIL_SEGMENTS)=g_eax=g_ecx-1;
    if ((int32_t)g_eax<=0) return TRAIL_DONE;
    MEM32(f+TRAIL_NEXT_Y)=TRAIL_Y+2;
    MEM32(f+TRAIL_NEXT_X)=TRAIL_X+2;
    g_esi=TRAIL_POINT;
    return TRAIL_SEGMENT;
}

static void trail_return(uint32_t f) {
    g_esi=MEM32(f+8);
    g_ebx=MEM32(f+12);
    player_add(f+16,112);
    g_esp=f+132;
}

static void trail_mesh(uint32_t f,enum TrailPhase phase) {
    for (;;) {
        switch (phase) {
        case TRAIL_OWNER:
            phase=trail_start(f);
            break;
        case TRAIL_POSE:
            phase=trail_resolve(f)?TRAIL_TIP:TRAIL_DONE;
            break;
        case TRAIL_TIP:
            trail_tip(f);
            phase=TRAIL_BEGIN;
            break;
        case TRAIL_BEGIN: case TRAIL_LEAF: case TRAIL_Z:
            trail_points(f,phase);
            phase=TRAIL_BASIS;
            break;
        case TRAIL_BASIS:
            if ((int32_t)MEM32(f+TRAIL_COUNT)<2) phase=TRAIL_DONE;
            else {
                trail_basis(f);
                phase=TRAIL_CAMERA;
            }
            break;
        case TRAIL_CAMERA:
            trail_camera(f);
            phase=TRAIL_PROJECT;
            break;
        case TRAIL_PROJECT:
            trail_project(f);
            phase=TRAIL_WIDTHS;
            break;
        case TRAIL_WIDTHS: case TRAIL_PREV: case TRAIL_NORMAL: case TRAIL_NEXT:
            trail_widths(f,phase);
            trail_start_material(f);
            phase=trail_segments(f);
            break;
        case TRAIL_MATERIAL:
            MEM32(f+TRAIL_TEXTURE)=g_ebp;
            phase=trail_segments(f);
            break;
        case TRAIL_SEGMENT:
            phase=trail_choose(f)?TRAIL_EMIT:TRAIL_ADVANCE;
            break;
        case TRAIL_SELECT:
            MEM32(f+TRAIL_TEXTURE)=g_ebp;
            phase=TRAIL_EMIT;
            break;
        case TRAIL_EMIT:
            trail_packets(f);
            phase=TRAIL_ADVANCE;
            break;
        case TRAIL_ADVANCE:
            g_edi=behavior_word(g_edi+PC_LEAF_NEXT);
            MEM32(f+TRAIL_NEXT_X)+=2;
            g_ecx=MEM32(f+TRAIL_NEXT_Y)+2;
            g_eax=MEM32(f+TRAIL_SEGMENTS);
            MEM32(f+TRAIL_INDEX)=++g_edx;
            MEM32(f+TRAIL_NEXT_Y)=g_ecx;
            g_esi+=PC_POINT_BYTES;
            if ((int32_t)g_edx<(int32_t)g_eax) phase=TRAIL_SEGMENT;
            else {
                g_esi=MEM32(f+TRAIL_OWNER_ARG);
                phase=TRAIL_DONE;
            }
            break;
        case TRAIL_DONE:
            MEM32(f+TRAIL_OWNER_ARG)=g_esi=behavior_word(g_esi+PC_FX_NEXT);
            if (!g_esi) {
                g_ebp=MEM32(f);
                g_edi=MEM32(f+4);
                trail_return(f);
                return;
            }
            phase=TRAIL_OWNER;
            break;
        }
    }
}

void fc_guest_ribbonmesh(void) {
    uint32_t f=g_esp-128;
    MEM32(f+12)=g_ebx;
    MEM32(f+8)=g_esi;
    g_esi=MEM32(f+TRAIL_OWNER_ARG);
    g_ebx=0;
    if (!g_esi) {
        trail_return(f);
        return;
    }
    MEM32(f+4)=g_edi;
    MEM32(f)=g_ebp;
    g_ebp=MEM32(f+TRAIL_TEXTURE);
    trail_mesh(f,TRAIL_OWNER);
}

void fc_guest_resume_ribbonmesh_0(void) { trail_mesh(g_esp,TRAIL_OWNER); }
void fc_guest_resume_ribbonmesh_1(void) { trail_mesh(g_esp,TRAIL_POSE); }
void fc_guest_resume_ribbonmesh_2(void) { trail_mesh(g_esp,TRAIL_TIP); }
void fc_guest_resume_ribbonmesh_3(void) { trail_mesh(g_esp,TRAIL_BEGIN); }
void fc_guest_resume_ribbonmesh_4(void) { trail_mesh(g_esp,TRAIL_LEAF); }
void fc_guest_resume_ribbonmesh_5(void) { trail_mesh(g_esp,TRAIL_Z); }
void fc_guest_resume_ribbonmesh_6(void) { trail_mesh(g_esp,TRAIL_BASIS); }
void fc_guest_resume_ribbonmesh_7(void) { trail_mesh(g_esp,TRAIL_CAMERA); }
void fc_guest_resume_ribbonmesh_8(void) { trail_mesh(g_esp+16,TRAIL_PROJECT); }
void fc_guest_resume_ribbonmesh_9(void) { trail_mesh(g_esp,TRAIL_WIDTHS); }
void fc_guest_resume_ribbonmesh_10(void) { trail_mesh(g_esp,TRAIL_PREV); }
void fc_guest_resume_ribbonmesh_11(void) { trail_mesh(g_esp,TRAIL_NORMAL); }
void fc_guest_resume_ribbonmesh_12(void) { trail_mesh(g_esp,TRAIL_NEXT); }
void fc_guest_resume_ribbonmesh_13(void) { trail_mesh(g_esp,TRAIL_MATERIAL); }
void fc_guest_resume_ribbonmesh_14(void) { trail_mesh(g_esp,TRAIL_SEGMENT); }
void fc_guest_resume_ribbonmesh_15(void) { trail_mesh(g_esp,TRAIL_SELECT); }
void fc_guest_resume_ribbonmesh_16(void) { trail_mesh(g_esp,TRAIL_EMIT); }
void fc_guest_resume_ribbonmesh_17(void) { trail_mesh(g_esp,TRAIL_ADVANCE); }
void fc_guest_resume_ribbonmesh_18(void) { trail_mesh(g_esp,TRAIL_DONE); }

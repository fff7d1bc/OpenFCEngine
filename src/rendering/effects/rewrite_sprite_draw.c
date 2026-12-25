/* Boundary for the sprite registry's effect owners and renderers.
   Keep the borrowed guest stack live wherever a child writes through it. */
#include "native_sprite_draw.h"
#include "native_effectsvc.h"
#include "rewrite_effect_layout.h"
#include "rendering/rewrite_draw_layout.h"
#include "math/native_integer.h"
#include "rendering/models/native_modelsvc.h"
#include "rewrite_sprite_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rewrite_sprites_frame.h"
#ifdef FC_DESKTOP_PLAYER
#include "rendering/opengl/local_lights.h"
#include "rendering/opengl/wide.h"
#endif

enum {
    SPRITE_OWNERS=0x4a13e0, SPRITE_FRAGMENT_COUNT=0x50e8d8
};

/* Definition fields and the 152-byte effect owner. The auxiliary
   pointer is a handle to a separate live sprite in the spatial grid.
   This effect treats the common width field as a radius. */
enum {
    SPRITE_DEF_TYPE=52, SPRITE_DEF_RADIUS=54,
    SPRITE_DEF_DIRECTION_YAW=56, SPRITE_DEF_DIRECTION_PITCH=58,
    SPRITE_DEF_SPEED=60, SPRITE_DEF_ACCELERATION=62, SPRITE_DEF_RGB=65,
    SPRITE_DEF_TARGET=69, SPRITE_DEF_FADE=72, SPRITE_DEF_GROWTH=74, SPRITE_DEF_RATE=76,
    SPRITE_DEF_ANGLES=78, SPRITE_DEF_FLAGS=86
};
enum {
    SPRITE_OWNER_DURATION=22,
    SPRITE_OWNER_X=PC_FX_POSE+36, SPRITE_OWNER_Y=92, SPRITE_OWNER_Z=96,
    SPRITE_OWNER_TYPE=100, SPRITE_OWNER_FLAGS=102, SPRITE_OWNER_MOVING=104,
    SPRITE_HANDLE=PC_FX_AUXILIARY, SPRITE_VX=112, SPRITE_VY=114, SPRITE_VZ=116,
    SPRITE_GROWTH=118, SPRITE_INTERVAL=120, SPRITE_YAW=122, SPRITE_PITCH=124,
    SPRITE_YAW_RATE=126, SPRITE_PITCH_RATE=128, SPRITE_ACCELERATION=130,
    SPRITE_START_RGB=135, SPRITE_TARGET_RGB=139,
    SPRITE_RED_RATE=142, SPRITE_GREEN_RATE=144, SPRITE_BLUE_RATE=146,
    SPRITE_FADE_TIME=148, SPRITE_OWNER_BYTES=152
};
enum { SPRITE_LINK_X=40, SPRITE_LINK_Y=44, SPRITE_LINK_Z=48 };

static inline uint32_t sprite_asr(uint32_t value,unsigned n) {
    return fc_asr32(value,n&31);
}
static inline void sprite_leave(uint32_t sp,uint32_t locals) {
    player_add(sp-locals,locals);
    g_esp=sp+4;
}

static uint32_t sprite_rate(uint32_t delta,int16_t duration) {
    FcSpriteRate color=fc_sprite_color_rate(delta,duration);
    player_shift(delta<<12,(delta>>20)&1);
    g_edx=color.remainder;
    return color.rate;
}

void fc_guest_spritecolorrates(void) {
    uint32_t sp=g_esp,owner=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    g_ecx=owner;
    unsigned shared=sprites_byte(owner+SPRITE_OWNER_FLAGS+1)&(FC_SPRITE_SHARED_FADE>>8);
    int16_t duration=(int16_t)sprites_half(owner+SPRITE_FADE_TIME);
    if (duration<FC_SPRITE_MIN_FADE || shared) {
        if (duration<FC_SPRITE_MIN_FADE) player_test(g_eax=0);
        else {
            uint32_t intensity=sprites_byte(owner+SPRITE_START_RGB);
            intensity+=sprites_byte(owner+SPRITE_START_RGB+2);
            intensity+=sprites_byte(owner+SPRITE_START_RGB+1);
            g_eax=sprite_rate(intensity,duration);
        }
        for (unsigned i=0;i<3;i++) sprites_store16(owner+SPRITE_RED_RATE+2*i,g_eax);
    } else {
        /* Start the next channel before publishing the previous slope. */
        uint32_t start=sprites_byte(owner+SPRITE_START_RGB);
        for (unsigned i=0;i<3;i++) {
            g_eax=sprite_rate(sprites_byte(owner+SPRITE_TARGET_RGB+i)-start,duration);
            if (i<2) start=sprites_byte(owner+SPRITE_START_RGB+1+i);
            sprites_store16(owner+SPRITE_RED_RATE+2*i,g_eax);
        }
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* Launch direction is independent of the sprite's yaw and pitch.
   Read the speed again for every component of the rotated basis. */
static void sprite_initial_velocity(uint32_t f,uint32_t owner,uint32_t source) {
    uint32_t basis=f+8;
    g_edx=basis;
    uint32_t pitch=sprites_i16(source+SPRITE_DEF_DIRECTION_PITCH);
    g_ecx=sprites_i16(source+SPRITE_DEF_DIRECTION_YAW);
    player_sub(0,pitch);
    g_eax=0u-pitch;
    SPRITES_INVOKE(f,0x42ed33,FC_ENTRY(fc_guest_worldbasis),g_ecx,g_eax,0,g_edx);
    for (unsigned i=0;i<3;++i) {
        uint32_t direction=sprite_asr(MEM32(basis+24+i*4),4);
        g_ecx=sprites_i16(source+SPRITE_DEF_SPEED);
        sprites_store16(owner+SPRITE_VX+i*2,fc_sprite_scale(direction,g_ecx,12));
    }
    sprites_store16(owner+SPRITE_ACCELERATION,sprites_half(source+SPRITE_DEF_ACCELERATION));
}

static void sprite_owner_fields(uint32_t f,uint32_t owner,uint32_t source) {
    sprites_store8(owner+SPRITE_OWNER_TYPE,sprites_byte(source+SPRITE_DEF_TYPE));
    sprites_store16(owner+PC_FX_WIDTH,sprites_half(source+SPRITE_DEF_RADIUS));
    sprite_initial_velocity(f,owner,source);
    sprites_store16(owner+SPRITE_GROWTH,sprites_half(source+SPRITE_DEF_GROWTH));
    sprites_store16(owner+SPRITE_OWNER_FLAGS,sprites_half(source+SPRITE_DEF_FLAGS));
    sprites_store(owner+PC_FX_METHOD,0x42ef50);
    for (unsigned i=0;i<4;i++) {
        uint32_t value=sprites_half(source+SPRITE_DEF_ANGLES+2*i);
        if (i==2) g_ecx=fc_frame_low16(g_ecx,value);
        sprites_store16(owner+SPRITE_YAW+2*i,value);
    }
    uint32_t rate=sprites_i16(source+SPRITE_DEF_RATE);
    if (rate) g_ecx=rate;
    sprites_store16(owner+SPRITE_INTERVAL,fc_sprite_interval((int16_t)rate));
    sprites_store(owner+SPRITE_HANDLE,0);
    for (unsigned i=0;i<2;++i) {
        uint32_t from=source+(i?SPRITE_DEF_TARGET:SPRITE_DEF_RGB);
        uint32_t to=owner+(i?SPRITE_TARGET_RGB:SPRITE_START_RGB);
        sprites_store8(to,sprites_byte(from));
        sprites_store8(to+1,sprites_byte(from+1));
        g_ecx=fc_frame_low8(g_ecx,sprites_byte(from+2));
        sprites_store8(to+2,g_ecx);
    }
    sprites_store16(owner+SPRITE_FADE_TIME,sprites_half(source+SPRITE_DEF_FADE));
    g_eax=sprites_half(source+SPRITE_DEF_SPEED) || sprites_half(source+SPRITE_DEF_ACCELERATION);
    sprites_store8(owner+SPRITE_OWNER_MOVING,g_eax);
    sprites_store16(owner+8,0);
    sprites_store16(owner+10,1);
    uint32_t count=sprites_word(SPRITE_OWNERS);
    player_flags(FK_INC,count,1,0);
    g_edx=count+1;
    MEM32(f-4)=owner;
    sprites_store(SPRITE_OWNERS,g_edx);
    sprites_call(0x42ee5b,FC_ENTRY(fc_guest_spritecolorrates),f-8,1);
    g_eax=g_esi;
}

void fc_guest_spriteowner(void) {
    uint32_t sp=g_esp,f=sp-44;
    g_eax=sprites_word(SPRITE_OWNERS);
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    /* Count 350 still permits allocation. Sample again before incrementing. */
    if ((int32_t)g_eax>FC_SPRITE_LAST_ADMITTED_COUNT) g_eax=0;
    else {
        player_sub(g_eax,FC_SPRITE_LAST_ADMITTED_COUNT);
        SPRITES_INVOKE(f,0x42ecf0,FC_ENTRY(fc_guest_poolalloc),SPRITE_OWNER_BYTES,1);
        g_esi=g_eax;
        if (g_esi) {
            g_edi=MEM32(sp+4);
            player_test(g_esi);
            SPRITES_INVOKE(f,0x42ed0a,FC_ENTRY(fc_guest_effectinit),g_esi,g_edi);
            sprite_owner_fields(f,g_esi,g_edi);
        }
    }
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    sprite_leave(sp,36);
}

static void sprite_start(uint32_t f) {
    uint32_t owner=g_esi,parent=sprites_word(owner+PC_FX_ATTACHMENT);
    player_test(parent);
    g_ecx=parent?sprites_word(parent+PC_FX_LINK_SOURCE):0;
    MEM32(f-4)=owner+PC_FX_POSE;
    g_edx=fc_frame_low16(owner+PC_FX_POSE,sprites_half(owner+PC_FX_POLICY));
    MEM32(f-8)=parent;
    g_eax=fc_frame_low8(parent,sprites_byte(owner+PC_FX_SELECTOR));
    MEM32(f-12)=1;
    MEM32(f-16)=g_eax;
    MEM32(f-20)=g_edx;
    MEM32(f-24)=g_ecx;
    sprites_call(0x42eff5,FC_ENTRY(fc_guest_effectanchor),f-28,6);
    g_edi=g_eax;
    g_eax=fc_frame_low8(g_eax,sprites_byte(owner+PC_FX_POLICY));
    if (g_eax&4) {
        fc_frame_test8(g_eax,4);
        g_eax=owner+SPRITE_VX;
        SPRITES_INVOKE(f,0x42f00e,FC_ENTRY(fc_guest_model_vector),g_edi,g_eax,g_eax,1);
    }
    /* Test each angle before consuming a draw. The draw can change its
       amplitude or the next angle. Keep the low twelve random bits. */
    for (unsigned i=0;i<2;++i) {
        uint32_t field=owner+SPRITE_YAW+2*i;
        uint32_t angle=sprites_i16(field);
        if ((int32_t)angle>=0) continue;
        fc_frame_cmp16(angle,0);
        sprites_call(i?0x42f03e:0x42f01d,FC_ENTRY(fc_guest_rng_draw_secondary),f-4,0);
        angle=sprites_i16(field);
        if (i) g_edx=angle;
        else g_ecx=angle;
        g_eax=fc_sprite_random_angle(g_eax,(int16_t)angle);
        sprites_store16(field,g_eax);
    }
    player_add(g_edi,0x24);
    g_edi+=0x24;
    SPRITES_INVOKE(f,0x42f05d,FC_ENTRY(fc_guest_spriteinit),owner,g_edi);
    player_flags(FK_TEST,g_eax,255,0);
    g_eax&=255;
}

void fc_guest_spritemethod(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    g_ebx=MEM32(sp+16);
    g_ebp=MEM32(sp+12);
    g_esi=MEM32(sp+8);
    g_edi=MEM32(sp+4);
    SPRITES_INVOKE(f,0x42ef68,FC_ENTRY(fc_guest_effectprefix),g_edi,g_esi,g_ebp,g_ebx);
    if (g_eax || g_edi==1) player_test(g_eax=0);
    else if (g_edi==FC_FX_METHOD_START) sprite_start(f);
    else if (g_edi==FC_FX_METHOD_RELEASE) {
        g_edx=sprites_word(SPRITE_OWNERS)-1;
        sprites_store(SPRITE_OWNERS,g_edx);
        g_eax=sprites_word(g_esi+SPRITE_HANDLE);
        player_test(g_eax);
        if (g_eax) {
            SPRITES_INVOKE(f,0x42efb0,FC_ENTRY(fc_guest_spriteunlink),g_eax);
            sprites_store(g_esi+SPRITE_HANDLE,0);
        }
        SPRITES_INVOKE(f,0x42efc0,FC_ENTRY(fc_guest_poolfree),g_esi);
        player_test(g_eax=0);
    } else {
        g_eax=g_edi-FC_FX_METHOD_RELEASE;
        player_sub(g_edi-1,FC_FX_METHOD_RELEASE-1);
        SPRITES_INVOKE(f,0x42ef8e,FC_ENTRY(fc_guest_effectcommon),g_edi,g_esi,g_ebp,g_ebx);
    }
    fc_frame_return(sp);
}

/* The resolver fills the type byte. Leave it and the padding alone. */
static void sprite_template(uint32_t request,uint32_t owner,uint32_t pos) {
    uint32_t diameter=fc_sprite_diameter((int16_t)sprites_half(owner+PC_FX_WIDTH));
    MEM16(request+PC_SPRITE_TEMPLATE_HEIGHT)=(uint16_t)diameter;
    MEM16(request+PC_SPRITE_TEMPLATE_WIDTH)=(uint16_t)diameter;
    MEM8(request+PC_SPRITE_TEMPLATE_FLOOR)=255;
    uint32_t x=sprites_word(pos);
    MEM16(request+PC_SPRITE_TEMPLATE_ROLL)=0;
    MEM32(request+PC_SPRITE_TEMPLATE_X)=x;
    uint32_t flags=sprites_byte(owner+SPRITE_OWNER_FLAGS);
    uint32_t y=sprites_word(pos+4);
    MEM32(request+PC_SPRITE_TEMPLATE_Y)=y;
    MEM8(request+PC_SPRITE_TEMPLATE_FLAGS)=(uint8_t)(flags|FC_SPRITE_PROTECTED);
    uint32_t z=sprites_word(pos+8);
    uint32_t period=sprites_half(owner+SPRITE_INTERVAL);
    uint32_t elevation=sprite_asr(y,4);
    player_shift(elevation,(y>>3)&1);
    MEM16(request+PC_SPRITE_TEMPLATE_ELEVATION)=(uint16_t)elevation;
    uint32_t yaw=sprites_half(owner+SPRITE_YAW);
    MEM32(request+PC_SPRITE_TEMPLATE_Z)=z;
    uint32_t pitch=sprites_half(owner+SPRITE_PITCH);
    MEM16(request+PC_SPRITE_TEMPLATE_YAW)=(uint16_t)yaw;
    uint32_t red=sprites_byte(owner+SPRITE_START_RGB);
    MEM16(request+PC_SPRITE_TEMPLATE_INTERVAL)=(uint16_t)period;
    uint32_t blue=sprites_byte(owner+SPRITE_START_RGB+2);
    MEM16(request+PC_SPRITE_TEMPLATE_PITCH)=(uint16_t)pitch;
    uint32_t green=sprites_byte(owner+SPRITE_START_RGB+1);
    MEM8(request+PC_SPRITE_TEMPLATE_RED)=(uint8_t)red;
    MEM8(request+PC_SPRITE_TEMPLATE_BLUE)=(uint8_t)blue;
    g_edx=sprites_i8(owner+SPRITE_OWNER_TYPE);
    MEM8(request+PC_SPRITE_TEMPLATE_GREEN)=(uint8_t)green;
}

void fc_guest_spriteinit(void) {
    uint32_t sp=g_esp,f=sp-48;
    MEM32(f)=g_esi;
    g_esi=MEM32(sp+4);
    uint32_t owner=g_esi;
    sprite_template(f+4,owner,MEM32(sp+8));

    /* The callback writes a handle over the owner's argument and returns
       a duration separately. A duration alone does not mean success. */
    g_eax=sp+4;
    g_ecx=f+4;
    SPRITES_INVOKE(f,0x42f113,FC_ENTRY(fc_guest_templateadd),g_edx,g_ecx,g_eax);
    g_ecx=MEM32(sp+4);
    sprites_store(owner+SPRITE_HANDLE,g_ecx);
    if (!g_ecx) {
        sprites_store8(owner+PC_FX_FLAGS,sprites_byte(owner+PC_FX_FLAGS)|FC_FX_REMOVE);
        g_eax=fc_frame_low8(g_eax,0);
    } else {
        /* Inherit the low halfword only for an unconfigured duration.
           Keep a configured countdown and reload the handle between colors. */
        if (!sprites_half(owner+SPRITE_OWNER_DURATION)) {
            sprites_store16(owner+PC_FX_FINAL_TIMER,g_eax);
            sprites_store16(owner+SPRITE_OWNER_DURATION,g_eax);
        }
        sprites_store8(g_ecx+PC_SPRITE_RED,sprites_byte(owner+SPRITE_START_RGB));
        g_ecx=sprites_word(owner+SPRITE_HANDLE);
        g_edx=fc_frame_low8(g_edx,sprites_byte(owner+SPRITE_START_RGB+1));
        sprites_store8(g_ecx+PC_SPRITE_GREEN,g_edx);
        g_eax=sprites_word(owner+SPRITE_HANDLE);
        g_ecx=fc_frame_low8(g_ecx,sprites_byte(owner+SPRITE_START_RGB+2));
        sprites_store8(g_eax+PC_SPRITE_BLUE,g_ecx);
        g_eax=fc_frame_low8(g_eax,1);
    }
    g_esi=MEM32(f);
    sprite_leave(sp,44);
}

void fc_guest_spriteinterpolate(void) {
    uint32_t sp=g_esp,owner=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_eax=owner;
    for (unsigned i=0;i<3;i++) {
        uint32_t delta=MEM32(sp+8+4*i);
        g_ecx=delta;
        if (!delta) {
            player_test(0);
            continue;
        }
        uint32_t node=sprites_word(owner+SPRITE_HANDLE),goal,current;
        if (i==2) {
            /* The blue target reaches AL before the final component is read. */
            goal=sprites_byte(owner+SPRITE_TARGET_RGB+2);
            g_eax=fc_frame_low8(g_eax,goal);
            current=sprites_byte(node+PC_SPRITE_BLUE);
        } else {
            current=sprites_byte(node+PC_SPRITE_RED+i);
            goal=sprites_byte(owner+SPRITE_TARGET_RGB+i);
        }
        FcSpriteColor color=fc_sprite_color_step(current,goal,delta);
        g_edx=goal;
        g_ecx=color.sum;
        player_sub(g_ecx,goal);
        sprites_store8(node+PC_SPRITE_RED+i,color.value);
    }
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* Translation and growth use sixteen times the tick count. Acceleration
   updates the signed halfword before the Y velocity is sampled. */
static void sprite_motion(uint32_t owner,uint32_t elapsed) {
    uint32_t acceleration=sprites_i16(owner+SPRITE_ACCELERATION);
    if (acceleration) {
        g_edx=fc_sprite_scale(elapsed,acceleration,12);
        sprites_store16(owner+SPRITE_VY,sprites_half(owner+SPRITE_VY)+g_edx);
    }
    if (sprites_byte(owner+SPRITE_OWNER_MOVING)&1) {
        uint32_t vx=sprites_i16(owner+SPRITE_VX);
        uint32_t x=sprites_word(owner+SPRITE_OWNER_X);
        g_ebx=sprites_word(owner+SPRITE_OWNER_Y);
        uint32_t vz=sprites_i16(owner+SPRITE_VZ);
        sprites_store(owner+SPRITE_OWNER_X,x+fc_sprite_scale(vx,elapsed,8));
        g_ebx+=fc_sprite_scale(sprites_i16(owner+SPRITE_VY),elapsed,8);
        g_edx=sprites_word(owner+SPRITE_OWNER_Z)+fc_sprite_scale(vz,elapsed,8);
        sprites_store(owner+SPRITE_OWNER_Y,g_ebx);
        sprites_store(owner+SPRITE_OWNER_Z,g_edx);
    }
    uint32_t growth=sprites_i16(owner+SPRITE_GROWTH);
    if (growth) {
        g_edx=growth;
        g_ecx=fc_sprite_scale(elapsed,growth,12);
        sprites_store16(owner+PC_FX_WIDTH,sprites_half(owner+PC_FX_WIDTH)+g_ecx);
    }
}

/* Angles and color rates use raw ticks. Billboards ignore pitch and
   skip even the yaw write for a stationary angle. */
static void sprite_advance(uint32_t owner,uint32_t f) {
    sprite_motion(owner,g_ecx);
    uint32_t ticks=g_ebp;
    uint16_t flags=(uint16_t)sprites_half(owner+SPRITE_OWNER_FLAGS);
    g_ecx=fc_frame_low16(g_ecx,flags);
    uint32_t yaw=sprites_i16(owner+SPRITE_YAW_RATE);
    if (!(flags&FC_SPRITE_BILLBOARD)) {
        uint32_t pitch=sprites_i16(owner+SPRITE_PITCH_RATE);
        sprites_store16(owner+SPRITE_YAW,sprites_half(owner+SPRITE_YAW)+fc_sprite_scale(yaw,ticks,8));
        g_edx=fc_sprite_scale(pitch,ticks,8);
        sprites_store16(owner+SPRITE_PITCH,sprites_half(owner+SPRITE_PITCH)+g_edx);
    } else if (yaw) {
        g_edx=fc_sprite_scale(yaw,ticks,8);
        sprites_store16(owner+SPRITE_YAW,sprites_half(owner+SPRITE_YAW)+g_edx);
    }
    int16_t duration=(int16_t)sprites_half(owner+SPRITE_FADE_TIME);
    enum FcSpriteFade fade=fc_sprite_fade(flags,duration);
    if (fade==FC_SPRITE_NO_FADE) return;
    g_eax=fc_sprite_scale(sprites_i16(owner+SPRITE_RED_RATE),ticks,8);
    if (fade==FC_SPRITE_DRAIN) {
        fc_frame_test8(flags>>8,FC_SPRITE_SHARED_FADE>>8);
        SPRITES_INVOKE(f,0x42e9f7,FC_ENTRY(fc_guest_spritefade),owner,g_eax);
    } else {
        g_ecx=fc_sprite_scale(sprites_i16(owner+SPRITE_BLUE_RATE),ticks,8);
        uint32_t green=sprites_i16(owner+SPRITE_GREEN_RATE)*ticks;
        g_edx=sprite_asr(green,8);
        player_shift(g_edx,(green>>7)&1);
        SPRITES_INVOKE(f,0x42ea1f,FC_ENTRY(fc_guest_spriteinterpolate),owner,g_eax,g_edx,g_ecx);
    }
}

static void sprite_attached(uint32_t owner,uint32_t f) {
    /* Both paths transform into the temporary vector, then rebuild the
       coordinates from the live owner and attachment after that call. */
    g_ebp=owner+SPRITE_OWNER_X;
    if (g_edi) {
        g_eax=f+20;
        g_ecx=g_edi+4;
        SPRITES_INVOKE(f,0x42ea69,FC_ENTRY(fc_guest_transform_many),g_ecx,g_ebp,g_eax,1);
        g_eax=sprites_word(g_edi+SPRITE_LINK_X);
        g_eax+=sprites_word(g_ebp);
        g_ebp=sprites_word(owner+SPRITE_OWNER_Y);
        MEM32(f+20)=g_eax;
        g_ecx=sprites_word(g_edi+SPRITE_LINK_Y)+g_ebp;
        MEM32(f+24)=g_ecx;
        g_edx=sprites_word(g_edi+SPRITE_LINK_Z);
        uint32_t z=sprites_word(owner+SPRITE_OWNER_Z);
        player_add(g_edx,z);
        g_edx+=z;
    } else {
        g_edx=f+20;
        player_add(g_eax,4);
        g_eax+=4;
        SPRITES_INVOKE(f,0x42eaaa,FC_ENTRY(fc_guest_transform_many),g_eax,g_ebp,g_edx,1);
        g_edi=sprites_word(owner+PC_FX_ATTACHMENT);
        uint32_t x=sprites_word(g_ebp);
        g_eax=sprites_word(g_edi+SPRITE_LINK_X)+x;
        g_ecx=sprites_word(owner+SPRITE_OWNER_Y);
        MEM32(f+20)=g_eax;
        g_ecx+=sprites_word(g_edi+SPRITE_LINK_Y);
        g_edx=sprites_word(owner+SPRITE_OWNER_Z);
        MEM32(f+24)=g_ecx;
        g_ebp=sprites_word(g_edi+SPRITE_LINK_Z);
        player_add(g_edx,g_ebp);
        g_edx+=g_ebp;
    }
    uint32_t pitch=sprites_i16(owner+SPRITE_PITCH);
    MEM32(f-4)=0;
    MEM32(f-8)=pitch;
    g_edi=sprites_i16(owner+SPRITE_YAW);
    MEM32(f-12)=g_edi;
    MEM32(f-16)=g_ebx;
    MEM32(f-20)=g_ebx;
    MEM32(f-24)=g_ecx;
    MEM32(f-28)=g_edx;
    MEM32(f-32)=g_eax;
    g_eax=sprites_word(owner+SPRITE_HANDLE);
    MEM32(f+28)=g_edx;
    MEM32(f-36)=g_eax;
    sprites_call(0x42eaee,FC_ENTRY(fc_guest_spriteinsert),f-40,9);
    g_ebp=MEM32(f+40);
}

static void sprite_relocate(uint32_t owner,uint32_t f) {
    g_ebx=fc_sprite_diameter((int16_t)sprites_half(owner+PC_FX_WIDTH))<<4;
    g_eax=sprites_word(owner+PC_FX_ATTACHMENT);
    g_edi=g_eax?sprites_word(g_eax+PC_FX_LINK_SOURCE):0;
    uint32_t attached=sprites_byte(owner+PC_FX_POLICY_HIGH);
    fc_frame_test8(attached,1);
    if (attached&1) {
        if (g_eax) {
            sprite_attached(owner,f);
            return;
        }
        player_test(0);
    }
    uint32_t pitch=sprites_i16(owner+SPRITE_PITCH);
    uint32_t yaw=sprites_i16(owner+SPRITE_YAW);
    uint32_t y=sprites_word(owner+SPRITE_OWNER_Y);
    MEM32(f-4)=0;
    MEM32(f-8)=pitch;
    g_ecx=sprites_word(owner+SPRITE_OWNER_Z);
    MEM32(f-12)=yaw;
    g_edx=sprites_word(owner+SPRITE_OWNER_X);
    MEM32(f-16)=g_ebx;
    MEM32(f-20)=g_ebx;
    MEM32(f-24)=y;
    g_eax=sprites_word(owner+SPRITE_HANDLE);
    MEM32(f-28)=g_ecx;
    MEM32(f-32)=g_edx;
    MEM32(f-36)=g_eax;
    sprites_call(0x42eb1a,FC_ENTRY(fc_guest_spriteinsert),f-40,9);
}

void fc_guest_spriteupdate(void) {
    uint32_t sp=g_esp,f=sp-32;
    MEM32(f+12)=g_ebp;
    g_ebp=MEM32(sp+8);
    MEM32(f+8)=g_esi;
    g_esi=MEM32(sp+4);
    g_ecx=g_ebp<<4;
    MEM32(f+16)=g_ecx;
    if (g_esi) {
        MEM32(f+4)=g_edi;
        MEM32(f)=g_ebx;
        do {
            if (!(sprites_byte(g_esi+PC_FX_FLAGS)&FC_FX_DEFER)) {
                g_eax=sprites_word(g_esi+SPRITE_HANDLE);
                if (g_eax) {
                    sprite_advance(g_esi,f);
                    sprite_relocate(g_esi,f);
                    g_ecx=MEM32(f+16);
                }
            }
            /* Insertion may have changed the owner list. */
            g_esi=sprites_word(g_esi+PC_FX_NEXT);
        } while (g_esi);
        g_ebx=MEM32(f);
        g_edi=MEM32(f+4);
    }
    g_esi=MEM32(f+8);
    g_ebp=MEM32(f+12);
    sprite_leave(sp,16);
}

void fc_guest_fragupdate(void) {
    uint32_t sp=g_esp,f=sp-12;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    if (g_esi) {
        MEM32(sp-8)=g_edi;
        g_edi=MEM32(sp+8);
        MEM32(f)=g_ebx;
        g_ebx=fc_frame_low8(g_ebx,8);
        do {
            if (!(sprites_byte(g_esi+15)&8)) {
                g_eax=fc_frame_low8(g_eax,sprites_byte(g_esi+0x7b));
                if (g_eax&8) {
                    fc_frame_test8(8,g_eax);
                    SPRITES_INVOKE(f,0x437cdf,FC_ENTRY(fc_guest_modelpiece),g_esi,g_edi);
                } else if (!(g_eax&0x10)) {
                    fc_frame_test8(g_eax,0x10);
                    SPRITES_INVOKE(f,0x437cec,FC_ENTRY(fc_guest_loosepiece),g_esi,g_edi);
                }
            }
            g_esi=sprites_word(g_esi);
        } while (g_esi);
        g_ebx=MEM32(f);
        g_edi=MEM32(sp-8);
    }
    player_test(0);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_fragcleanup(void) {
    uint32_t sp=g_esp,f=sp-4;
    MEM32(f)=g_esi;
    g_esi=MEM32(sp+4);
    while (g_esi) {
        g_eax=fc_frame_low8(g_eax,sprites_byte(g_esi+0x7b));
        if (g_eax&8) {
            fc_frame_test8(g_eax,8);
            SPRITES_INVOKE(f,0x437f61,FC_ENTRY(fc_guest_fragexpire),g_esi);
        } else if (!(g_eax&0x10)) {
            fc_frame_test8(g_eax,0x10);
            SPRITES_INVOKE(f,0x437f6d,FC_ENTRY(fc_guest_fragremove),g_esi);
        }
        g_esi=sprites_word(g_esi);
    }
    player_test(0);
    g_esi=MEM32(f);
    g_esp=sp+4;
}

static void sprite_whole_successor(uint32_t f,uint32_t source) {
    player_add(source,12);
    MEM32(f+8)=sprites_word(source+12);
    g_ecx=f+8;
    g_edx=sprites_word(source+16);
    MEM32(f-4)=g_ecx;
    MEM32(f+12)=g_edx;
    g_eax=sprites_word(source+20);
    MEM32(f+16)=g_eax;
    sprites_call(0x437fc1,FC_ENTRY(fc_guest_guidance),f-8,1);

    /* Bias the normalized velocity upward. Its vertical component supplies
       the upper lanes of the successor key passed through the old frame. */
    g_ecx=MEM32(f+12);
    if ((int32_t)g_ecx<0) {
        g_ecx=0u-g_ecx;
        MEM32(f+12)=g_ecx;
    }
    uint32_t channel=fc_frame_low8(g_edx,sprites_byte(g_esi+16))>>1;
    g_ecx=fc_frame_low8(g_ecx,sprites_byte(g_esi+0x64));
    MEM16(f+0x44)=(uint16_t)sprite_asr(g_eax,12);
    player_flags(FK_TEST,channel,1,0);
    g_eax=f+4;
    MEM32(f-4)=channel&1;
    g_edx=sprites_word(g_esi+0x1c);
    MEM32(f-8)=g_eax;
    MEM32(f-12)=g_ecx;
    MEM32(f-16)=0;
    MEM32(f-20)=g_edx;
    MEM8(f+0x4d)=2;
    sprites_call(0x437ffc,FC_ENTRY(fc_guest_effectbirth),f-24,5);
}

void fc_guest_fragexpire(void) {
    uint32_t sp=g_esp,f=sp-80;
    MEM32(f)=g_esi;
    g_esi=MEM32(sp+4);
    g_eax=sprites_word(g_esi+0x80);
    if ((int32_t)sprites_i16(g_eax+0x18)<0) {
        g_edx=fc_frame_low8(g_edx,sprites_byte(g_esi+15)|1);
        g_ecx=fc_frame_low8(g_ecx,sprites_byte(g_esi+0x64));
        sprites_store8(g_esi+15,g_edx);
        if ((uint8_t)g_ecx) sprite_whole_successor(f,g_eax);
    }
    g_esi=MEM32(f);
    sprite_leave(sp,76);
}

static void sprite_piece_successor(uint32_t f) {
    g_eax=sprites_word(SPRITE_FRAGMENT_COUNT)&3;
    if (g_eax<=1) return;
    g_eax=sprites_byte(g_edi+0x64);
    if (!g_eax) return;

    unsigned attached=sprites_byte(g_esi+0x28)&0x80;
    if (attached) g_esi=sprites_word(g_esi+0x4c);
    uint32_t center=g_esi+(attached?0x28:0x4c);
    MEM32(f+32)=sprites_word(center);
    MEM32(f+36)=sprites_word(center+4);
    uint32_t z=sprites_word(center+8);
    if (attached) MEM32(f+40)=z;
    uint32_t radius=sprites_i16(g_esi+(attached?0x3c:0x46));
    if (!attached) MEM32(f+40)=z;
    uint32_t channel=fc_frame_low8(z,sprites_byte(g_edi+16))>>1;
    MEM32(f-4)=0;
    MEM32(f+16)=radius<<4;
    player_flags(FK_TEST,channel,1,0);
    g_ecx=channel&1;
    g_edx=f+16;
    MEM32(f-8)=g_ecx;
    MEM32(f-12)=g_edx;
    MEM32(f-16)=g_eax;
    MEM32(f-20)=0;
    MEM8(f+0x59)=5;
    sprites_call(0x4380cc,FC_ENTRY(fc_guest_effectrequest),f-24,5);
}

void fc_guest_fragremove(void) {
    uint32_t sp=g_esp,f=sp-92;
    MEM32(f+12)=g_ebx;
    MEM32(f+8)=g_esi;
    MEM32(f+4)=g_edi;
    g_edi=MEM32(sp+4);
    g_ebx=0;
    g_esi=sprites_word(g_edi+0x84);
    if (g_esi) {
        MEM32(f)=g_ebp;
        do {
            uint32_t lifetime=sprites_i16(g_esi+0x44);
            g_ebp=sprites_word(g_esi+0x48);
            if ((int32_t)lifetime>=0) g_ebx=g_esi;
            else {
                uint32_t live=sprites_word(SPRITE_FRAGMENT_COUNT);
                MEM32(f-4)=g_esi;
                player_flags(FK_DEC,live,1,0);
                g_eax=live-1;
                MEM32(f-8)=g_ebx;
                MEM32(f-12)=g_edi;
                sprites_store(SPRITE_FRAGMENT_COUNT,g_eax);
                sprites_call(0x438047,FC_ENTRY(fc_guest_fragmentrecycle),f-16,3);
                if (!g_eax) sprites_store8(g_edi+15,sprites_byte(g_edi+15)|1);
                /* The pool return leaves its geometry readable until the
                   next allocation. Use the saved next link after dispatch. */
                sprite_piece_successor(f);
            }
            g_esi=g_ebp;
        } while (g_esi);
        g_ebp=MEM32(f);
    }
    g_edi=MEM32(f+4);
    g_esi=MEM32(f+8);
    g_ebx=MEM32(f+12);
    sprite_leave(sp,76);
}

static void sprite_fragment_material(uint32_t f,uint32_t part) {
    uint32_t points=f+0x5c;
    MEM32(points+32)=sprites_word(part+0x20);
    MEM32(points+36)=sprites_word(part+0x24);
    g_ecx=MEM32(f+0xb8);
    MEM32(f-4)=points;
    uint32_t offset=sprites_half(part+0x2a);
    uint32_t table=sprites_word(g_ecx+0x80);
    g_eax=table+offset;
    player_add(offset,table);
    /* Only the low bytes of the arity and style are replaced. */
    g_edx=fc_frame_low8(table,sprites_byte(part+0x29));
    MEM32(f-8)=g_eax;
    MEM32(f-12)=g_edx;
    MEM32(f-16)=g_edi;
#ifdef FC_DESKTOP_PLAYER
    uint32_t first=MEM32(FC_DRAW_CURSOR),owner=MEM32(f+0xb8);
    unsigned corners=(uint8_t)g_edi;
#endif
    sprites_call(0x438352,FC_ENTRY(fc_guest_fragmaterial),f-20,4);
#ifdef FC_DESKTOP_PLAYER
    if(MEM32(FC_DRAW_CURSOR)==first+FC_DRAW_PACKET_BYTES)
        fc_wide_fragment_depth(first,MEM32(owner+PC_FX_ATTACHMENT),points,corners);
#endif
}

static void sprite_fragment_project(uint32_t f,uint32_t part) {
    uint32_t rotation=f+0x2c,composite=f+0x84,points=f+0x5c;
    uint32_t dimensions=sprites_byte(part+0x28);
    g_ecx=rotation;
    g_edx=sprites_i16(part+0x2e);
    fc_frame_test8(dimensions,0x7f);
    MEM32(f-4)=g_ecx;
    MEM8(f+0x28)=(uint8_t)(dimensions&127);
    MEM32(f-8)=0;
    g_eax=sprites_i16(part+0x2c);
    MEM32(f-12)=g_edx;
    MEM32(f-16)=g_eax;
    sprites_call(0x438212,FC_ENTRY(fc_guest_worldbasis),f-20,4);

    uint32_t center=part+0x4c;
    if (sprites_byte(part+0x28)&0x80) center=sprites_word(center)+0x28;
    uint32_t x=sprites_word(center);
    MEM32(f+0x50)=x;
    uint32_t y=sprites_word(center+4);
    MEM32(f+0x54)=y;
    MEM32(f+0x58)=sprites_word(center+8);
    uint32_t camera=sprites_word(PC_VIEW);
    MEM32(f+0x24)=camera+PC_VIEW_MATRIX;
    sprites_copy(composite,camera+PC_VIEW_MATRIX,9,4);
    g_esi=camera+PC_VIEW_MATRIX+36;
    g_edi=composite+36;
    MEM32(f+0x18)=x-sprites_word(camera+PC_VIEW_EYE);
    y-=sprites_word(camera+PC_VIEW_EYE+4);
    uint32_t z=MEM32(f+0x58);
    MEM32(f+0x1c)=y;
    g_ebx=sprites_word(camera+PC_VIEW_EYE+8);
    g_eax=MEM32(f+0x24);
    player_sub(z,g_ebx);
    MEM32(f+0x20)=z-g_ebx;
    g_ecx=composite+36;
    g_edx=f+0x18;
    SPRITES_INVOKE(f,0x43828f,FC_ENTRY(fc_guest_transform_one),g_eax,g_edx,g_ecx);
    g_ecx=g_eax=composite;
    g_edx=rotation;
    SPRITES_INVOKE(f,0x4382ae,FC_ENTRY(fc_guest_transform_many),g_eax,g_edx,g_ecx,3);
    g_edi=MEM32(f+0x28);
    player_flags(FK_TEST,g_edi,255,0);
    g_esi=g_edi&255;
    g_ecx=points;
    g_edx=composite;
    SPRITES_INVOKE(f,0x4382d1,FC_ENTRY(fc_guest_model_local),g_edx,part,g_ecx,g_esi);
    g_eax=f+16;
    g_ecx=points;
    SPRITES_INVOKE(f,0x4382e4,FC_ENTRY(fc_guest_projectpoints),g_ecx,g_eax,g_esi);

    /* The first three flags and the last flag cover triangles and quads.
       These two overlapping stack reads are intentionally unaligned. */
    uint32_t second=sprites_stack_word(f+17);
    g_ecx=sprites_stack_word(f+18)&255;
    g_eax=MEM8(f+15+g_esi)|(second&255)|g_ecx;
    g_edx=MEM32(f+16)&255;
    g_eax|=g_edx;
    if (g_eax==0xc0) sprite_fragment_material(f,part);
}

static void sprite_fragment_owner(uint32_t f) {
    uint32_t flags=sprites_byte(g_esi+0x7b);
    if (flags&0x18) return;
    g_ebp=sprites_word(g_esi+0x84);
    fc_frame_test8(flags,0x18);
    SPRITES_INVOKE(f,0x43817d,FC_ENTRY(fc_guest_ribbonpose),g_esi);
    uint32_t eye=MEM32(f+0xbc),pose=g_eax;
    uint32_t x=sprites_word(pose+0x24);
    x-=sprites_word(eye);
    g_edi=sprites_word(eye+4);
    g_ebx=sprites_word(eye+8);
    MEM32(f+24)=x;
    g_edx=sprites_word(pose+0x28)-g_edi;
    g_ecx=f+24;
    MEM32(f+28)=g_edx;
    uint32_t z=sprites_word(pose+0x2c);
    player_sub(z,g_ebx);
    g_eax=z-g_ebx;
    MEM32(f-4)=g_ecx;
    MEM32(f+32)=g_eax;
    sprites_call(0x4381b4,FC_ENTRY(fc_guest_length),f-8,1);
    if ((int32_t)g_eax>=0x20000) return;
    g_ecx=sprites_word(g_esi+0x1c);
    if (g_ecx) {
        g_eax=fc_frame_low8(g_eax,sprites_byte(g_ecx+0x40));
        if (!(uint8_t)g_eax) g_edx=fc_frame_low8(g_edx,sprites_byte(g_ecx+0x41));
        if ((uint8_t)g_eax || (uint8_t)g_edx) {
            player_flags(FK_TEST,g_eax,255,0);
            g_eax&=255;
            g_edx=sprites_byte(g_ecx+0x41);
            SPRITES_INVOKE(f,0x4381e8,FC_ENTRY(fc_guest_uvpair),g_eax,g_edx);
        }
    }
    if (g_ebp) {
        do {
            sprite_fragment_project(f,g_ebp);
            g_ebp=sprites_word(g_ebp+0x48);
        } while (g_ebp);
        g_esi=MEM32(f+0xb8);
    }
    g_eax=sprites_word(g_esi+0x1c);
    if (g_eax) {
        g_ecx=fc_frame_low8(g_ecx,sprites_byte(g_eax+0x40));
        if (!(uint8_t)g_ecx) g_ecx=fc_frame_low8(g_ecx,sprites_byte(g_eax+0x41));
        if ((uint8_t)g_ecx) {
            fc_frame_test8(g_ecx,g_ecx);
            SPRITES_INVOKE(f,0x438385,FC_ENTRY(fc_guest_uvpair),0,0);
        }
    }
}

void fc_guest_fragdraw(void) {
    uint32_t sp=g_esp,f=sp-180;
    MEM32(f+12)=g_esi;
    g_esi=MEM32(sp+4);
    if (g_esi) {
        MEM32(f+8)=g_edi;
        MEM32(f+4)=g_ebp;
        MEM32(f)=g_ebx;
        do {
            g_esi=MEM32(sp+4);
            if (!(sprites_byte(g_esi+15)&8)) sprite_fragment_owner(f);
            g_esi=sprites_word(g_esi);
            MEM32(sp+4)=g_esi;
        } while (g_esi);
        g_ebx=MEM32(f);
        g_ebp=MEM32(f+4);
        g_edi=MEM32(f+8);
    }
    g_esi=MEM32(f+12);
    sprite_leave(sp,164);
}

void fc_guest_spritefront(void) {
    uint32_t sp=g_esp;
    FcModelCross cross=fc_model_cross(MEM32(sp+4),MEM32(sp+8),MEM32(sp+12));
    fc_frame_save_ebx_esi_edi(sp);
    g_edx=cross.second;
    g_ecx=cross.determinant;
    player_sub(cross.first,g_edx);
    g_eax=!cross.backface;
    g_esp=sp+4;
}

enum { SPRITE_VIEW_SIDE=5, SPRITE_VISIBILITY_BYTES=20 };

static uint32_t sprite_draw_clock(void) {
    return sprites_word(PC_SPRITE_CLOCK);
}

/* Read the cell head from the live grid for each nonempty view mask.
   Draw callbacks can relink the current node and replace the saved mask. */
static void sprite_visible_cell(uint32_t f) {
    uint32_t stride=sprites_word(PC_SPRITE_STRIDE);
    uint32_t grid=sprites_word(PC_SPRITE_GRID);
    g_edx=stride*g_ebx+g_edi+g_ebp;
    for (g_esi=sprites_word(grid+4*g_edx);g_esi;g_esi=sprites_word(g_esi+PC_SPRITE_NEXT)) {
        int32_t expiry=(int32_t)sprites_word(g_esi+PC_SPRITE_EXPIRY);
        if (!fc_sprite_live(expiry,sprite_draw_clock)) continue;
        g_eax=sprites_i16(g_esi+PC_SPRITE_MASK);
        if (!(g_eax&g_ecx)) continue;
        fc_frame_test32(g_ecx,g_eax);
        g_ecx=g_edi+g_ebp;
        SPRITES_INVOKE(f,0x4373a4,FC_ENTRY(fc_guest_spritedraw),g_esi,g_ecx,g_ebx);
        g_ecx=MEM32(f+24);
    }
    g_eax=MEM32(f+20);
}

void fc_guest_spritegrid(void) {
    uint32_t sp=g_esp,f=sp-16;
    g_eax=sprites_word(PC_SPRITE_GRID);
    if (!g_eax) {
        player_test(0);
        g_esp=sp+4;
        return;
    }
    g_eax=sprites_word(PC_SPRITE_LAST_GC)+FC_SPRITE_COLLECT_INTERVAL;
    g_ecx=sprite_draw_clock();
    MEM32(f+12)=g_edi;
    MEM32(f+8)=g_esi;
    MEM32(f+4)=g_ebp;
    MEM32(f)=g_ebx;
    if ((int32_t)g_ecx>(int32_t)g_eax) {
        player_sub(g_ecx,g_eax);
        sprites_call(0x437335,FC_ENTRY(fc_guest_spritecollect),f-4,0);
        g_ecx=sprite_draw_clock();
        sprites_store(PC_SPRITE_LAST_GC,g_ecx);
    }
    /* The three argument slots become cursor, visibility and row count. */
    g_eax=MEM32(sp+12);
    g_ebx=MEM32(sp+8);
    g_ebp=MEM32(sp+4);
    MEM32(sp+12)=SPRITE_VIEW_SIDE;
    do {
        for (g_edi=0;g_edi<SPRITE_VIEW_SIDE;++g_edi) {
            g_ecx=sprites_word(g_eax);
            g_eax+=SPRITE_VISIBILITY_BYTES;
            MEM32(sp+8)=g_ecx;
            MEM32(sp+4)=g_eax;
            if (g_ecx) sprite_visible_cell(f);
        }
        g_ecx=MEM32(sp+12)-1;
        ++g_ebx;
        MEM32(sp+12)=g_ecx;
    } while (g_ecx);
    player_flags(FK_DEC,1,1,0);
    g_ebx=MEM32(f);
    g_ebp=MEM32(f+4);
    g_esi=MEM32(f+8);
    g_edi=MEM32(f+12);
    g_esp=sp+4;
}

/* Cpyr registration publishes one count followed by animation groups.
   The frame has two extra bearing bytes compared with a Cdcs bitmap. */
enum {
    SPRITE_GROUP_HEADER=4, SPRITE_GROUP_BYTES=12,
    SPRITE_GROUP_COUNT=0, SPRITE_GROUP_SHIFT=1, SPRITE_GROUP_PALETTE=4, SPRITE_GROUP_FRAMES=8,
    SPRITE_FRAME_U=0, SPRITE_FRAME_V=1, SPRITE_FRAME_DX=2, SPRITE_FRAME_DY=3,
    SPRITE_FRAME_WIDTH=4, SPRITE_FRAME_HEIGHT=5, SPRITE_FRAME_BANK=6, SPRITE_FRAME_BYTES=8,
    SPRITE_PAGES=0x50e0d8
};

/* All draw continuations see four saved registers and 96 bytes of locals.
   The two five-point arrays occupy the last 80 bytes. The three incoming
   arguments become clip codes, a countdown and scratch for the packet. */
enum {
    SPRITE_SAVED_FRAME=16, SPRITE_SAVED_GROUP=20, SPRITE_COSINE=24, SPRITE_CENTER_Y=28,
    SPRITE_CROP_SCALE=SPRITE_CENTER_Y,
    SPRITE_PROJECTED=32, SPRITE_CORNERS=SPRITE_PROJECTED+PC_SPRITE_POINT_BYTES,
    SPRITE_SIZE=SPRITE_CORNERS,
    SPRITE_INPUT=SPRITE_PROJECTED+FC_SPRITE_POINT_COUNT*PC_SPRITE_POINT_BYTES,
    SPRITE_DRAW_FRAME=SPRITE_INPUT+FC_SPRITE_POINT_COUNT*PC_SPRITE_POINT_BYTES,
    SPRITE_DRAW_LOCALS=SPRITE_DRAW_FRAME-16,
    SPRITE_CLIP=SPRITE_DRAW_FRAME+4, SPRITE_COLUMN=SPRITE_DRAW_FRAME+8, SPRITE_ROW=SPRITE_DRAW_FRAME+12,
    SPRITE_U_SPAN=SPRITE_COLUMN, SPRITE_V=SPRITE_ROW, SPRITE_V_SPAN=SPRITE_SAVED_GROUP
};
_Static_assert(SPRITE_DRAW_FRAME==112,"sprite draw resume depth");

enum SpriteDrawStage {
    SPRITE_ROTATED_Y,SPRITE_UV,SPRITE_KIND,SPRITE_BANK,SPRITE_COLOR,SPRITE_END
};

/* The first resume writes X for vertex 2 before all four Y coordinates.
   Y uses the same winding as X with the opposite across-axis sign. */
static void sprite_rotated_y(uint32_t f) {
    uint32_t packet=g_esi,y=g_ecx,along=g_eax,across=g_edi;
    sprites_store16(fc_draw_x(packet,2),g_ebx);
    g_edx=y-along;
    sprites_store16(fc_draw_y(packet,0),g_edx-across);
    g_ebx=y-across+along;
    g_ecx=y+across+along;
    sprites_store16(fc_draw_y(packet,1),g_ebx);
    sprites_store16(fc_draw_y(packet,3),g_edx+across);
    g_edi=MEM32(f+SPRITE_SAVED_FRAME);
    sprites_store16(fc_draw_y(packet,2),g_ecx);
}

static int32_t sprite_key(uint32_t node) {
    return (int16_t)sprites_half(node+PC_SPRITE_KEY);
}

/* The template encodes group i as -1-i. Resolve the table separately
   for geometry and palette selection. The animation key may be reread
   after projection, rotation or writes to the packet. */
static uint32_t sprite_group(uint32_t key) {
    uint32_t index=~key;
    return sprites_word(PC_SPRITE_ANIMATIONS)+SPRITE_GROUP_HEADER+SPRITE_GROUP_BYTES*index;
}

static void sprite_uv(uint32_t f) {
    int32_t key=sprite_key(g_ebp);
    if (fc_sprite_animated(key)) {
        uint32_t v=sprites_byte(g_edi+SPRITE_FRAME_V);
        g_edx=sprites_byte(g_edi+SPRITE_FRAME_BANK);
        MEM32(f+SPRITE_V)=v;
        uint32_t width=sprites_byte(g_edi+SPRITE_FRAME_WIDTH);
        g_ebx=sprites_byte(g_edi+SPRITE_FRAME_U);
        MEM32(f+SPRITE_U_SPAN)=width-1;
        g_eax=sprites_byte(g_edi+SPRITE_FRAME_HEIGHT);
    } else {
        g_edi=sprites_word(PC_SPRITE_BITMAPS)+PC_SPRITE_BITMAP_HEADER+PC_SPRITE_BITMAP_BYTES*(uint32_t)key;
        g_ecx=key;
        g_ebx=sprites_byte(g_edi+PC_SPRITE_BITMAP_U);
        MEM32(f+SPRITE_V)=sprites_byte(g_edi+PC_SPRITE_BITMAP_V);
        uint32_t width=sprites_byte(g_edi+PC_SPRITE_BITMAP_WIDTH);
        g_edx=sprites_byte(g_edi+PC_SPRITE_BITMAP_BANK);
        MEM32(f+SPRITE_U_SPAN)=width-1;
        g_eax=sprites_byte(g_edi+PC_SPRITE_BITMAP_HEIGHT);
    }
}

static void sprite_packet_bank(void) {
    sprites_store8(g_esi+FC_DRAW_BLEND,g_eax);
    FcSpriteTexture texture=fc_sprite_texture(g_edx);
    if (texture.sheet) {
        /* Bitmap registration is mutable. Resolve each borrowed pointer
           again at its original read, including the format lookup. */
        uint32_t slot=fc_draw_sheet_slot(g_edx);
        uint32_t bitmap=sprites_word(slot);
        sprites_store(g_esi+FC_DRAW_PALETTE,sprites_word(bitmap+PC_SPRITE_SHEET_PALETTE)+FC_MODEL_RGB_PALETTE);
        bitmap=sprites_word(slot);
        sprites_store8(g_esi+FC_DRAW_FORMAT,(sprites_word(bitmap+PC_SPRITE_SHEET_FORMAT)>>16)&15);
        g_eax=sprites_word(slot);
        g_ecx=sprites_word(g_eax+PC_SPRITE_SHEET_PIXELS);
        sprites_store8(g_esi+FC_DRAW_SLOT,texture.slot);
        sprites_store(g_esi+FC_DRAW_PIXELS,g_ecx);
    } else {
        uint32_t page=sprites_word(SPRITE_PAGES+4*g_edx);
        sprites_store(g_esi+FC_DRAW_PIXELS,page);
        sprites_store8(g_esi+FC_DRAW_SLOT,texture.slot);
        uint32_t key=(uint32_t)sprite_key(g_ebp);
        g_ecx=SPRITE_GROUP_BYTES*key;
        uint32_t group=sprite_group(key);
        g_edx=group+SPRITE_GROUP_FRAMES;
        g_eax=sprites_word(group+SPRITE_GROUP_PALETTE);
        sprites_store8(g_esi+FC_DRAW_FORMAT,7);
        sprites_store(g_esi+FC_DRAW_PALETTE,g_eax);
    }
}

static void sprite_packet_color(uint32_t f) {
    uint32_t colour=fc_draw_colour(g_esi,0);
    sprites_store8(colour+1,sprites_byte(g_ebp+PC_SPRITE_RED));
    g_edx=fc_frame_low8(g_edx,sprites_byte(g_ebp+PC_SPRITE_GREEN));
    sprites_store8(colour+2,g_edx);
    uint32_t blue=sprites_byte(g_ebp+PC_SPRITE_BLUE);
    g_ecx=fc_frame_low8(g_ecx,MEM8(f+SPRITE_V));
    sprites_store8(colour+3,blue);

    /* Each span is inclusive. Zero width or height wraps in the low byte. */
    uint32_t end_u=g_ebx+MEM8(f+SPRITE_U_SPAN);
    sprites_store8(fc_draw_uv(g_esi,3),g_ebx);
    sprites_store8(fc_draw_uv(g_esi,0),g_ebx);
    sprites_store8(fc_draw_uv(g_esi,2),end_u);
    sprites_store8(fc_draw_uv(g_esi,1),end_u);
    g_eax=fc_frame_low8(g_eax,g_ecx+MEM8(f+SPRITE_V_SPAN));
    sprites_store8(fc_draw_uv(g_esi,1)+1,g_ecx);
    sprites_store8(fc_draw_uv(g_esi,0)+1,g_ecx);
    sprites_store8(fc_draw_uv(g_esi,3)+1,g_eax);
    sprites_store8(fc_draw_uv(g_esi,2)+1,g_eax);
}

static void sprite_finish_packet(uint32_t f,enum SpriteDrawStage stage) {
    /* All five resumptions start with the same live stack depth. The last
       four share both geometry paths, including partially written packets. */
    if (stage==SPRITE_ROTATED_Y) sprite_rotated_y(f);
    if (stage<=SPRITE_UV) sprite_uv(f);
    if (stage<=SPRITE_KIND) {
        MEM32(f+SPRITE_V_SPAN)=g_eax-1;
        uint32_t command=fc_sprite_packet_kind(sprites_byte(g_ebp+PC_SPRITE_FLAGS));
        g_ecx=command&8;
        sprites_store8(g_esi+FC_DRAW_COMMAND,command);
        g_eax=fc_sprite_blend(sprites_byte(g_ebp+PC_SPRITE_FLAGS));
    }
    if (stage<=SPRITE_BANK) sprite_packet_bank();
    if (stage<=SPRITE_COLOR) sprite_packet_color(f);
    fc_frame_return(f+16);
    sprite_leave(f+SPRITE_DRAW_FRAME,SPRITE_DRAW_LOCALS);
}

static void sprite_animated_frame(uint32_t f,int32_t key,int billboard) {
    /* Only the billboard path saves both addresses across projection.
       The oriented path samples its start time before looking up the group. */
    uint32_t start=0;
    if (!billboard) start=sprites_word(g_ebp+PC_SPRITE_STARTED);
    uint32_t group=sprite_group(key);
    uint32_t now=sprites_word(PC_SPRITE_CLOCK);
    if (billboard) start=sprites_word(g_ebp+PC_SPRITE_STARTED);
    int16_t interval=(int16_t)sprites_half(g_ebp+PC_SPRITE_INTERVAL);
    if (billboard) MEM32(f+SPRITE_SAVED_GROUP)=group;
    g_ecx=sprites_byte(group+SPRITE_GROUP_COUNT);
    g_edx=fc_sprite_frame_index(now-start,interval,(uint8_t)g_ecx);
    g_edi=sprites_word(group+SPRITE_GROUP_FRAMES)+SPRITE_FRAME_BYTES*g_edx;
    if (billboard) {
        g_ebx=group;
        MEM32(f+SPRITE_SAVED_FRAME)=g_edi;
        player_test(0);
    }
}

static void sprite_flat_box(uint32_t f) {
    /* Reload each span after writing the first edge. The unaligned
       reads at Y include the following halfword in the upper lane. */
    uint32_t center=f+SPRITE_PROJECTED,size=f+SPRITE_SIZE;
    uint32_t x=MEM32(center),width=MEM32(size);
    uint32_t left=x-width;
    sprites_store16(fc_draw_x(g_esi,3),left);
    sprites_store16(fc_draw_x(g_esi,0),left);
    width=MEM32(size);
    uint32_t right=width+MEM32(center);
    sprites_store16(fc_draw_x(g_esi,2),right);
    sprites_store16(fc_draw_x(g_esi,1),right);
    uint32_t y=sprites_stack_word(center+2);
    g_ecx=sprites_stack_word(size+2);
    sprites_store16(fc_draw_y(g_esi,1),y-g_ecx);
    sprites_store16(fc_draw_y(g_esi,0),y-g_ecx);
    g_edx=sprites_stack_word(center+2);
    g_eax=sprites_stack_word(size+2)+g_edx;
    sprites_store16(fc_draw_y(g_esi,3),g_eax);
    sprites_store16(fc_draw_y(g_esi,2),g_eax);
}

static void sprite_cropped_box(uint32_t f) {
    /* Both axes use projected width. Only the unrotated crop includes
       the bearings from the atlas. Read the exponent at each scaling. */
    uint32_t center=f+SPRITE_PROJECTED,half=f+SPRITE_COLUMN;
    uint32_t scale=(uint32_t)(int16_t)MEM16(f+SPRITE_SIZE);
    uint32_t shift=sprites_byte(g_ebx+SPRITE_GROUP_SHIFT);
    MEM32(half)=sprite_asr(scale,1);
    uint32_t dx=sprites_byte(g_edi+SPRITE_FRAME_DX);
    MEM32(f+SPRITE_CROP_SCALE)=scale;
    uint32_t left=(int16_t)MEM16(center)+fc_sprite_scale(dx,scale,shift)-MEM32(half);
    sprites_store16(fc_draw_x(g_esi,3),left);
    sprites_store16(fc_draw_x(g_esi,0),left);
    MEM32(f+SPRITE_ROW)=sprites_byte(g_edi+SPRITE_FRAME_WIDTH)*scale;
    shift=sprites_byte(g_ebx+SPRITE_GROUP_SHIFT);
    uint32_t right=left+sprite_asr(MEM32(f+SPRITE_ROW),shift);
    scale=MEM32(f+SPRITE_CROP_SCALE);
    sprites_store16(fc_draw_x(g_esi,2),right);
    sprites_store16(fc_draw_x(g_esi,1),right);

    shift=sprites_byte(g_ebx+SPRITE_GROUP_SHIFT);
    uint32_t dy=sprites_byte(g_edi+SPRITE_FRAME_DY);
    uint32_t top=(int16_t)MEM16(center+2)+fc_sprite_scale(dy,scale,shift)-MEM32(half);
    sprites_store16(fc_draw_y(g_esi,1),top);
    sprites_store16(fc_draw_y(g_esi,0),top);
    uint32_t height=sprites_byte(g_edi+SPRITE_FRAME_HEIGHT)*scale;
    MEM32(f+SPRITE_COLUMN)=height;
    g_ecx=fc_frame_low8(height,sprites_byte(g_ebx+SPRITE_GROUP_SHIFT));
    g_edx=sprite_asr(MEM32(f+SPRITE_COLUMN),g_ecx);
    g_eax=top+g_edx;
    sprites_store16(fc_draw_y(g_esi,3),g_eax);
    sprites_store16(fc_draw_y(g_esi,2),g_eax);
}

static void sprite_rotated_x(uint32_t f,uint32_t flags) {
    uint32_t center_x=f+SPRITE_ROW,scratch=f+SPRITE_COLUMN;
    MEM32(f+SPRITE_CENTER_Y)=(uint32_t)(int16_t)MEM16(f+SPRITE_PROJECTED+2);
    MEM32(center_x)=(uint32_t)(int16_t)MEM16(f+SPRITE_PROJECTED);
    g_eax=sprites_i16(g_ebp+PC_SPRITE_ANGLE);
    g_ecx=f+SPRITE_COSINE;
    g_edx=scratch;
    fc_frame_test8(flags,FC_SPRITE_ROTATED);
    SPRITES_INVOKE(f,0x43752a,FC_ENTRY(fc_guest_sincos),g_eax,g_edx,g_ecx);
    uint32_t sine=sprite_asr(MEM32(scratch),4);
    uint32_t cosine=sprite_asr(MEM32(f+SPRITE_COSINE),4);
    int32_t key=sprite_key(g_ebp);
    MEM32(scratch)=sine;
    int16_t scale=(int16_t)MEM16(f+SPRITE_SIZE);
    uint32_t width,height;
    if (fc_sprite_animated(key)) {
        uint8_t shift=(uint8_t)sprites_byte(MEM32(f+SPRITE_SAVED_GROUP)+SPRITE_GROUP_SHIFT);
        uint8_t w=(uint8_t)sprites_byte(g_edi+SPRITE_FRAME_WIDTH);
        uint8_t h=(uint8_t)sprites_byte(g_edi+SPRITE_FRAME_HEIGHT);
        width=fc_sprite_frame_radius(scale,w,shift);
        height=fc_sprite_frame_radius((int16_t)MEM16(f+SPRITE_SIZE),h,shift);
    } else {
        width=(uint32_t)scale;
        height=(uint32_t)(int16_t)MEM16(f+SPRITE_SIZE+2);
    }
    /* Walk 0,3 on the left and 1,2 on the right. The left edge replaces
       the sine in scratch. The continuation takes the final X in EBX. */
    FcSpriteAxes axes=fc_sprite_axes(width,height,sine,cosine);
    uint32_t left=MEM32(center_x)-axes.along_x;
    MEM32(scratch)=left;
    sprites_store16(fc_draw_x(g_esi,0),left+axes.across_x);
    sprites_store16(fc_draw_x(g_esi,3),MEM32(scratch)-axes.across_x);
    sprites_store16(fc_draw_x(g_esi,1),MEM32(center_x)+axes.across_x+axes.along_x);
    g_ebx=MEM32(center_x)-axes.across_x+axes.along_x;
    g_eax=axes.along_y;
    g_edi=axes.across_y;
    g_ecx=MEM32(f+SPRITE_CENTER_Y);
}

static enum SpriteDrawStage sprite_billboard(uint32_t f,uint32_t camera) {
    uint32_t x=sprites_half(g_ebp+PC_SPRITE_X);
    MEM32(f-4)=1;
    g_eax=camera+PC_VIEW_MATRIX;
    MEM16(f+SPRITE_INPUT)=(uint16_t)(x+g_esi);
    MEM16(f+SPRITE_INPUT+2)=(uint16_t)(sprites_half(g_ebp+PC_SPRITE_Y)+g_edi);
    uint32_t z=sprites_half(g_ebp+PC_SPRITE_Z),dz=g_edx;
    MEM16(f+SPRITE_INPUT+4)=(uint16_t)(z+dz);
    player_flags(FK_NARROW(FK_ADD,16),z<<16,dz<<16,(z<<16)+(dz<<16)<(z<<16));
    g_edx=f+SPRITE_PROJECTED;
    g_ecx=f+SPRITE_INPUT;
    MEM32(f-8)=g_edx;
    MEM32(f-12)=g_ecx;
    MEM32(f-16)=g_eax;
    sprites_call(0x437455,FC_ENTRY(fc_guest_model_vector),f-20,4);
    g_edx=sprites_word(g_ebp+PC_SPRITE_BOUND);
    g_eax=f+SPRITE_PROJECTED;
    SPRITES_INVOKE(f,0x437466,FC_ENTRY(fc_guest_clipradius),g_eax,g_edx);
    if ((uint8_t)g_eax!=2) return SPRITE_END;

    int32_t key=sprite_key(g_ebp);
    if (fc_sprite_animated(key)) sprite_animated_frame(f,key,1);
    else {
        fc_frame_test_value16(key);
        /* With a static material the two frame pointers are scratch
           residue until the UV stage replaces them. */
        g_edi=MEM32(f+SPRITE_SAVED_FRAME);
        g_ebx=MEM32(f+SPRITE_SAVED_GROUP);
    }
    g_ecx=fc_frame_low16(g_ecx,sprites_half(g_ebp+PC_SPRITE_WIDTH));
    g_edx=fc_frame_low16(g_edx,sprites_half(g_ebp+PC_SPRITE_HEIGHT));
    g_eax=f+SPRITE_PROJECTED;
    MEM16(f+SPRITE_SIZE)=(uint16_t)g_ecx;
    MEM32(f-4)=g_eax;
    MEM16(f+SPRITE_SIZE+2)=(uint16_t)g_edx;
    sprites_call(0x4374da,FC_ENTRY(fc_guest_projectquad),f-8,1);

    g_esi=sprites_word(FC_DRAW_CURSOR);
    uint32_t depth=(uint32_t)(int16_t)MEM16(f+SPRITE_PROJECTED+4);
    sprites_store(FC_DRAW_CURSOR,g_esi+FC_DRAW_PACKET_BYTES);
    sprites_store(g_esi,depth-FC_MODEL_DEPTH_BIAS);
    uint32_t flags=sprites_byte(g_ebp+PC_SPRITE_FLAGS);
    if (flags&FC_SPRITE_ROTATED) {
        sprite_rotated_x(f,flags);
        return SPRITE_ROTATED_Y;
    }
    if (fc_sprite_animated(sprite_key(g_ebp))) sprite_cropped_box(f);
    else sprite_flat_box(f);
    return SPRITE_UV;
}

static int sprite_project_oriented(uint32_t f) {
    /* The transform input is written through a moving pointer, including
       its center sample. These stack writes also belong to the field trace. */
    MEM32(f+SPRITE_COLUMN)=FC_SPRITE_POINT_COUNT;
    for (unsigned i=0;i<FC_SPRITE_POINT_COUNT;i++) {
        uint32_t src=g_ebp+PC_SPRITE_POINTS+i*PC_SPRITE_POINT_BYTES;
        uint32_t dst=f+SPRITE_INPUT+i*PC_SPRITE_POINT_BYTES;
        sprites_store16(dst,sprites_half(src)+g_esi);
        sprites_store16(dst+2,sprites_half(src+2)+g_edi);
        sprites_store16(dst+4,sprites_half(src+4)+g_edx);
        g_ebx=MEM32(f+SPRITE_COLUMN)-1;
        MEM32(f+SPRITE_COLUMN)=g_ebx;
    }
    g_eax=sprites_word(PC_VIEW);
    g_ecx=f+SPRITE_PROJECTED;
    g_edx=f+SPRITE_INPUT;
    player_add(g_eax,PC_VIEW_MATRIX);
    g_eax+=PC_VIEW_MATRIX;
    SPRITES_INVOKE(f,0x437772,FC_ENTRY(fc_guest_model_vector),g_eax,g_edx,g_ecx,FC_SPRITE_POINT_COUNT);
    g_ecx=sprites_word(g_ebp+PC_SPRITE_BOUND);
    g_edx=f+SPRITE_PROJECTED;
    SPRITES_INVOKE(f,0x437783,FC_ENTRY(fc_guest_clipcenter),g_edx,g_ecx);
    if ((uint8_t)g_eax!=2) return 0;

    /* Four clip bytes occupy the sprite argument after projection.
       Require their exact union even for a two-sided sprite. */
    fc_frame_cmp8(g_eax,2);
    g_eax=f+SPRITE_CLIP;
    g_ecx=f+SPRITE_CORNERS;
    SPRITES_INVOKE(f,0x43779f,FC_ENTRY(fc_guest_projectpoints),g_ecx,g_eax,4);
    uint32_t clip=MEM32(f+SPRITE_CLIP);
    g_ebx=fc_frame_low8(g_ebx,MEM8(f+SPRITE_CLIP+2));
    g_edx=fc_frame_low8(g_edx,MEM8(f+SPRITE_CLIP+3));
    g_eax=fc_frame_low8(clip,fc_sprite_clip_union(clip));
    if (!fc_model_visible(FC_MODEL_QUAD,(uint8_t)g_eax)) return 0;
    uint32_t flags=sprites_byte(g_ebp+PC_SPRITE_FLAGS);
    if (flags&FC_SPRITE_TWO_SIDED) return 1;
    fc_frame_test8(flags,FC_SPRITE_TWO_SIDED);
    g_edx=MEM32(f+SPRITE_CORNERS+2*PC_SPRITE_POINT_BYTES);
    g_eax=MEM32(f+SPRITE_CORNERS+PC_SPRITE_POINT_BYTES);
    g_ecx=MEM32(f+SPRITE_CORNERS);
    SPRITES_INVOKE(f,0x4377e7,FC_ENTRY(fc_guest_spritefront),g_ecx,g_eax,g_edx);
    return g_eax!=0;
}

static enum SpriteDrawStage sprite_draw_oriented(uint32_t f) {
    if (!sprite_project_oriented(f)) return SPRITE_END;
    int32_t key=sprite_key(g_ebp);
    if (fc_sprite_animated(key)) sprite_animated_frame(f,key,0);
    else g_edi=MEM32(f+SPRITE_SAVED_FRAME);

    /* Depth uses the center and first three corners. XY uses all four
       corners. The original cursor advances once, before populating them. */
    uint32_t corners=f+SPRITE_CORNERS;
    g_esi=sprites_word(FC_DRAW_CURSOR);
    int16_t center=(int16_t)MEM16(f+SPRITE_PROJECTED+4);
    int16_t first=(int16_t)MEM16(corners+4);
    sprites_store(FC_DRAW_CURSOR,g_esi+FC_DRAW_PACKET_BYTES);
    int16_t second=(int16_t)MEM16(corners+PC_SPRITE_POINT_BYTES+4);
    int16_t third=(int16_t)MEM16(corners+2*PC_SPRITE_POINT_BYTES+4);
    uint32_t depth=fc_model_quad_depth(center,first,second,third);
    sprites_store(g_esi,depth-FC_MODEL_DEPTH_BIAS);
    sprites_store(fc_draw_x(g_esi,0),MEM32(corners));
    g_ecx=MEM32(corners+PC_SPRITE_POINT_BYTES);
    sprites_store(fc_draw_x(g_esi,1),g_ecx);
    g_edx=MEM32(corners+2*PC_SPRITE_POINT_BYTES);
    sprites_store(fc_draw_x(g_esi,2),g_edx);
    g_eax=MEM32(corners+3*PC_SPRITE_POINT_BYTES);
    sprites_store(fc_draw_x(g_esi,3),g_eax);
    return SPRITE_UV;
}

void fc_guest_spritedraw(void) {
    uint32_t sp=g_esp,f=sp-SPRITE_DRAW_FRAME;
    uint32_t camera=sprites_word(PC_VIEW);
    uint32_t column=MEM32(f+SPRITE_COLUMN);
    MEM32(f+12)=g_ebx;
    uint32_t cz=sprites_word(camera+8);
    MEM32(f+8)=g_ebp;
    g_ebp=MEM32(sp+4);
    MEM32(f+4)=g_esi;
    uint32_t row=MEM32(f+SPRITE_ROW);
    MEM32(f)=g_edi;
    uint32_t cx=sprites_word(camera);
    uint32_t cy=sprites_word(camera+4);
    FcSpriteOrigin origin=fc_sprite_origin(row,column,cx,cy,cz);
    g_esi=origin.x;
    g_edi=origin.y;
    g_edx=origin.z;
    uint32_t flags=sprites_byte(g_ebp+PC_SPRITE_FLAGS);
    enum SpriteDrawStage stage=(flags&FC_SPRITE_BILLBOARD)?
        sprite_billboard(f,camera):sprite_draw_oriented(f);
#ifdef FC_DESKTOP_PLAYER
    /* A projected billboard has reserved its packet at this point.
       Finish overwrites the argument slots and restores the registers. */
    if(stage!=SPRITE_END && (flags&FC_SPRITE_BILLBOARD) && fc_sprite_blend(flags)==2)
        fc_light_sprite(g_ebp,row,column);
#endif
    sprite_finish_packet(f,stage);
}

void fc_guest_resume_spritedraw_0(void) { sprite_finish_packet(g_esp,SPRITE_ROTATED_Y); }
void fc_guest_resume_spritedraw_1(void) { sprite_finish_packet(g_esp,SPRITE_UV); }
void fc_guest_resume_spritedraw_2(void) { sprite_finish_packet(g_esp,SPRITE_KIND); }
void fc_guest_resume_spritedraw_3(void) { sprite_finish_packet(g_esp,SPRITE_BANK); }
void fc_guest_resume_spritedraw_4(void) { sprite_finish_packet(g_esp,SPRITE_COLOR); }

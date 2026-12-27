#include "sprites.h"
#include "native_sprite_draw.h"
#include "native_effectsvc.h"
#include "effect_pose.h"
#include "effect_callbacks.h"
#include "rewrite_effect_layout.h"
#include "rewrite_sprite_layout.h"
#include "rendering/models/native_packed.h"
#include "math/native_rng.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "resources/game_pool.h"

enum { SPRITE_OWNERS=0x4a13e0 };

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

static uint32_t half(uint32_t key) { return (int16_t)fc_get_u16(key); }

static void color_rates(uint32_t owner) {
    int16_t duration=fc_get_u16(owner+SPRITE_FADE_TIME);
    int shared=fc_get_u16(owner+SPRITE_OWNER_FLAGS)&FC_SPRITE_SHARED_FADE;
    uint32_t intensity=0;
    for (unsigned i=0;i<3;i++) intensity+=fc_get_u8(owner+SPRITE_START_RGB+i);
    for (unsigned i=0;i<3;i++) {
        uint32_t rate=0;
        if (duration>=FC_SPRITE_MIN_FADE) {
            uint32_t change=shared?intensity:(uint32_t)fc_get_u8(owner+SPRITE_TARGET_RGB+i)-
                                             fc_get_u8(owner+SPRITE_START_RGB+i);
            rate=fc_sprite_color_rate(change,duration).rate;
        }
        fc_set_u16(owner+SPRITE_RED_RATE+2*i,rate);
    }
}

uint32_t fc_create_sprite_effect(uint32_t source) {
    if ((int32_t)fc_get_u32(SPRITE_OWNERS)>FC_SPRITE_LAST_ADMITTED_COUNT) return 0;
    uint32_t owner=fc_pool_alloc(SPRITE_OWNER_BYTES,1);
    if (!owner) return 0;
    fc_init_effect(owner,source);
    fc_set_u8(owner+SPRITE_OWNER_TYPE,fc_get_u8(source+SPRITE_DEF_TYPE));
    fc_set_u16(owner+PC_FX_WIDTH,fc_get_u16(source+SPRITE_DEF_RADIUS));

    /* The launch vector uses separate angles from those of the image. */
    uint32_t basis[9];
    fc_rotate_axes(basis,FC_WORLD_ROTATION,half(source+SPRITE_DEF_DIRECTION_YAW),
                   0u-half(source+SPRITE_DEF_DIRECTION_PITCH),0,pc_quarter_wave());
    for (unsigned i=0;i<3;i++) {
        uint32_t direction=fc_asr32(basis[6+i],4),speed=half(source+SPRITE_DEF_SPEED);
        fc_set_u16(owner+SPRITE_VX+2*i,fc_sprite_scale(direction,speed,12));
    }
    fc_set_u16(owner+SPRITE_ACCELERATION,fc_get_u16(source+SPRITE_DEF_ACCELERATION));
    fc_set_u16(owner+SPRITE_GROWTH,fc_get_u16(source+SPRITE_DEF_GROWTH));
    fc_set_u16(owner+SPRITE_OWNER_FLAGS,fc_get_u16(source+SPRITE_DEF_FLAGS));
    fc_set_u32(owner+PC_FX_METHOD,FC_FX_SPRITE);
    for (unsigned i=0;i<4;i++) fc_set_u16(owner+SPRITE_YAW+2*i,fc_get_u16(source+SPRITE_DEF_ANGLES+2*i));
    fc_set_u16(owner+SPRITE_INTERVAL,fc_sprite_interval(half(source+SPRITE_DEF_RATE)));
    fc_set_u32(owner+SPRITE_HANDLE,0);
    for (unsigned i=0;i<3;i++) {
        fc_set_u8(owner+SPRITE_START_RGB+i,fc_get_u8(source+SPRITE_DEF_RGB+i));
        fc_set_u8(owner+SPRITE_TARGET_RGB+i,fc_get_u8(source+SPRITE_DEF_TARGET+i));
    }
    fc_set_u16(owner+SPRITE_FADE_TIME,fc_get_u16(source+SPRITE_DEF_FADE));
    int moving=fc_get_u16(source+SPRITE_DEF_SPEED) || fc_get_u16(source+SPRITE_DEF_ACCELERATION);
    fc_set_u8(owner+SPRITE_OWNER_MOVING,moving);
    fc_set_u16(owner+8,0);
    fc_set_u16(owner+10,1);
    fc_set_u32(SPRITE_OWNERS,fc_get_u32(SPRITE_OWNERS)+1);
    color_rates(owner);
    return owner;
}

static int start(uint32_t owner) {
    uint32_t parent=fc_get_u32(owner+PC_FX_ATTACHMENT);
    uint32_t source=parent?fc_get_u32(parent+PC_FX_LINK_SOURCE):0;
    unsigned policy=fc_get_u16(owner+PC_FX_POLICY);
    uint32_t transform=fc_effect_anchor(source,policy,1,parent,owner+PC_FX_POSE);
    if (fc_get_u8(owner+PC_FX_POLICY)&4) {
        void *velocity=fc_game_pointer(owner+SPRITE_VX);
        fc_model_batch(FC_MODEL_VECTOR,fc_game_pointer(transform),velocity,velocity,1);
    }
    for (unsigned i=0;i<2;i++) {
        uint32_t field=owner+SPRITE_YAW+2*i;
        if ((int16_t)fc_get_u16(field)>=0) continue;
        uint32_t draw=fc_random_secondary();
        fc_set_u16(field,fc_sprite_random_angle(draw,half(field)));
    }
    uint32_t diameter=fc_sprite_diameter(half(owner+PC_FX_WIDTH));
    FcSpriteTemplate request={
        .width=diameter,.height=diameter,.floor=-1,
        .flags=fc_get_u8(owner+SPRITE_OWNER_FLAGS)|FC_SPRITE_PROTECTED,
        .yaw=half(owner+SPRITE_YAW),.pitch=half(owner+SPRITE_PITCH),
        .interval=half(owner+SPRITE_INTERVAL),
        .red=fc_get_u8(owner+SPRITE_START_RGB),.green=fc_get_u8(owner+SPRITE_START_RGB+1),
        .blue=fc_get_u8(owner+SPRITE_START_RGB+2)
    };
    for (unsigned i=0;i<3;i++) request.position[i]=fc_get_u32(transform+36+4*i);
    request.elevation=fc_asr32(request.position[1],4);
    int8_t type=fc_get_u8(owner+SPRITE_OWNER_TYPE);
    FcSpriteSpawn sprite=fc_spawn_sprite(type,request);
    fc_set_u32(owner+SPRITE_HANDLE,sprite.node);
    if (!sprite.node) {
        fc_set_u8(owner+PC_FX_FLAGS,fc_get_u8(owner+PC_FX_FLAGS)|FC_FX_REMOVE);
        return 0;
    }
    if (!fc_get_u16(owner+SPRITE_OWNER_DURATION)) {
        fc_set_u16(owner+PC_FX_FINAL_TIMER,sprite.duration);
        fc_set_u16(owner+SPRITE_OWNER_DURATION,sprite.duration);
    }
    for (unsigned i=0;i<3;i++) {
        uint32_t node=fc_get_u32(owner+SPRITE_HANDLE);
        fc_set_u8(node+PC_SPRITE_RED+i,fc_get_u8(owner+SPRITE_START_RGB+i));
    }
    return 1;
}

uint32_t fc_sprite_effect(FcEffectMessage message) {
    uint32_t owner=message.owner;
    fc_prepare_effect(message);
    switch (message.method) {
    case FC_FX_METHOD_START: return start(owner);
    case 1: return 0;
    case FC_FX_METHOD_RELEASE: {
        fc_set_u32(SPRITE_OWNERS,fc_get_u32(SPRITE_OWNERS)-1);
        uint32_t handle=fc_get_u32(owner+SPRITE_HANDLE);
        if (handle) {
            fc_remove_sprite(handle);
            fc_set_u32(owner+SPRITE_HANDLE,0);
        }
        fc_pool_free(owner);
        return 0;
    }
    default: return fc_common_effect_method(message);
    }
}

static void motion(uint32_t owner,uint32_t elapsed) {
    uint32_t acceleration=half(owner+SPRITE_ACCELERATION);
    if (acceleration)
        fc_set_u16(owner+SPRITE_VY,fc_get_u16(owner+SPRITE_VY)+fc_sprite_scale(elapsed,acceleration,12));
    if (fc_get_u8(owner+SPRITE_OWNER_MOVING)&1) {
        for (unsigned i=0;i<3;i++) {
            uint32_t velocity=half(owner+SPRITE_VX+2*i),position=owner+SPRITE_OWNER_X+4*i;
            fc_set_u32(position,fc_get_u32(position)+fc_sprite_scale(velocity,elapsed,8));
        }
    }
    uint32_t growth=half(owner+SPRITE_GROWTH);
    if (growth) fc_set_u16(owner+PC_FX_WIDTH,fc_get_u16(owner+PC_FX_WIDTH)+fc_sprite_scale(elapsed,growth,12));
}

static void fade_color(uint32_t owner,uint32_t node,uint32_t ticks,uint16_t flags) {
    int16_t duration=fc_get_u16(owner+SPRITE_FADE_TIME);
    enum FcSpriteFade fade=fc_sprite_fade(flags,duration);
    if (fade==FC_SPRITE_DRAIN) {
        /* Red gates the shared fade. Consume blue, green and red in order. */
        if (!fc_get_u8(node+PC_SPRITE_RED)) return;
        uint32_t delta=fc_sprite_scale(half(owner+SPRITE_RED_RATE),ticks,8);
        for (unsigned i=3;i;i--) {
            uint32_t key=node+PC_SPRITE_RED+i-1,value=fc_get_u8(key);
            if (!value) continue;
            if ((int32_t)delta<=(int32_t)value) {
                fc_set_u8(key,value-delta);
                break;
            }
            delta-=value;
            fc_set_u8(key,0);
        }
    } else if (fade==FC_SPRITE_INTERPOLATE) {
        for (unsigned i=0;i<3;i++) {
            uint32_t delta=fc_sprite_scale(half(owner+SPRITE_RED_RATE+2*i),ticks,8);
            if (!delta) continue;
            uint32_t key=node+PC_SPRITE_RED+i;
            FcSpriteColor color=fc_sprite_color_step(fc_get_u8(key),fc_get_u8(owner+SPRITE_TARGET_RGB+i),delta);
            fc_set_u8(key,color.value);
        }
    }
}

void fc_update_sprites(uint32_t owner,uint32_t ticks) {
    for (;owner;owner=fc_get_u32(owner+PC_FX_NEXT)) {
        if (fc_get_u8(owner+PC_FX_FLAGS)&FC_FX_DEFER) continue;
        uint32_t node=fc_get_u32(owner+SPRITE_HANDLE);
        if (!node) continue;
        motion(owner,ticks<<4);
        uint16_t flags=fc_get_u16(owner+SPRITE_OWNER_FLAGS);
        for (unsigned i=0;i<2;i++) {
            uint32_t rate=half(owner+SPRITE_YAW_RATE+2*i);
            if ((flags&FC_SPRITE_BILLBOARD) && (i || !rate)) continue;
            uint32_t key=owner+SPRITE_YAW+2*i;
            fc_set_u16(key,fc_get_u16(key)+fc_sprite_scale(rate,ticks,8));
        }
        fade_color(owner,node,ticks,flags);

        /* The attachment contributes its translation to the owner's
           current displacement. Rotation was applied at launch. */
        uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT),origin[3];
        uint32_t source=link?fc_get_u32(link+PC_FX_LINK_SOURCE):0;
        int attached=link && (fc_get_u8(owner+PC_FX_POLICY_HIGH)&1);
        for (unsigned i=0;i<3;i++) {
            origin[i]=fc_get_u32(owner+SPRITE_OWNER_X+4*i);
            if (attached) origin[i]+=fc_get_u32((source?source:link)+SPRITE_LINK_X+4*i);
        }
        uint32_t size=fc_sprite_diameter(half(owner+PC_FX_WIDTH))<<4;
        fc_place_sprite(node,origin,size,size,half(owner+SPRITE_YAW),half(owner+SPRITE_PITCH),0);
    }
}

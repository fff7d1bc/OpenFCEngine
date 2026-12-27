/* Each constructor owns its allocation and authored timing. Registration
   and attachment are done only after the requested generator succeeds. */
#include "effect_create.h"
#include "effect_pose.h"
#include "effect_callbacks.h"
#include "native_ribbon.h"
#include "rewrite_ribbon_layout.h"
#include "record_pool.h"
#include "particles.h"
#include "ring.h"
#include "sprites.h"
#include "math/native_rng.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "resources/game_pool.h"

static uint32_t ribbon_angle(uint32_t field) {
    int value=(int16_t)fc_get_u16(field);
    return value<0?fc_random_primary()%(unsigned)-value:(unsigned)value;
}

static uint32_t create_ribbon(uint32_t definition) {
    uint32_t owner=fc_pool_alloc(PC_RIBBON_BYTES,1);
    if (!owner) return 0;
    if (!fc_create_record_pool(owner+PC_RIBBON_POOL,PC_LEAF_BYTES,PC_RIBBON_LEAVES)) {
        fc_pool_free(owner);
        return 0;
    }
    fc_init_effect(owner,definition);
    fc_set_u32(owner+PC_FX_METHOD,FC_FX_RIBBON);
    fc_set_u8(owner+PC_RIBBON_TEXTURE,fc_get_u8(definition+PC_RIBBON_DEF_TEXTURE));
    fc_set_u16(owner+PC_FX_WIDTH,fc_get_u16(definition+PC_RIBBON_DEF_WIDTH));
    int16_t spacing=(int16_t)fc_get_u16(definition+PC_RIBBON_DEF_SPACING);
    int16_t jitter=(int16_t)fc_get_u16(definition+PC_RIBBON_DEF_JITTER);
    int16_t acceleration=(int16_t)fc_get_u16(definition+PC_RIBBON_DEF_ACCELERATION);
    fc_set_u16(owner+PC_RIBBON_SPACING,spacing);
    fc_set_u16(owner+PC_RIBBON_JITTER,jitter);
    fc_set_u16(owner+PC_RIBBON_ACCELERATION,acceleration);
    fc_set_u16(owner+PC_RIBBON_DRAG,fc_get_u16(definition+PC_RIBBON_DEF_DRAG));
    uint32_t yaw=ribbon_angle(definition+PC_RIBBON_DEF_YAW);
    uint32_t pitch=ribbon_angle(definition+PC_RIBBON_DEF_PITCH);
    uint32_t basis[9];
    fc_rotate_axes(basis,FC_WORLD_ROTATION,yaw,0u-pitch,0,pc_quarter_wave());
    int16_t speed=(int16_t)fc_get_u16(definition+PC_RIBBON_DEF_SPEED);
    for (unsigned i=0;i<3;i++)
        fc_set_u16(owner+PC_RIBBON_FLOW+2*i,fc_ribbon_axis(basis[6+i],speed));

    /* Colors arrive by stage and are stored by channel. The last stage
       fades to black. Width uses the short sum, travel uses all 32 bits. */
    uint32_t duration=0;
    for (unsigned stage=0;stage<FC_RIBBON_STAGES;stage++) {
        int16_t time=(int16_t)fc_get_u16(definition+PC_RIBBON_DEF_TIMES+2*stage);
        duration+=time;
        for (unsigned channel=0;channel<3;channel++) {
            uint32_t src=definition+PC_RIBBON_DEF_RGB+3*stage+channel;
            uint8_t from=fc_get_u8(src),to=stage==FC_RIBBON_LAST_STAGE?0:fc_get_u8(src+3);
            fc_set_u8(pc_ribbon_color(owner,stage,channel),from);
            fc_set_u16(pc_ribbon_rate(owner,stage,channel),fc_ribbon_fade(from,to,time).rate);
        }
    }
    int16_t growth=(int16_t)fc_get_u16(definition+PC_RIBBON_DEF_GROWTH);
    fc_set_u16(owner+PC_RIBBON_WIDTH_RATE,fc_ribbon_width(growth,(int16_t)duration));
    uint16_t flags=fc_ribbon_motion_flags(fc_get_u16(definition+PC_RIBBON_DEF_FLAGS),
                                          speed,jitter,acceleration);
    if (fc_ribbon_travel(duration,speed,spacing).swept) flags|=FC_RIBBON_SWEPT;
    fc_set_u16(owner+PC_RIBBON_FLAGS,flags);
    fc_set_u16(owner+10,10);
    fc_set_u16(owner+8,0);
    return owner;
}

static uint32_t create_pieces(uint32_t definition) {
    uint32_t owner=fc_pool_alloc(136,1);
    if (!owner) return 0;
    fc_init_effect(owner,definition);
    for (unsigned i=0;i<8;i+=2) fc_set_u16(owner+102+i,fc_get_u16(definition+56+i));
    uint32_t basis[9];
    uint32_t yaw=(int16_t)fc_get_u16(definition+64);
    uint32_t pitch=(int16_t)fc_get_u16(definition+66);
    fc_rotate_axes(basis,FC_WORLD_ROTATION,yaw,0u-pitch,0,pc_quarter_wave());
    for (unsigned i=0;i<3;i++) fc_set_u16(owner+112+2*i,fc_shift_signed(basis[6+i],4));
    fc_set_u16(owner+118,fc_get_u16(definition+68));
    fc_set_u16(owner+120,fc_get_u16(definition+70));
    fc_set_u8(owner+124,fc_get_u8(definition+72));
    fc_set_u32(owner+PC_FX_METHOD,FC_FX_FRAGMENT);
    fc_set_u8(owner+100,fc_get_u8(definition+52));
    fc_set_u8(owner+101,fc_get_u8(definition+53));
    fc_set_u8(owner+122,fc_get_u8(definition+54));
    uint8_t flags=fc_get_u8(definition+74);
    fc_set_u8(owner+123,flags);
    uint8_t time=fc_get_u8(definition+73);
    if (time>50) time=50;
    fc_set_u8(owner+125,time);
    fc_set_u16(owner+10,flags&8?20:time);
    fc_set_u16(owner+8,0);
    return owner;
}

static uint32_t create_strand(uint32_t definition) {
    uint32_t owner=fc_pool_alloc(104,1);
    if (!owner) return 0;
    fc_init_effect(owner,definition);
    fc_set_u32(owner+PC_FX_METHOD,FC_FX_STRAND);
    fc_set_u32(owner+100,0);
    uint32_t interval=fc_get_u16(definition+56);
    fc_set_u8(definition+74,fc_get_u8(definition+74)|16);
    fc_set_u16(owner+10,interval*fc_get_u16(definition+54));
    fc_set_u16(owner+8,0);
    return owner;
}

uint32_t fc_create_effect(uint32_t definition) {
    switch (fc_effect_route(fc_get_u8(definition+PC_FX_DEF_KIND)).bucket) {
    case FC_BUCKET_RIBBON:return create_ribbon(definition);
    case FC_BUCKET_STRAND:return create_strand(definition);
    case FC_BUCKET_GLOW:return fc_create_glow(definition);
    case FC_BUCKET_PIECES:return create_pieces(definition);
    case FC_BUCKET_RING:return fc_create_ring(definition);
    case FC_BUCKET_SPRITE:return fc_create_sprite_effect(definition);
    case FC_BUCKET_CLOUD:return fc_create_cloud(definition);
    default:return 0;
    }
}

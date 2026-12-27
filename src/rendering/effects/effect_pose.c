/* Effect definitions describe a local pose, a world offset or a pose
   inherited directly from a parent effect. */
#include "effect_pose.h"
#include "native_cloud.h"
#include "rewrite_effect_layout.h"
#include "rendering/models/sockets.h"
#include "rendering/models/native_sockets.h"
#include "rendering/models/rewrite_model_layout.h"
#include "math/rewrite_angles.h"
#include "math/native_geometry.h"
#include "math/native_rng.h"
#include "platform/records.h"

enum { ANCHOR=0x4a1390 };

static void copy_words(volatile uint32_t *to,uint32_t from,unsigned count) {
    /* Overlapping poses use the value written by the preceding step. */
    for (unsigned i=0;i<count;i++) to[i]=fc_get_u32(from+4*i);
}

/* An unattached effect owns its pose. A link without an external
   source carries the pose itself. */
uint32_t fc_effect_source_pose(uint32_t owner) {
    uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
    if (!link) return owner+PC_FX_POSE;
    uint32_t source=fc_get_u32(link+PC_FX_LINK_SOURCE);
    return (source?source:link)+4;
}

void fc_init_effect(uint32_t effect,uint32_t definition) {
    fc_set_u8(effect+PC_FX_SUCCESSOR,fc_get_u8(definition+PC_FX_DEF_SUCCESSOR));
    fc_set_u8(effect+PC_FX_CUE,fc_get_u8(definition+22));
    copy_words(fc_game_pointer(effect+PC_FX_POSE),PC_MODEL_IDENTITY,PC_BASIS_WORDS);
    for (unsigned i=0;i<12;i+=4) fc_set_u32(effect+40+i,0);
    for (unsigned i=0;i<12;i+=4) fc_set_u32(effect+88+i,0);
    fc_set_u16(effect+22,fc_effect_duration(fc_get_u32(definition+32)));
    fc_set_u16(effect+PC_FX_DELAY,fc_effect_duration(fc_get_u32(definition+PC_FX_DEF_DELAY)));
    fc_set_u8(effect+PC_FX_REPEATS,fc_get_u8(definition+PC_FX_DEF_REPEATS));
    fc_set_u32(effect+PC_FX_METHOD,0);
    fc_set_u8(effect+PC_FX_FLAGS,0);
    fc_set_u16(effect+PC_FX_POLICY,fc_get_u16(definition+50));
    fc_set_u8(effect+PC_FX_MODE,0);
    fc_set_u16(effect+PC_FX_LIMIT,fc_get_u16(definition+44));
    fc_set_u8(effect+PC_FX_SELECTOR,fc_get_u8(definition+30));
    fc_set_u32(effect+PC_FX_NEXT,0);
    fc_set_u32(effect+PC_FX_ATTACHMENT,0);
    if (fc_get_u8(effect+PC_FX_SUCCESSOR) && (int16_t)fc_get_u16(effect+PC_FX_DELAY)<0)
        fc_set_u16(effect+PC_FX_DELAY,0);
    uint32_t period=(uint32_t)(int16_t)fc_get_u16(definition+PC_FX_DEF_PERIOD);
    fc_set_u16(effect+PC_FX_REPEAT_TIMER,(300*period)>>12);
}

const volatile uint32_t *fc_effect_origin(uint32_t source,unsigned policy,uint32_t link,
                                           const volatile uint32_t pose[12]) {
    if (!source) source=link;
    if (!(policy&0x100) || !source) return pose+9;
    /* Translation adds the stored offset directly. Position-only queries
       retain the orientation of the previous full query. */
    for (unsigned i=0;i<3;i++)
        fc_set_u32(ANCHOR+36+4*i,fc_get_u32(source+40+4*i)+pose[9+i]);
    return fc_game_pointer(ANCHOR+36);
}

uint32_t fc_effect_anchor(uint32_t source,unsigned policy,int rotate,
                          uint32_t link,uint32_t pose) {
    if (!source) source=link;
    if (!(policy&0x100) || !source) return pose;
    fc_effect_origin(source,policy,link,fc_game_pointer(pose));
    if (rotate) fc_transform_points(fc_game_pointer(source+4),fc_game_pointer(pose),
                                    fc_game_pointer(ANCHOR),3);
    return ANCHOR;
}

static uint32_t angle(uint32_t field) {
    int16_t value=(int16_t)fc_get_u16(field);
    return value<0?fc_socket_sample(fc_random_primary(),value):(uint32_t)value;
}

static void axes(uint32_t definition,uint32_t parent,volatile uint32_t pose[12]) {
    unsigned family=fc_get_u8(definition+PC_FX_DEF_KIND);
    if (family==0x5c || family==0x5e) {
        uint32_t angles=definition+(family==0x5c?60:72);
        uint32_t yaw=angle(angles);
        uint32_t pitch=angle(angles+2);
        if (yaw || pitch!=1024) {
            uint32_t basis[9];
            fc_rotate_axes(basis,FC_WORLD_ROTATION,yaw,1024-pitch,0,pc_quarter_wave());
            if (parent) fc_transform_points(fc_game_pointer(parent+4),basis,pose,3);
            else for (unsigned i=0;i<9;i++) pose[i]=basis[i];
            return;
        }
    }
    copy_words(pose,parent?parent+4:PC_MODEL_IDENTITY,PC_BASIS_WORDS);
}

static uint32_t radial_part(uint32_t word,uint32_t distance) {
    return fc_shift_signed(fc_radial_product(word,distance),8);
}

static void radial(uint32_t definition,volatile uint32_t point[3],uint32_t origin,int add) {
    if (!fc_get_u16(definition+28)) {
        if (origin) copy_words(point,origin,3);
        else if (!add) for (unsigned i=0;i<3;i++) point[i]=0;
        return;
    }
    uint32_t yaw=angle(definition+24);
    uint32_t pitch=angle(definition+26);
    uint32_t basis[9];
    fc_rotate_axes(basis,FC_WORLD_ROTATION,yaw,0u-pitch,0,pc_quarter_wave());
    for (unsigned i=0;i<3;i++) {
        uint32_t start=origin?fc_get_u32(origin+4*i):add?point[i]:0;
        point[i]=start+radial_part(basis[6+i],fc_get_u16(definition+28));
    }
}

static void place(uint32_t definition,uint32_t link,const uint8_t *context,
                  unsigned selector,volatile uint32_t pose[12]) {
    volatile uint32_t *point=pose+9;
    if (!link) {
        if (context && (context[73]&4)) {
            for (unsigned i=0;i<3;i++) {
                uint32_t value;
                memcpy(&value,context+16+4*i,sizeof value);
                point[i]=value;
            }
        }
        else radial(definition,point,0,0);
        axes(definition,0,pose);
        return;
    }
    uint32_t model=fc_get_u32(link+PC_FX_LINK_SOURCE);
    unsigned flags=fc_get_u16(definition+50);
    if (model) {
        fc_local_socket(model,selector,flags&128,point);
        radial(definition,point,0,1);
        int rotated=!(flags&0x100) && (flags&4);
        if (rotated) fc_transform_points(fc_game_pointer(model+4),point,point,1);
        if (!(flags&0x100))
            for (unsigned i=0;i<3;i++) point[i]+=fc_get_u32(model+40+4*i);
        axes(definition,rotated?model:0,pose);
    } else {
        if (flags&1) copy_words(point,link+40,3);
        else radial(definition,point,flags&0x100?0:link+40,0);
        axes(definition,flags&0x104?link:0,pose);
    }
}

static uint16_t effect_width(uint32_t definition,const uint8_t *context) {
    if (context && (context[73]&1)) {
        uint32_t scale;
        memcpy(&scale,context,sizeof scale);
        return fc_shift_signed(scale,4);
    }
    switch (fc_size_field(fc_get_u8(definition+PC_FX_DEF_KIND))) {
    case FC_SIZE_BASE:return fc_get_u16(definition+52);
    case FC_SIZE_WIDE:return fc_get_u16(definition+76);
    case FC_SIZE_TALL:return fc_get_u16(definition+54);
    case FC_SIZE_BYTE:return (int8_t)fc_get_u8(definition+80);
    default:return 0;
    }
}

void fc_refresh_effect_pose(uint32_t definition,uint32_t parent,uint32_t link,
                            const void *context,volatile uint32_t pose[12],
                            volatile uint16_t *width,volatile uint8_t *selector) {
    if (parent && (fc_get_u8(definition+50)&8)) {
        copy_words(pose,parent+PC_FX_POSE,12);
        *width=fc_get_u16(parent+PC_FX_WIDTH);
        return;
    }
    const uint8_t *record=context;
    *width=effect_width(definition,context);
    if (record && (record[73]&32)) *selector=record[72];
    else {
        uint8_t socket=fc_get_u8(definition+30);
        if (context && socket==255 && parent) socket=fc_get_u8(parent+PC_FX_SELECTOR);
        *selector=socket;
    }
    if (!*width) *width=link?fc_get_u16(link+60):0;
    else if ((int16_t)*width<0) {
        *width=link?fc_shift_signed(fc_socket_scale(fc_get_u16(link+60),*width),12):256;
    }
    place(definition,link,context,*selector,pose);
}

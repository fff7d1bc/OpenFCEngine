/* Glows use two independent RGB ramps. A cloud either updates channels
   separately or spends an intensity budget in blue, green, red order. */
#include "particles.h"
#include "effect_callbacks.h"
#include "effect_pose.h"
#include "native_cloud.h"
#include "native_glow_rules.h"
#include "rewrite_cloud_layout.h"
#include "rendering/models/native_packed.h"
#include "resources/game_pool.h"
#include "math/native_rng.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"

static uint32_t read_field(uint32_t key,unsigned bytes) {
    if (bytes==4) return fc_get_u32(key);
    if (bytes==2) return fc_get_u16(key);
    return fc_get_u8(key);
}
static void write_field(uint32_t key,unsigned bytes,uint32_t value) {
    if (bytes==4) fc_set_u32(key,value);
    else if (bytes==2) fc_set_u16(key,value);
    else fc_set_u8(key,value);
}
static const FcEffectFields fields={read_field,write_field};

static void set_rate(uint32_t low,uint32_t rate,int delta,uint16_t period) {
    uint16_t step=fc_effect_slope(delta,period).rate;
    fc_set_u16(rate,step);
    /* The narrowed slope determines whether to swap the two bounds. */
    if ((int16_t)step<0) {
        uint8_t first=fc_get_u8(low);
        fc_set_u8(low,fc_get_u8(low+3));
        fc_set_u8(low+3,first);
    }
}

void fc_begin_cloud_tint(uint32_t owner) {
    uint32_t low=owner+PC_CLOUD_RGB_LOW;
    int serial=fc_get_u8(owner+PC_CLOUD_TINT)&1;
    int sum=fc_get_u8(low)+fc_get_u8(low+1)+fc_get_u8(low+2);
    uint16_t period=fc_get_u16(owner+PC_CLOUD_PERIOD);
    for (unsigned i=0;i<3;i++) {
        int delta=serial?sum:fc_get_u8(low+3+i)-fc_get_u8(low+i);
        set_rate(low+i,owner+PC_CLOUD_RED_RATE+2*i,delta,period);
    }
}

void fc_tint_particle(uint32_t owner,uint32_t cell,const uint32_t steps[3]) {
    uint8_t flags=fc_get_u8(owner+PC_CLOUD_TINT);
    FcCloudTint tint=fc_cloud_tint(flags,fc_get_u8(cell+PC_CELL_TINT_MASK));
    if (tint.mode==FC_CLOUD_BUDGET) {
        fc_fade_point(&fields,cell,tint.red?steps[0]:0);
        return;
    }
    int direction[]={tint.red,tint.green,tint.blue};
    for (unsigned i=0;i<3;i++) {
        uint32_t delta=steps[i]*(uint32_t)direction[i];
        if (!delta) continue;
        uint32_t channel=cell+PC_CELL_RED+i;
        uint8_t limit=fc_get_u8(owner+(delta>>31?PC_CLOUD_RGB_LOW:PC_CLOUD_RGB_HIGH)+i);
        FcColorChange change=fc_change_color(fc_get_u8(channel),delta,limit);
        fc_set_u8(channel,change.reached?limit:change.sum);
        if (change.reached) {
            uint8_t status=fc_get_u8(cell+PC_CELL_TINT_MASK);
            fc_set_u8(cell+PC_CELL_TINT_MASK,fc_particle_limit(status,i,flags&2));
        }
    }
}

/* A negative authored angle is a request for a primary-stream draw. */
static uint32_t glow_sample(uint32_t field) {
    int value=(int16_t)fc_get_u16(field);
    return value<0?fc_random_primary()%(unsigned)-value:(unsigned)value;
}

uint32_t fc_create_glow(uint32_t definition) {
    uint32_t owner=fc_pool_alloc(156,1);
    if (!owner) return 0;
    fc_init_effect(owner,definition);
    fc_set_u32(owner+PC_FX_METHOD,FC_FX_GLOW);
    fc_set_u16(owner+PC_FX_WIDTH,fc_get_u16(definition+52));
    for (unsigned i=0;i<6;i+=2) fc_set_u16(owner+102+i,fc_get_u16(definition+56+i));
    for (unsigned i=0;i<12;i++) fc_set_u8(owner+108+i,fc_get_u8(definition+62+i));
    fc_set_u16(owner+140,fc_get_u16(definition+86));
    fc_set_u8(owner+142,fc_get_u8(definition+54));
    uint32_t yaw=glow_sample(definition+74);
    uint32_t pitch=glow_sample(definition+76);
    uint32_t basis[9];
    fc_rotate_axes(basis,FC_WORLD_ROTATION,yaw,0u-pitch,0,pc_quarter_wave());
    uint32_t speed=(int16_t)fc_get_u16(definition+78);
    for (unsigned i=0;i<3;i++) fc_set_u16(owner+148+2*i,fc_cloud_component(basis[6+i],speed));
    fc_set_u8(owner+143,fc_get_u8(definition+82));
    fc_set_u16(owner+144,glow_sample(definition+84));
    fc_set_u16(owner+8,fc_get_u8(owner+142));
    fc_set_u16(owner+154,fc_get_u16(definition+80));
    fc_set_u16(owner+10,0);
    return owner;
}

static const unsigned start_rgb[]={108,109,110,114,115,116};
static const unsigned live_rgb[]={121,122,123,125,126,127};

static void start_glow(uint32_t owner) {
    unsigned policy=fc_get_u16(owner+PC_FX_POLICY);
    if (policy&4) {
        uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
        uint32_t source=link?fc_get_u32(link+PC_FX_LINK_SOURCE):0;
        uint32_t anchor=fc_effect_anchor(source,policy,1,link,owner+PC_FX_POSE);
        void *velocity=fc_game_pointer(owner+148);
        fc_model_batch(FC_MODEL_VECTOR,fc_game_pointer(anchor),velocity,velocity,1);
    }
    for (unsigned i=0;i<6;i++) {
        uint32_t low=owner+start_rgb[i];
        uint8_t start=fc_get_u8(low);
        fc_set_u8(owner+live_rgb[i],start);
        uint16_t period=fc_get_u16(owner+104+2*(i/3));
        set_rate(low,owner+128+2*i,fc_get_u8(low+3)-start,period);
    }
}

uint32_t fc_glow_effect(FcEffectMessage message) {
    fc_prepare_effect(message);
    switch (fc_glow_action(message.method)) {
    case FC_GLOW_START: start_glow(message.owner); return 1;
    case FC_GLOW_RELEASE: fc_pool_free(message.owner); return 0;
    case FC_GLOW_IGNORE: return 0;
    case FC_GLOW_ACCEPT: return 1;
    default: return fc_common_effect_method(message);
    }
}

void fc_tick_glows(uint32_t head,uint32_t elapsed) {
    for (uint32_t owner=head;owner;owner=fc_get_u32(owner+PC_FX_NEXT)) {
        if (fc_get_u8(owner+PC_FX_FLAGS)&FC_FX_DEFER) continue;
        fc_move_glow(&fields,owner,elapsed*16);
        for (unsigned i=0;i<6;i++) {
            uint32_t field=owner+128+2*i;
            uint16_t rate=fc_get_u16(field);
            uint32_t delta=fc_glow_step(rate,elapsed).amount;
            if (!delta) continue;
            uint32_t channel=owner+live_rgb[i];
            uint8_t limit=fc_get_u8(owner+start_rgb[i]+(delta>>31?0:3));
            FcColorChange change=fc_change_color(fc_get_u8(channel),delta,limit);
            fc_set_u8(channel,change.reached?limit:change.sum);
            if (change.reached && (fc_get_u8(owner+140)&1)) fc_set_u16(field,0u-rate);
        }
    }
}

/* Each emitter owns an arena of 28-byte cells. A short burst can cache
   its initial scatter for later emissions. Only live copies are tinted,
   jittered and transformed into world space. */
#include "particles.h"
#include "effect_callbacks.h"
#include "effect_pose.h"
#include "native_cloud.h"
#include "rewrite_cloud_layout.h"
#include "rendering/models/native_packed.h"
#include "rendering/view/native_projectsvc.h"
#include "gameplay/physics/floor.h"
#include "resources/game_pool.h"
#include "resources/native_lifetime.h"
#include "platform/records.h"
#include "math/native_rng.h"
#include "math/rewrite_angles.h"

static int16_t signed_half(uint32_t key) {
    return (int16_t)fc_get_u16(key);
}

/* The definition itself retains these edits. Pressure only halves a
   burst above ten after the sentinel and the 700-cell cap are applied. */
static int cloud_limits(uint32_t definition) {
    int burst=signed_half(definition+52),capacity=signed_half(definition+54);
    if (capacity==-1) capacity=burst;
    if (capacity>FC_CLOUD_LIMIT) capacity=FC_CLOUD_LIMIT;
    fc_set_u16(definition+54,capacity);
    if (capacity<=0) return 0;
    if (burst>capacity) burst=capacity;
    if (fc_arena_crowded() && burst>10) {
        fc_set_u16(definition+54,capacity/2);
        burst/=2;
    }
    fc_set_u16(definition+52,burst);
    return 1;
}

static void cloud_style(uint32_t owner,uint32_t definition) {
    static const uint8_t fields[][2]={
        {PC_CLOUD_CAPACITY,54},{PC_CLOUD_BURST,52},
        {PC_CLOUD_DRAG,68},{PC_CLOUD_MASS,70},{156,72},{158,74},
        {PC_CLOUD_MIN_SPEED,56},{PC_CLOUD_MAX_SPEED,58},
        {PC_CLOUD_MIN_PITCH,76},{PC_CLOUD_MAX_PITCH,78},{PC_CLOUD_SPREAD,92}
    };
    for (unsigned i=0;i<sizeof fields/sizeof *fields;i++)
        fc_set_u16(owner+fields[i][0],fc_get_u16(definition+fields[i][1]));
    for (unsigned i=0;i<6;i++) fc_set_u8(owner+PC_CLOUD_RGB_LOW+i,fc_get_u8(definition+81+i));
    fc_set_u8(owner+PC_CLOUD_JITTER_SPEED,fc_get_u8(definition+94)&15);
    fc_set_u8(owner+PC_CLOUD_JITTER_POS,fc_get_u8(definition+95)&15);
    int period=signed_half(definition+88);
    fc_set_u16(owner+PC_CLOUD_PERIOD,period<0?-period:period);
    fc_set_u8(owner+PC_CLOUD_SIZE,fc_cloud_bands((int8_t)fc_get_u8(definition+80)));
    fc_set_u8(owner+PC_CLOUD_TINT,fc_get_u8(definition+90));
    fc_set_u8(owner+PC_CLOUD_DRAW,fc_get_u8(definition+91));

    uint32_t basis[9];
    fc_rotate_axes(basis,FC_WORLD_ROTATION,signed_half(definition+62),
                   0u-signed_half(definition+64),0,pc_quarter_wave());
    uint32_t speed=signed_half(definition+66);
    for (unsigned i=0;i<3;i++)
        fc_set_u16(owner+PC_CLOUD_TARGET_X+2*i,fc_cloud_component(basis[6+i],speed));
}

static int allocate_cells(uint32_t owner,uint32_t definition) {
    uint32_t count=fc_get_u16(owner+PC_CLOUD_CAPACITY);
    uint32_t base=fc_pool_alloc(count*PC_CELL_BYTES,1);
    fc_set_u32(owner+PC_CLOUD_STORAGE,base);
    fc_set_u32(owner+PC_CLOUD_ACTIVE,0);
    if (!base) return 0;
    for (uint32_t i=0;i<count;i++) {
        uint32_t cell=base+PC_CELL_BYTES*i;
        fc_set_u32(cell+PC_CELL_NEXT,i+1<count?cell+PC_CELL_BYTES:0);
    }
    fc_set_u32(owner+PC_CLOUD_FREE,base);
    fc_set_u16(owner+PC_CLOUD_COUNT,0);
    fc_set_u16(owner+112,0);
    fc_set_u16(owner+116,0);
    uint32_t gravity=(uint32_t)signed_half(definition+60)<<12;
    fc_set_u16(owner+PC_CLOUD_ACCELERATION,fc_cloud_gravity(gravity,-1));
    fc_begin_cloud_tint(owner);
    /* Failure of the optional cache leaves a working uncached emitter. */
    int burst=signed_half(owner+PC_CLOUD_BURST);
    uint32_t cache=burst<(int)count?fc_pool_alloc((uint32_t)burst*PC_CELL_BYTES,1):0;
    fc_set_u32(owner+PC_CLOUD_CACHE,cache);
    return 1;
}

uint32_t fc_create_cloud(uint32_t definition) {
    uint32_t owner=fc_pool_alloc(172,1);
    if (!owner) return 0;
    fc_init_effect(owner,definition);
    if (cloud_limits(definition)) {
        cloud_style(owner,definition);
        if (allocate_cells(owner,definition)) {
            fc_set_u32(owner+PC_FX_METHOD,FC_FX_CLOUD);
            fc_set_u16(owner+8,fc_get_u16(owner+PC_CLOUD_CAPACITY));
            fc_set_u16(owner+10,0);
            return owner;
        }
    }
    fc_pool_free(owner);
    return 0;
}

static void release_cloud(uint32_t owner) {
    fc_set_u32(PC_CLOUD_TOTAL,fc_get_u32(PC_CLOUD_TOTAL)-signed_half(owner+PC_CLOUD_COUNT));
    uint32_t cache=fc_get_u32(owner+PC_CLOUD_CACHE);
    if (cache) fc_pool_free(cache);
    fc_pool_free(fc_get_u32(owner+PC_CLOUD_STORAGE));
    fc_pool_free(owner);
}

static uint32_t take_cell(uint32_t owner) {
    uint32_t cell=fc_get_u32(owner+PC_CLOUD_FREE);
    if (cell) fc_set_u32(owner+PC_CLOUD_FREE,fc_get_u32(cell+PC_CELL_NEXT));
    return cell;
}

static uint32_t magnitude(int16_t value) {
    return value<0?fc_cloud_random_magnitude(fc_random_secondary(),value):(uint32_t)value;
}

static void scatter(uint32_t owner,uint32_t cell) {
    uint32_t yaw=(fc_random_secondary()&65535)>>4;
    uint32_t base=signed_half(owner+PC_CLOUD_MIN_PITCH);
    uint32_t range=signed_half(owner+PC_CLOUD_MAX_PITCH)-base;
    uint32_t pitch=fc_cloud_interpolate(base,range,fc_random_secondary());
    int16_t speed=signed_half(owner+PC_CLOUD_MAX_SPEED);
    int16_t low=signed_half(owner+PC_CLOUD_MIN_SPEED);
    int16_t span=speed-low;
    if (span) speed=low+(((fc_random_secondary()&4095)*(uint32_t)span)>>12);
    uint32_t basis[9];
    fc_rotate_axes(basis,FC_WORLD_ROTATION,yaw,pitch,0,pc_quarter_wave());
    uint32_t spread=magnitude(signed_half(owner+PC_CLOUD_SPREAD));
    for (unsigned i=0;i<3;i++) {
        fc_set_u16(cell+PC_CELL_X+2*i,fc_cloud_component(basis[3+i],spread));
        fc_set_u16(cell+PC_CELL_VX+2*i,fc_cloud_component(basis[3+i],speed));
    }
    uint32_t mass=magnitude(signed_half(owner+PC_CLOUD_MASS));
    fc_set_u16(cell+PC_CELL_MASS,mass);
    uint32_t reciprocal=mass?0x1000000u/mass:0x1000000u;
    fc_set_u16(cell+PC_CELL_WEIGHT,fc_cloud_rate(signed_half(owner+PC_CLOUD_DRAG),reciprocal));
}

static void jitter(uint32_t vector,unsigned bits) {
    if (!bits) return;
    for (unsigned i=0;i<3;i++) {
        uint32_t step=fc_shift_signed(fc_random_secondary(),32-bits);
        fc_set_u16(vector+2*i,fc_get_u16(vector+2*i)+step);
    }
}

static void publish(uint32_t owner,uint32_t cell,uint32_t anchor,uint32_t age) {
    for (unsigned i=0;i<3;i++) {
        int reverse=signed_half(owner+PC_CLOUD_RED_RATE+2*i)<0;
        uint32_t rgb=owner+(reverse?PC_CLOUD_RGB_HIGH:PC_CLOUD_RGB_LOW);
        fc_set_u8(cell+PC_CELL_RED+i,fc_get_u8(rgb+i));
    }
    jitter(cell+PC_CELL_VX,fc_get_u8(owner+PC_CLOUD_JITTER_SPEED));
    jitter(cell+PC_CELL_X,fc_get_u8(owner+PC_CLOUD_JITTER_POS));
    int local=fc_get_u8(owner+PC_FX_POLICY_HIGH)&1;
    uint32_t pose=local?owner+PC_FX_POSE:anchor;
    void *velocity=fc_game_pointer(cell+PC_CELL_VX);
    void *point=fc_game_pointer(cell+PC_CELL_X);
    fc_model_batch(FC_MODEL_VECTOR,fc_game_pointer(pose),velocity,velocity,1);
    fc_model_batch(FC_MODEL_VECTOR,fc_game_pointer(pose),point,point,1);
    for (unsigned i=0;i<3;i++) {
        uint32_t translation=fc_get_u32(pose+36+4*i);
        if (!local) translation-=fc_get_u32(owner+40+4*i);
        uint32_t field=cell+PC_CELL_X+2*i;
        fc_set_u16(field,fc_get_u16(field)+fc_shift_signed(translation,4));
    }
    fc_set_u8(cell+PC_CELL_TINT_MASK,0);
    int size=(int8_t)fc_get_u8(owner+PC_CLOUD_SIZE);
    if (size<0) size=1+fc_random_secondary()%(unsigned)-size;
    fc_set_u16(cell+PC_CELL_AGE_SIZE,age|((unsigned)size<<FC_CLOUD_SIZE_SHIFT));
    fc_set_u32(cell+PC_CELL_NEXT,fc_get_u32(owner+PC_CLOUD_ACTIVE));
    fc_set_u16(owner+PC_CLOUD_COUNT,fc_get_u16(owner+PC_CLOUD_COUNT)+1);
    fc_set_u32(owner+PC_CLOUD_ACTIVE,cell);
}

static uint32_t cloud_anchor(uint32_t owner,int rotate) {
    uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
    uint32_t source=link?fc_get_u32(link+PC_FX_LINK_SOURCE):0;
    return fc_effect_anchor(source,fc_get_u16(owner+PC_FX_POLICY),rotate,link,owner+PC_FX_POSE);
}

static void emit_cloud(uint32_t owner,int first) {
    uint32_t cache=fc_get_u32(owner+PC_CLOUD_CACHE);
    uint32_t anchor=cloud_anchor(owner,1);
    uint32_t definition=fc_get_u32(owner+PC_FX_DEFINITION);
    uint32_t age=fc_effect_duration(fc_get_u32(definition+PC_CLOUD_DEF_DURATION))&FC_CLOUD_TIME_MASK;
    if (signed_half(owner+PC_CLOUD_MIN_SPEED)==-1)
        fc_set_u16(owner+PC_CLOUD_MIN_SPEED,fc_get_u16(owner+PC_CLOUD_MAX_SPEED));
    int count=signed_half(owner+PC_CLOUD_BURST);
    for (int i=0;i<count;i++) {
        uint32_t source=cache+i*PC_CELL_BYTES;
        if (cache && first) scatter(owner,source);
        uint32_t cell=take_cell(owner);
        if (!cell) return;
        if (cache) memcpy(fc_game_pointer(cell),fc_game_pointer(source),PC_CELL_BYTES);
        else scatter(owner,cell);
        /* The global cap is tested after the free-list take and scatter. */
        uint32_t total=fc_get_u32(PC_CLOUD_TOTAL);
        if ((int32_t)total>=FC_CLOUD_LIMIT) return;
        fc_set_u32(PC_CLOUD_TOTAL,total+1);
        publish(owner,cell,anchor,age);
    }
}

uint32_t fc_cloud_effect(FcEffectMessage message) {
    uint32_t owner=message.owner;
    fc_prepare_effect(message);
    uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
    switch (message.method) {
    case FC_FX_METHOD_START: {
        uint32_t model=link?fc_get_u32(link+PC_FX_LINK_SOURCE):0;
        uint32_t source=model?model:link;
        if (source)
            for (unsigned i=0;i<12;i+=4) fc_set_u32(owner+40+i,fc_get_u32(source+40+i));
        emit_cloud(owner,1);
        fc_set_u16(owner+PC_FX_FINAL_TIMER,0);
        fc_set_u16(owner+22,0);
        return 1;
    }
    case 1:
        fc_refresh_effect_pose(fc_get_u32(owner+PC_FX_DEFINITION),0,link,0,
                               fc_game_pointer(owner+PC_FX_POSE),fc_game_pointer(owner+PC_FX_WIDTH),
                               fc_game_pointer(owner+PC_FX_SELECTOR));
        emit_cloud(owner,0);
        return 1;
    case FC_FX_METHOD_RELEASE: release_cloud(owner); return 0;
    case FC_FX_METHOD_STOP: return 0;
    default: return fc_common_effect_method(message);
    }
}

static void advance(uint32_t owner,uint32_t cell,uint32_t step,int radial) {
    int16_t strength=signed_half(owner+PC_CLOUD_ACCELERATION);
    int16_t weight=signed_half(cell+PC_CELL_WEIGHT);
    for (unsigned i=0;i<3;i++) {
        uint32_t position=cell+PC_CELL_X+2*i;
        uint32_t velocity=cell+PC_CELL_VX+2*i;
        int16_t target=signed_half(owner+PC_CLOUD_TARGET_X+2*i);
        uint32_t gravity=radial?fc_projection_pull(signed_half(position),strength):
                         i==1?(uint32_t)strength:0;
        FcCloudMotion move=fc_cloud_motion(signed_half(velocity),target,weight,gravity,step);
        fc_set_u16(velocity,move.velocity);
        fc_set_u16(position,fc_get_u16(position)+move.delta);
    }
}

static int below_floor(uint32_t cell,uint32_t anchor) {
    if (signed_half(cell+PC_CELL_VY)>=0) return 0;
    uint32_t point[3];
    for (unsigned i=0;i<3;i++)
        point[i]=fc_get_u32(anchor+36+4*i)+((uint32_t)signed_half(cell+PC_CELL_X+2*i)<<4);
    uint32_t floor=fc_floor_height(point,NULL,NULL,NULL);
    return (int32_t)point[1]<(int32_t)floor;
}

static void tick_cloud(uint32_t owner,uint32_t elapsed) {
    uint32_t anchor=cloud_anchor(owner,0);
    uint32_t cell=fc_get_u32(owner+PC_CLOUD_ACTIVE);
    if (!cell && fc_get_u8(owner+PC_FX_REPEATS)==FC_FX_NO_REPEAT) {
        fc_set_u8(owner+PC_FX_FLAGS,fc_get_u8(owner+PC_FX_FLAGS)|FC_FX_REMOVE);
        return;
    }
    int radial=fc_get_u8(owner+PC_CLOUD_DRAW)&1;
    uint32_t step=fc_cloud_ticks(elapsed<<12);
    uint32_t frame=fc_get_u32(PC_CLOUD_FRAME);
    uint32_t tint[3];
    for (unsigned i=0;i<3;i++)
        tint[i]=fc_cloud_tint_step(fc_get_u16(owner+PC_CLOUD_RED_RATE+2*i),elapsed).amount;
    uint32_t next_link=owner+PC_CLOUD_ACTIVE;
    for (unsigned i=0;cell;i++) {
        uint32_t next=fc_get_u32(cell+PC_CELL_NEXT);
        advance(owner,cell,step,radial);
        if (fc_cloud_tint_due(frame^i)) fc_tint_particle(owner,cell,tint);
        int hit=fc_cloud_floor_due(frame^i) &&
                !(fc_get_u8(owner+PC_FX_POLICY)&FC_CLOUD_SKIP_FLOOR) && below_floor(cell,anchor);
        if (!hit) {
            FcCloudAge age=fc_cloud_age(fc_get_u16(cell+PC_CELL_AGE_SIZE),elapsed);
            if (!age.expired) {
                fc_set_u16(cell+PC_CELL_AGE_SIZE,age.packed);
                next_link=cell+PC_CELL_NEXT;
                cell=next;
                continue;
            }
        }
        /* A removal leaves the predecessor in place for the next cell. */
        fc_set_u32(next_link,next);
        fc_set_u32(cell+PC_CELL_NEXT,fc_get_u32(owner+PC_CLOUD_FREE));
        fc_set_u16(owner+PC_CLOUD_COUNT,fc_get_u16(owner+PC_CLOUD_COUNT)-1);
        fc_set_u32(owner+PC_CLOUD_FREE,cell);
        fc_set_u32(PC_CLOUD_TOTAL,fc_get_u32(PC_CLOUD_TOTAL)-1);
        cell=next;
    }
}

void fc_tick_clouds(uint32_t head,uint32_t elapsed) {
    for (uint32_t owner=head;owner;owner=fc_get_u32(owner+PC_FX_NEXT))
        if (!(fc_get_u8(owner+PC_FX_FLAGS)&FC_FX_DEFER)) tick_cloud(owner,elapsed);
}

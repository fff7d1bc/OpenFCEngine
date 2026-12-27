/* Guided shots read the live source before checking its generation,
   keep a per-tick travel step, and permit callback changes during a split. */
#include "record_setup.h"
#include <assert.h>
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/actors/native_actorsvc.h"
#include "gameplay/combat/actor_search.h"
#include "gameplay/combat/damage.h"
#include "gameplay/combat/rewrite_impact_layout.h"
#include "gameplay/combat/targeting.h"
#include "gameplay/physics/floor.h"
#include "gameplay/physics/model_contact.h"
#include "gameplay/physics/terrain_ray.h"
#include "gameplay/weapons/impact.h"
#include "gameplay/weapons/projectile_launch.h"
#include "math/normal_table.h"
#include "math/native_math.h"
#include "math/native_vector.h"
#include "resources/native_lifetime.h"
#include "platform/records.h"
#include "gameplay/actors/native_linkstate.h"
#include "rendering/effects/effect_request.h"
#include "rendering/models/animation.h"
#include "rendering/models/native_packed.h"
#include "rendering/models/rewrite_anim_layout.h"

enum {
    SHOT=TEST_RECORD(0),SOURCE=TEST_RECORD(0x1000),TARGET=TEST_RECORD(0x2000),NEXT_TARGET=TEST_RECORD(0x3000),
    PROXY=TEST_RECORD(0x4000),MODEL=TEST_RECORD(0x5000),BOXES=TEST_RECORD(0x6000),CLIP=TEST_RECORD(0x7000),
    PLAYER=TEST_RECORD(0x8000),CHILD=TEST_RECORD(0x9000),ROOTS=TEST_RECORD(0x10000)
};
static struct {
    uint32_t mask,mutate,hit,field,floor,found[4];
    uint32_t searches,origins[4],excluded[4],ranges[4],limits[4],selectors[4],operands[4];
    uint32_t launches,effects,sources[3],targets[3],options[3],codes[3],positions[3][3];
    uint32_t directions[3][3],specs[3][7],events[48],count;
    uint32_t rays,start[3],end[3],heights,floors,impact,animation,frames,centers;
    uint32_t common,damage,radius,owner;
} seen;
enum { IMPACT=1,SEARCH,NEAREST,LAUNCH,EFFECT,ANIMATE,BOUNDS,FIELD,RAY,FLOOR,CENTER,COMMON,BLAST };
static void record(unsigned event) {
    assert(seen.count<sizeof seen.events/sizeof *seen.events);
    seen.events[seen.count++]=event;
}
uint32_t fc_find_target(uint32_t source,FcTargetQuery query) {
    record(SEARCH);
    unsigned i=seen.searches++;
    assert(i<4 && query.mode==1 && query.cutoff==0xffff0000u && !query.prefer_priority);
    seen.origins[i]=source;
    seen.ranges[i]=query.range;
    seen.selectors[i]=query.field;
    seen.operands[i]=query.value;
    return seen.found[i];
}
uint32_t fc_nearest_target(uint32_t source,uint32_t exclude,uint32_t range,uint32_t cutoff) {
    record(NEAREST);
    unsigned i=seen.searches++;
    assert(i<4);
    seen.origins[i]=source;
    seen.excluded[i]=exclude;
    seen.ranges[i]=range;
    seen.limits[i]=cutoff;
    return seen.found[i];
}
uint32_t fc_launch_shot(const FcShotLaunch *launch) {
    record(LAUNCH);
    unsigned i=seen.launches++;
    assert(i<3 && launch->subtype==FC_PROJECTILE_CHILD && launch->model==MODEL);
    seen.targets[i]=launch->target;
    seen.sources[i]=launch->source;
    seen.options[i]=launch->options;
    const FcShotSpec *spec=&launch->spec;
    uint32_t values[]={spec->amount,spec->spread,spec->rate,spec->acceleration,
                       spec->reach,spec->bands,spec->channel};
    memcpy(seen.specs[i],values,sizeof values);
    for (unsigned j=0;j<3;j++) {
        seen.positions[i][j]=launch->position[j];
        seen.directions[i][j]=launch->direction[j];
    }
    if (!(seen.mask&(1u<<i))) return 0;
    uint32_t child=CHILD+256*i;
    fc_set_u32(child+PC_FLIGHT_TARGET,launch->target);
    if (seen.mutate) {
        fc_set_u16(SHOT+PC_FLIGHT_RANGE,0);
        fc_set_u32(SHOT+PC_FLIGHT_OPTIONS,100+i);
    }
    return child;
}
uint32_t fc_request_effect(uint32_t owner,uint32_t code,const void *overrides,
                           uint32_t bank,uint32_t handler) {
    record(EFFECT);
    assert(!overrides && bank==1 && !handler && seen.effects<3);
    seen.codes[seen.effects++]=code;
    if (seen.mutate) {
        fc_set_u32(owner+PC_FLIGHT_TARGET,NEXT_TARGET);
        fc_set_u8(SHOT+PC_FLIGHT_CHILD_EFFECT,code+1);
    }
    return 0;
}
void fc_emit_impact(uint8_t selector,uint32_t actor,const void *overrides,uint16_t mask,uint32_t mode) {
    record(IMPACT);
    assert(actor==SHOT && !overrides && mode==FC_IMPACT_VARIANT_MODE);
    seen.impact=selector*256u+mask;
}
uint32_t fc_clip_step(uint32_t actor,uint32_t state,uint32_t elapsed,uint32_t selector) {
    record(ANIMATE);
    assert(actor==SHOT && state==SHOT+PC_FLIGHT_ANIM && !selector);
    seen.animation=elapsed;
    return 0;
}
void fc_frame_bounds(uint32_t instance,uint32_t frame) {
    record(BOUNDS);
    assert(instance==SHOT+PC_ACTOR_MODEL && frame==UINT32_MAX);
    seen.frames++;
}
void fc_model_point(const void *pose,const void *point,void *out) {
    record(CENTER);
    assert(pose==fc_game_pointer(SHOT+PC_ACTOR_BASIS));
    assert(point==fc_game_pointer(BOXES+8));
    assert(out==fc_game_pointer(SHOT+PC_ACTOR_BOUND_CENTER));
    seen.centers++;
}
uint32_t fc_flight_height(uint32_t position) {
    record(FIELD);
    assert(position==SHOT+PC_ACTOR_X);
    seen.heights++;
    return seen.field;
}
uint32_t fc_cast_ray(const void *start,const void *end,void *hit,void *height,uint32_t mode) {
    record(RAY);
    assert(!height && !mode && hit);
    memcpy(seen.start,start,sizeof seen.start);
    memcpy(seen.end,end,sizeof seen.end);
    if (seen.hit) memcpy(hit,(uint32_t[]){47,83,17},sizeof seen.start);
    seen.rays++;
    return seen.hit;
}
uint32_t fc_floor_height(const volatile uint32_t point[3],volatile uint32_t normal[3],
                         volatile uint32_t *material,volatile uint32_t *support) {
    record(FLOOR);
    assert(point==fc_game_pointer(SHOT+PC_ACTOR_X) && !normal && !material && !support);
    seen.floors++;
    return seen.floor;
}
void fc_initialize_shot(uint32_t actor,const struct FcActorRequest *request) {
    assert(actor==SHOT && !request);
}
void fc_area_damage(const volatile uint32_t point[3],uint32_t amount,uint32_t radius,uint32_t owner) {
    record(BLAST);
    assert(point==fc_game_pointer(SHOT+PC_ACTOR_X));
    seen.damage=amount;
    seen.radius=radius;
    seen.owner=owner;
}
uint32_t fc_common_actor_method(FcActorMessage message) {
    record(COMMON);
    assert(message.actor==SHOT);
    seen.common++;
    return 53;
}

static void setup(void) {
    memset(&seen,0,sizeof seen);
    memset(fc_game_pointer(SHOT),0,0x10000);
    seen.mask=7;
    fc_set_u32(PC_NORM_TABLE,ROOTS);
    fc_set_u32(SHOT+PC_ACTOR_ID,44);
    fc_set_u16(SHOT+PC_ACTOR_HEALTH,22);
    fc_set_u16(SHOT+PC_ACTOR_CONTACT_DAMAGE,10);
    fc_set_u32(SHOT+PC_ACTOR_MODEL,MODEL);
    fc_set_u32(MODEL+PC_FLIGHT_MODEL_BOUNDS,BOXES);
    fc_set_u32(SHOT+PC_FLIGHT_CLIP,CLIP);
    fc_set_u16(SHOT+PC_FLIGHT_ANIM_FRAME,UINT16_MAX);
    fc_set_u16(SHOT+PC_FLIGHT_RANGE,0x280);
    fc_set_u32(SHOT+PC_FLIGHT_SPEED,256);
    fc_set_u16(SHOT+PC_FLIGHT_NOMINAL,48);
    fc_set_u16(SHOT+PC_FLIGHT_TIMER,15);
    fc_set_u32(SHOT+PC_ACTOR_Y,0x10000);
    fc_set_u32(SHOT+PC_FLIGHT_DIRECTION+8,65536);
    fc_set_u32(SHOT+PC_FLIGHT_SOURCE,SOURCE);
    fc_set_u32(SHOT+PC_FLIGHT_SOURCE_ID,18);
    fc_set_u32(SOURCE+PC_ACTOR_ID,18);
    fc_set_u32(SHOT+PC_FLIGHT_TARGET,TARGET);
    fc_set_u32(SHOT+PC_FLIGHT_TARGET_ID,75);
    fc_set_u32(TARGET+PC_ACTOR_ID,75);
    fc_set_u32(TARGET+PC_ACTOR_BOUND_CENTER+4,0x10000);
    fc_set_u32(TARGET+PC_ACTOR_BOUND_CENTER+8,0x20000);
    fc_set_u32(NEXT_TARGET+PC_ACTOR_ID,19);
    fc_set_u32(NEXT_TARGET+PC_ACTOR_BOUND_CENTER,0x10000);
    fc_set_u8(SHOT+PC_FLIGHT_SELECTOR,FC_FLIGHT_ENEMY_SCAN);
    fc_set_u8(SHOT+PC_IMPACT_SELECTOR,9);
    fc_set_u8(SHOT+PC_ACTOR_DAMAGE_KIND,0xb0);
}
static uint32_t send(uint32_t method,uint32_t value) {
    return fc_shot_method(fc_actor_message(method,SHOT,value,0));
}
static void guidance(void) {
    setup();
    fc_set_u32(SHOT+PC_FLIGHT_MODE,FC_GUIDANCE_REACQUIRE);
    fc_set_u32(SOURCE+PC_ACTOR_ID,17);
    fc_set_u32(MODEL+PC_FLIGHT_MODEL_ANIM,1);
    fc_set_u8(CLIP+PC_CLIP_KIND,2);
    seen.found[0]=TARGET;
    send(FC_ACTOR_TICK_METHOD,3);
    assert(seen.events[0]==IMPACT && seen.events[1]==NEAREST && seen.events[2]==ANIMATE);
    assert(seen.impact==0x916 && seen.origins[0]==SOURCE && seen.excluded[0]==TARGET);
    assert(!fc_get_u32(SHOT+PC_FLIGHT_SOURCE) && seen.animation==144 && seen.frames==1);
    assert(fc_get_u16(SHOT+PC_FLIGHT_TIMER)==1497 && seen.centers==1);

    setup();
    fc_set_u32(SHOT+PC_FLIGHT_MODE,FC_GUIDANCE_TRACK);
    fc_set_u32(SHOT+PC_FLIGHT_TARGET_ID,74);
    fc_wreckage_motion(73);
    send(FC_ACTOR_TICK_METHOD,16);
    assert(fc_wreckage_tag(FC_ACTOR_LINKED_MODEL,0,0,0)==73);
    assert(fc_get_u32(SHOT+PC_FLIGHT_MODE)==FC_GUIDANCE_STRAIGHT);
    assert(fc_get_u32(SHOT+PC_FLIGHT_SPEED)==128 && fc_get_u16(SHOT+PC_FLIGHT_TIMER)==299);
    assert(seen.end[2]==4096);

    setup();
    seen.field=0x10000;
    fc_set_u8(SHOT+PC_FLIGHT_SUBTYPE,FC_PROJECTILE_FIELD);
    fc_set_u32(SHOT+PC_FLIGHT_MODE,FC_GUIDANCE_TRACK);
    send(FC_ACTOR_TICK_METHOD,1);
    /* Tracking straight ahead has no lateral bank. */
    assert(!fc_wreckage_tag(FC_ACTOR_LINKED_MODEL,0,0,0));
    assert(seen.heights==1 && fc_get_u32(SHOT+PC_FLIGHT_MODE)==FC_GUIDANCE_BIASED);
    assert(fc_get_u32(SHOT+PC_FLIGHT_SPEED)==128 && seen.end[1]==0x10200);

    setup();
    seen.hit=0x100;
    send(FC_ACTOR_TICK_METHOD,5);
    assert(!seen.floors && seen.centers==1 && fc_get_u32(SHOT+PC_ACTOR_Z)==17);
    assert(fc_get_u16(SHOT+PC_ACTOR_HEALTH)==UINT16_MAX);
}
/* Target player two directly or via its model. A positive blink timer
   releases a close lock, but the shot still turns on this tick. */
static void blinking_target(void) {
    enum { OTHER_PLAYER=TEST_RECORD(0xa000), BLINK=804 };
    for (unsigned i=0;i<FC_ROOT_COUNT;i++) {
        uint32_t root=fc_root_q16(fc_reciprocal(i));
        fc_set_u16(ROOTS+2*i,fc_norm_table_entry(root,(int)fc_bit_index(root)-10));
    }
    for (unsigned proxy=0;proxy<=1;proxy++)
    for (int timer=-1;timer<=1;timer++)
    for (unsigned near_target=0;near_target<=1;near_target++) {
        setup();
        fc_set_u32(PC_PLAYER_ACTORS,NEXT_TARGET);
        fc_set_u32(PC_PLAYER_ACTORS+4,TARGET);
        fc_set_u8(NEXT_TARGET+PC_ACTOR_CLASS,FC_CLASS_PLAYER);
        fc_set_u8(TARGET+PC_ACTOR_CLASS,FC_CLASS_PLAYER);
        fc_set_u32(NEXT_TARGET+PC_ACTOR_PLAYER,OTHER_PLAYER);
        fc_set_u32(TARGET+PC_ACTOR_PLAYER,PLAYER);
        fc_set_u16(OTHER_PLAYER+BLINK,timer<=0);
        fc_set_u16(PLAYER+BLINK,(uint16_t)timer);

        uint32_t target=proxy?PROXY:TARGET;
        if (proxy) {
            fc_set_u8(PROXY+PC_ACTOR_CLASS,FC_CLASS_PLAYER_PROXY);
            fc_set_u32(PROXY+PC_PROXY_OWNER,TARGET);
            /* Reading the proxy as a player would use the other timer. */
            fc_set_u32(PROXY+PC_ACTOR_PLAYER,OTHER_PLAYER);
            fc_set_u32(PROXY+PC_ACTOR_ID,76);
        }
        fc_set_u32(target+PC_ACTOR_BOUND_CENTER,near_target?0x2000:0x10000);
        fc_set_u32(target+PC_ACTOR_BOUND_CENTER+4,0x10000);
        fc_set_u32(target+PC_ACTOR_BOUND_CENTER+8,0);
        fc_set_u32(SHOT+PC_FLIGHT_TARGET,target);
        fc_set_u32(SHOT+PC_FLIGHT_TARGET_ID,fc_get_u32(target+PC_ACTOR_ID));
        fc_set_u32(SHOT+PC_FLIGHT_MODE,FC_GUIDANCE_TRACK);
        send(FC_ACTOR_TICK_METHOD,1);
        unsigned release=near_target && timer>0;
        assert(fc_get_u32(SHOT+PC_FLIGHT_MODE)==(release?FC_GUIDANCE_STRAIGHT:FC_GUIDANCE_TRACK));
        assert((int32_t)fc_get_u32(SHOT+PC_FLIGHT_DIRECTION)>0 && (int32_t)seen.end[0]>0);
    }
    fc_set_u32(PC_PLAYER_ACTORS,0);
    fc_set_u32(PC_PLAYER_ACTORS+4,0);
}
static void companions(void) {
    setup();
    fc_set_u8(SHOT+PC_FLIGHT_SUBTYPE,FC_PROJECTILE_SPLIT);
    fc_set_u8(SHOT+PC_FLIGHT_CHILD_EFFECT,12);
    seen.found[0]=TARGET;
    seen.mutate=1;
    send(FC_ACTOR_TICK_METHOD,3);
    assert(seen.launches==3 && seen.effects==3 && seen.codes[2]==14);
    assert(seen.targets[0]==TARGET && seen.targets[1]==NEXT_TARGET && seen.targets[2]==TARGET);
    assert(seen.excluded[1]==NEXT_TARGET && seen.options[2]==101);
    assert(seen.ranges[1]==0 && seen.specs[2][4]==0x2800);
    assert(!seen.rays && seen.centers==1 && fc_get_u16(SHOT+PC_ACTOR_HEALTH)==UINT16_MAX);

    /* A failed launch leaves no child to exclude or use as fallback. */
    setup();
    fc_set_u8(SHOT+PC_FLIGHT_SUBTYPE,FC_PROJECTILE_SPLIT);
    seen.mask=6;
    seen.found[0]=TARGET;
    seen.found[1]=NEXT_TARGET;
    send(FC_ACTOR_TICK_METHOD,1);
    assert(seen.searches==3 && seen.launches==3 && !seen.excluded[1]);
    setup();
    fc_set_u8(SHOT+PC_FLIGHT_SUBTYPE,FC_PROJECTILE_SPLIT);
    seen.mask=6;
    send(FC_ACTOR_TICK_METHOD,1);
    assert(seen.searches==2 && seen.launches==1);
    assert(fc_get_u8(SHOT+PC_FLIGHT_SUBTYPE)==FC_PROJECTILE_CHILD);
}
static void contacts(void) {
    setup();
    assert(send(FC_ACTOR_SIZE_METHOD,0)==252);
    fc_set_u8(SHOT+PC_FLIGHT_SUBTYPE,FC_PROJECTILE_FIELD);
    fc_set_u16(TARGET+PC_ACTOR_HEALTH,5);
    fc_set_u16(TARGET+PC_ACTOR_CONTACT_DAMAGE,7);
    send(FC_HIT_CONTACT,TARGET);
    assert(fc_get_u16(SHOT+PC_ACTOR_HEALTH)==15);
    assert(fc_get_u32(SHOT+PC_FLIGHT_MODE)==FC_GUIDANCE_REACQUIRE);
    fc_set_u16(SHOT+PC_FLIGHT_BLAST,38);
    assert(send(FC_ACTOR_DEATH_METHOD,0)==53);
    assert(seen.events[0]==BLAST && seen.events[1]==COMMON);
    assert(seen.damage==10 && seen.radius==38*256 && seen.owner==SOURCE);
}
int main(void) {
    assert(fc_test_world_begin());
    guidance();
    blinking_target();
    companions();
    contacts();
    fc_game_storage_end();
    return 0;
}

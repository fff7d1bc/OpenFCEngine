/* Run the real weapon loader, loadout, pickup, trigger and shot request
   against synthetic records. Change targets and timers during delivery. */
#include "gameplay/weapons/ammunition.h"
#include "gameplay/weapons/loadout.h"
#include "gameplay/weapons/player_fire.h"
#include "gameplay/weapons/projectile_launch.h"
#include "gameplay/weapons/rewrite_dispatch_layout.h"
#include "gameplay/weapons/rewrite_field_layout.h"
#include "gameplay/weapons/weapon_effects.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "gameplay/combat/native_lock.h"
#include "gameplay/combat/targeting.h"
#include "input/native_action.h"
#include "math/native_vector.h"
#include "platform/records.h"
#include "rendering/models/model_draw.h"
#include "rendering/effects/record_pool.h"
#include "rendering/effects/effect_request.h"
#include "rendering/effects/dome.h"
#include "rendering/view/camera.h"
#include "resources/actor_data.h"
#include "resources/game_pool.h"
#include "resources/descriptor_list.h"
#include "resources/effect_catalogue.h"
#include "audio/game_audio.h"
#include <assert.h>
#include <stdlib.h>

FcRecordPage fc_record_pages[FC_RECORD_PAGES];
static uint32_t ram[0x600000/4];
enum {
    SESSION=0x20000, ACTOR=0x21000, STATE=0x22000, PROXY=0x23000,
    TARGET=0x24000, REPLACEMENT=0x25000, FINAL=0x26000, RESOURCE=0x27000,
    BODY=0x28000, LINKS=0x29000, OTHER=0x2a000, PRIMARY=0x30000, BOOST=0x31000,
    ENTRY=PC_WEAPON_TABLE+4*PC_WEAPON_BYTES, GUN=FC_WEAPON_GUN
};
static unsigned released,lookups,sounds,origins,shots,predictions,directions,areas,specials;
static unsigned latches,locks,empty,drops;
static uint32_t variant,descriptor;
static int replace_target,edit_cost;

static void definition(unsigned kind,unsigned bytes) {
    FcActorResource item={.item=RESOURCE,.definition=BODY-4,.bytes=bytes,.references=LINKS+8,.count=4};
    fc_set_u8(BODY,kind);
    assert(fc_load_actor_data(&item,fc_cact_setup_index(kind)));
}
uint32_t fc_find_descriptor(uint32_t tag,uint32_t id) {
    (void)tag;
    assert(id);
    ++lookups;
    return id;
}
void fc_pool_free(uint32_t item) { assert(item==RESOURCE); ++released; }

void fc_fire_special(uint32_t actor,unsigned slot,uint8_t effect) {
    assert(actor==ACTOR && slot==GUN && effect==81);
    ++specials;
}
void fc_model_socket(uint32_t model,uint32_t slot,void *out) {
    if (model!=PROXY+PC_ACTOR_MODEL) {
        uint32_t ammo=fc_get_u16(pc_ammo(STATE,GUN,FC_AMMO_BOOST));
        if (!ammo) ammo=fc_get_u16(pc_ammo(STATE,GUN,FC_AMMO_PRIMARY));
        assert(model==STATE+376+76*(ammo&1) && !slot);
        ++origins;
    }
    uint32_t *position=out;
    position[0]=10;
    position[1]=20;
    position[2]=30;
}
void fc_sound_event(uint32_t event,uint32_t actor) {
    assert(actor==ACTOR);
    if (event==13) { ++empty; return; }
    assert(event==(descriptor==BOOST?72u:71u));
    ++sounds;
    fc_set_u32(STATE+PC_PLAYER_TARGET,replace_target?REPLACEMENT:0);
}
int fc_area_effect(uint32_t actor,uint32_t amount,uint32_t selected) {
    assert(actor==ACTOR && amount==variant+12 && selected==variant);
    ++areas;
    return 0; /* A rejected area request has already played its sound. */
}
int fc_normalize(FcVector *direction,const volatile uint16_t *table) {
    (void)table;
    assert(!replace_target && direction->x==90 && direction->y==180 && direction->z==270);
    ++directions;
    return 0;
}
void fc_lead_point(const volatile uint32_t origin[3],volatile uint32_t out[3],
                   uint32_t speed,uint32_t reach,const volatile uint32_t target[3],
                   const volatile uint32_t direction[3],uint32_t motion) {
    /* Snapshot from TARGET, prediction from REPLACEMENT and a third
       pointer when the moving request finally publishes its target. */
    assert(origin[0]==10 && origin[1]==20 && origin[2]==30 && !speed && !reach);
    assert(replace_target && target[0]==100 && target[1]==200 && target[2]==300);
    assert(direction==fc_game_pointer(REPLACEMENT+PC_MOTION_DIRECTION) && motion==77);
    ++predictions;
    out[0]=1;
    out[1]=2;
    out[2]=3;
    fc_set_u32(STATE+PC_PLAYER_TARGET,FINAL);
}
FcShotSpec fc_shot_spec(uint32_t amount) {
    assert(amount==variant+12);
    return (FcShotSpec){.amount=81};
}
uint32_t fc_launch_shot(const FcShotLaunch *shot) {
    assert(shot->spec.amount==81 && shot->model==fc_get_u32(descriptor) && shot->source==PROXY);
    assert(shot->target==(replace_target?FINAL:0) && shot->subtype==(replace_target?2:1));
    for (unsigned i=0;i<3;i++) assert(shot->direction[i]==(i+1)*(replace_target?1u:90u));
    ++shots;
    if (edit_cost) {
        /* The count was sampled by the trigger. Timers are still live. */
        fc_set_u16(pc_ammo(STATE,GUN,FC_AMMO_BOOST),12);
        fc_set_u16(variant+PC_VARIANT_INTERVAL,89);
        fc_set_u32(pc_weapon_cooldown(STATE,GUN),5);
    }
    return 0;
}

void fc_sample_latch(uint32_t buttons,uint32_t latch) {
    static const unsigned offsets[]={0x3c,0x34,0x4c};
    assert(latches<3 && latch==STATE+offsets[latches]);
    assert(buttons==(latches?latches:FC_PLAYER_GUN|FC_PLAYER_HEAVY));
    fc_set_u32(STATE+PC_PLAYER_ACTIONS,++latches);
}
void fc_acquire_target(uint32_t actor,uint8_t automatic) {
    assert(actor==ACTOR && automatic==FC_LOCK_CYCLE && latches==3 && !empty);
    ++locks;
}
static void controls(void) {
    fc_set_u8(STATE+PC_PLAYER_SUPPRESS_INPUT,1);
    fc_fire_player_weapons(ACTOR);
    assert(!latches && !locks);
    fc_set_u8(STATE+PC_PLAYER_SUPPRESS_INPUT,0);
    fc_set_u32(STATE+PC_PLAYER_ACTIONS,FC_PLAYER_GUN|FC_PLAYER_HEAVY);
    for (unsigned slot=0;slot<3;slot++) {
        fc_set_u16(pc_ammo(STATE,slot,FC_AMMO_BOOST),0);
        fc_set_u16(pc_ammo(STATE,slot,FC_AMMO_PRIMARY),0);
        fc_set_u32(pc_weapon_cooldown(STATE,slot),0);
    }
    fc_fire_player_weapons(ACTOR);
    assert(latches==3 && locks==1 && empty==3);

    /* A pending mine takes priority over cooldown, but only live peers
       of the same class and actor number retire. */
    fc_set_u32(pc_weapon_cooldown(STATE,FC_WEAPON_SPECIAL),1);
    fc_set_u32(STATE+PC_WEAPON_PENDING,TARGET);
    fc_set_u32(STATE+PC_WEAPON_GENERATION,17);
    fc_set_u32(PC_ACTOR_HEAD,TARGET);
    static const uint32_t peers[]={TARGET,REPLACEMENT,FINAL,OTHER};
    for (unsigned i=0;i<4;i++) {
        uint32_t peer=peers[i];
        fc_set_u32(peer+PC_ACTOR_NEXT,i<3?peers[i+1]:0);
        fc_set_u8(peer+PC_ACTOR_CLASS,i==2?FC_CLASS_SHOT:FC_CLASS_MINE);
        fc_set_u16(peer+PC_ACTOR_NUMBER,i==3?23:22);
        fc_set_u32(peer+PC_ACTOR_ID,i==1?0:17+i);
        fc_set_u32(peer+PC_MINE_REMAINING,93);
    }
    /* A replacement can share the scripted number and low ID bits.
       Forget the old key without retiring the new mine or its peers. */
    fc_set_u32(TARGET+PC_ACTOR_ID,0x10000+17);
    fc_trigger_weapon(ACTOR,FC_WEAPON_SPECIAL);
    assert(!fc_get_u32(STATE+PC_WEAPON_PENDING) && fc_get_u32(STATE+PC_WEAPON_GENERATION)==17);
    for (unsigned i=0;i<4;i++) assert(fc_get_u32(peers[i]+PC_MINE_REMAINING)==93);
    assert(!fc_get_u16(FINAL+PC_ACTOR_HEALTH) && empty==3);
    fc_set_u32(STATE+PC_WEAPON_PENDING,TARGET);
    fc_set_u32(STATE+PC_WEAPON_GENERATION,0x10000+17);
    fc_trigger_weapon(ACTOR,FC_WEAPON_SPECIAL);
    assert(!fc_get_u32(STATE+PC_WEAPON_PENDING) && !fc_get_u32(TARGET+PC_MINE_REMAINING));
    for (unsigned i=1;i<4;i++) assert(fc_get_u32(peers[i]+PC_MINE_REMAINING)==93);
    assert(!fc_get_u16(FINAL+PC_ACTOR_HEALTH) && empty==3);
}

uint32_t fc_pool_alloc(uint32_t n,uint32_t k) { (void)n;(void)k;abort(); }
int fc_create_record_pool(uint32_t p,uint32_t s,unsigned n) { (void)p;(void)s;(void)n;abort(); }
void fc_release_record_pool(uint32_t p) { (void)p;abort(); }
void fc_return_record(uint32_t p,uint32_t a,uint32_t b) { (void)p;(void)a;(void)b;abort(); }
uint32_t fc_create_dome(int16_t size,uint8_t mode) { (void)size;(void)mode;abort(); }
void fc_release_dome(uint32_t dome) { (void)dome;abort(); }
int fc_reject_actor_resource(uint32_t item,const char *reason) { (void)item;(void)reason;abort(); }
uint32_t fc_random_primary(void) { abort(); }
void fc_insert_permanent_sprite(uint32_t row) { (void)row;abort(); }
int fc_register_effect(uint32_t item,unsigned size,uint32_t bank) { (void)item;(void)size;(void)bank;abort(); }
int fc_register_aggregate(uint32_t item) { (void)item;abort(); }
uint32_t fc_region_layer(int8_t selector) { (void)selector;abort(); }
int fc_create_prop(const void *d,uint32_t m,uint32_t t,uint32_t p) { (void)d;(void)m;(void)t;(void)p;abort(); }
uint32_t fc_ranked_floor(const volatile uint32_t p[3],int32_t rank) { (void)p;(void)rank;abort(); }
uint32_t fc_request_effect(uint32_t a,uint32_t b,const void *p,uint32_t c,uint32_t d) {
    (void)a;(void)b;(void)p;(void)c;(void)d;abort();
}
void fc_high_arc(uint32_t speed,volatile uint32_t out[3],const volatile uint32_t o[3],
                 const volatile uint32_t p[3],uint32_t gravity) {
    (void)speed;(void)out;(void)o;(void)p;(void)gravity;abort();
}
uint32_t fc_launch_mine(const FcFieldLaunch *l,const volatile uint32_t v[3],int a) {
    assert(l->source==PROXY && !v && !a);
    ++drops;
    return 0;
}
uint32_t fc_launch_split(const FcFieldLaunch *l,uint32_t t,const volatile uint32_t p[3],uint8_t s,uint8_t e) {
    (void)l;(void)t;(void)p;(void)s;(void)e;abort();
}
uint32_t fc_launch_burst(const FcFieldLaunch *l) { (void)l;abort(); }
void fc_shot_flash(uint32_t a,uint32_t b) { (void)a;(void)b;abort(); }
void fc_shot_chain(uint32_t a,uint32_t t,uint32_t m,uint8_t s,uint32_t b) {
    (void)a;(void)t;(void)m;(void)s;(void)b;abort();
}

static void load(void) {
    const unsigned ids[]={8,6,9,15,42,42,77};
    uint32_t primary=BODY+16+4,boost=BODY+16+36;
    fc_set_u8(primary+PC_VARIANT_KIND,1);
    fc_set_u8(boost+PC_VARIANT_KIND,2);
    fc_set_u16(primary+PC_VARIANT_START,9);
    fc_set_u16(boost+PC_VARIANT_CAPACITY,2);
    fc_set_u8(primary+PC_VARIANT_BURST,3);
    fc_set_u8(boost+PC_VARIANT_BURST,2);
    fc_set_u16(primary+PC_VARIANT_RELOAD,1);
    fc_set_u16(primary+PC_VARIANT_INTERVAL,2);
    fc_set_u16(boost+PC_VARIANT_RELOAD,4);
    fc_set_u16(boost+PC_VARIANT_INTERVAL,3);
    fc_set_u8(primary+PC_VARIANT_SOUND,71);
    fc_set_u8(boost+PC_VARIANT_SOUND,72);
    fc_set_u32(LINKS+16,PRIMARY);
    fc_set_u32(LINKS+24,0x111);
    fc_set_u32(LINKS+32,0x222);
    fc_set_u32(LINKS+40,BOOST);
    fc_set_u32(PRIMARY,501);
    fc_set_u32(BOOST,502);
    for (unsigned i=0;i<7;++i) {
        fc_set_u8(BODY+16,ids[i]);
        definition(99,88);
    }
    assert(released==7 && fc_get_u32(PC_WEAPON_COUNT)==6);
    assert(lookups==24);
    assert(fc_get_u16(ENTRY+4+8)==18 && fc_get_u16(ENTRY+4+10)==37);
    assert(fc_get_u16(ENTRY+36+8)==75 && fc_get_u16(ENTRY+36+10)==56);
    assert(fc_get_u32(ENTRY+68)==PRIMARY && fc_get_u32(ENTRY+72)==0x111);
    assert(fc_get_u32(ENTRY+76)==0x222 && fc_get_u32(ENTRY+80)==BOOST);
    assert(!fc_weapon_definition(77));
    assert(fc_weapon_definition(42)==ENTRY); /* First matching menu ID, distinct from either kind. */
    fc_set_u32(PC_SESSION,SESSION);
    fc_set_u32(ACTOR+PC_ACTOR_PLAYER,STATE);
    fc_set_u32(ACTOR+PC_ACTOR_PROXY,PROXY);
    fc_set_u32(TARGET+PC_ACTOR_BOUND_CENTER,100);
    fc_set_u32(TARGET+PC_ACTOR_BOUND_CENTER+4,200);
    fc_set_u32(TARGET+PC_ACTOR_BOUND_CENTER+8,300);
    fc_set_u32(REPLACEMENT+PC_MOTION_SPEED,77);
    fc_set_u8(pc_weapon_id(STATE,GUN),42);
    fc_set_u8(pc_weapon_id(STATE,FC_WEAPON_HEAVY),8);
    fc_set_u8(pc_weapon_id(STATE,FC_WEAPON_SPECIAL),6);
    assert(fc_load_player_ammo(ACTOR));
}
static void check(unsigned primary,unsigned boost,unsigned burst,unsigned delay) {
    assert(fc_get_u16(pc_ammo(STATE,GUN,FC_AMMO_PRIMARY))==primary);
    assert(fc_get_u16(pc_ammo(STATE,GUN,FC_AMMO_BOOST))==boost);
    assert(fc_get_u8(pc_weapon_burst(STATE,GUN))==burst);
    assert(fc_get_u32(pc_weapon_cooldown(STATE,GUN))==delay);
    assert(fc_get_u32(ENTRY+68)==(boost?BOOST:PRIMARY) && fc_get_u32(ENTRY+80)==(boost?PRIMARY:BOOST));
    assert(fc_get_u32(ENTRY+72)==0x111 && fc_get_u32(ENTRY+76)==0x222);
    assert(fc_get_u16(pc_ammo(STATE,FC_WEAPON_HEAVY,FC_AMMO_PRIMARY))==9);
    assert(!fc_get_u16(pc_ammo(STATE,FC_WEAPON_HEAVY,FC_AMMO_BOOST)));
    assert(fc_get_u8(pc_weapon_burst(STATE,FC_WEAPON_HEAVY))==3);
}
static void pickups(void) {
    /* The second player's option applies to any nonzero side. */
    fc_set_u16(ENTRY+4+PC_VARIANT_CAPACITY,145);
    fc_set_u32(SESSION+PC_SESSION_OPTION_ONE,FC_AMMO_QUARTER);
    fc_set_u32(SESSION+PC_SESSION_OPTION_TWO,FC_AMMO_HALF);
    fc_set_u8(STATE+PC_PLAYER_INDEX,0xff);
    assert(!fc_refill_slot(ACTOR,GUN,-1));
    check(217,0,2,37);
    assert(!fc_get_u16(pc_ammo(OTHER,GUN,FC_AMMO_PRIMARY)));
    fc_set_u8(STATE+PC_PLAYER_INDEX,0);
    assert(fc_refill_slot(ACTOR,GUN,-1));
    check(217,0,2,37); /* Already over the first player's limit. */
    fc_set_u16(pc_ammo(STATE,GUN,FC_AMMO_PRIMARY),180);
    assert(!fc_refill_slot(ACTOR,GUN,3));
    check(181,0,2,37);

    fc_set_u16(ENTRY+36+PC_VARIANT_CAPACITY,8);
    fc_boost_slot(ACTOR,GUN);
    check(181,10,2,37);
    fc_set_u8(pc_weapon_burst(STATE,GUN),1);
    fc_set_u8(STATE+PC_PLAYER_INDEX,0xff);
    fc_boost_slot(ACTOR,GUN);
    check(181,12,1,37); /* Topping up keeps the burst and descriptors. */
    assert(!fc_get_u16(pc_ammo(OTHER,GUN,FC_AMMO_BOOST)));
    fc_set_u8(STATE+PC_PLAYER_INDEX,0);

    /* Capacity stays at 37500 for the comparison. The stored subtotal
       wraps to a negative signed halfword before the clamp. */
    fc_set_u16(ENTRY+4+PC_VARIANT_CAPACITY,30000);
    assert(!fc_refill_slot(ACTOR,GUN,40000));
    check(40181,12,1,37);
}
static void fire(int replace) {
    replace_target=replace;
    int boosted=fc_get_u16(pc_ammo(STATE,GUN,FC_AMMO_BOOST))!=0;
    variant=ENTRY+(boosted?36:4);
    descriptor=boosted?BOOST:PRIMARY;
    fc_set_u32(STATE+PC_PLAYER_TARGET,TARGET);
    fc_set_u32(pc_weapon_cooldown(STATE,GUN),0);
    fc_trigger_weapon(ACTOR,GUN);
}
/* Class 98 uses one timing pair, a common shot and four resource slots.
   The offsets here are independent witnesses for the in-place conversion. */
static void actor_fire(void) {
    uint32_t file=BODY+16;
    fc_set_u8(file,4);
    fc_set_u16(file+8,32);
    fc_set_u16(file+10,3);
    fc_set_u16(file+12,200);
    fc_set_u16(file+18,(uint16_t)-601);
    fc_set_u16(file+20,450);
    fc_set_u16(file+22,91);
    fc_set_u16(file+24,(uint16_t)-218);
    fc_set_u32(file+28,0x12345678);
    fc_set_u32(LINKS+24,0);
    fc_set_u32(PC_CADENCE_CONFIG_COUNT,2);
    uint32_t row=PC_CADENCE_CONFIGS+2*48;
    fc_set_u32(row+36,UINT32_MAX);
    fc_set_u32(row+48,0xfedcba98);
    definition(98,52);
    assert(released==8 && lookups==27);
    assert(fc_get_u32(PC_CADENCE_CONFIG_COUNT)==3 && fc_get_u8(row)==4);
    assert(fc_get_u16(row+8)==601 && fc_get_u16(row+10)==56);
    assert(fc_get_u16(row+12)==200 && (int16_t)fc_get_u16(row+18)==-2);
    assert(fc_get_u16(row+20)==384 && fc_get_u16(row+22)==91 && (int16_t)fc_get_u16(row+24)==-4096);
    assert(fc_get_u32(row+28)==0x12345678);
    assert(fc_get_u32(row+32)==PRIMARY && !fc_get_u32(row+36));
    assert(fc_get_u32(row+40)==0x222 && fc_get_u32(row+44)==BOOST);
    assert(fc_get_u32(row+48)==0xfedcba98 && !fc_get_u32(PC_WEAPON_COUNT));
}

int main(void) {
    for (unsigned i=0;i<sizeof ram/65536;i++)
        fc_record_pages[i]=(FcRecordPage){(uint8_t*)ram+65536*i,sizeof ram-65536*i};
    load();
    check(9,0,3,0);
    fc_boost_slot(ACTOR,GUN);
    check(9,2,2,0);
    /* The live roster changes between attempts. Nine free slots block a
       shot even when the total capacity is well above the reserve. */
    fc_set_u32(PC_ACTIVE_COUNT,191);
    fc_set_u32(0x50e424,200);
    fire(0);
    check(9,2,2,0);
    assert(origins==0 && !sounds);
    fc_set_u32(PC_ACTIVE_COUNT,190);
    fc_set_u8(ENTRY+36,13);
    fire(0);
    check(9,2,2,0);
    assert(areas==1 && sounds==1 && !shots);

    fc_set_u8(ENTRY+36,2);
    fire(0);
    check(9,1,1,56);
    fc_trigger_weapon(ACTOR,GUN);
    check(9,1,1,56);
    assert(origins==2 && shots==1 && directions==1);
    fc_set_u32(PC_ACTIVE_LIMIT,199);
    fire(1);
    check(9,1,1,0); /* Rejected with the final round ready. */
    assert(origins==2 && shots==1 && !predictions);
    fc_set_u32(PC_ACTIVE_LIMIT,200);
    fire(1);
    check(9,0,3,75); /* Boosted reload paid, primary burst restored. */
    assert(predictions==1 && shots==2);
    fire(0);
    check(8,0,2,37);
    fire(0);
    check(7,0,1,37);
    fire(0);
    check(6,0,3,18);

    /* With one boosted round and two shots left, use the boosted
       interval. The callback changes both the interval and cooldown. */
    fc_set_u16(ENTRY+36+PC_VARIANT_CAPACITY,1);
    fc_boost_slot(ACTOR,GUN);
    check(6,1,2,18);
    edit_cost=1;
    fire(0);
    check(6,0,3,94);
    assert(shots==6 && directions==5 && predictions==1);
    fc_set_u8(ENTRY+4,14);
    fc_set_u8(ENTRY+4+PC_VARIANT_SPECIAL,81);
    fire(0);
    check(5,0,2,37);
    assert(specials==1 && origins==7);

    pickups();
    fc_set_u16(pc_ammo(STATE,GUN,FC_AMMO_BOOST),2);
    fc_set_u8(ENTRY+36,8);
    fire(0);
    assert(drops==1);
    controls();
    /* The visit reset itself is covered by mission_data_test. */
    fc_set_u32(PC_WEAPON_COUNT,0);
    assert(!fc_weapon_definition(42));
    actor_fire();
    return 0;
}

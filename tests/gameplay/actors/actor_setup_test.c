/* A class 33 mount can initialize several children before it reaches
   the roster. A live paid order can also change across allocation. */
#include <assert.h>
#include <stdlib.h>
#include "gameplay/actors/actor_factory.h"
#include "gameplay/actors/actor_identity.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/native_schedsvc.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/physics/model_contact.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "platform/records.h"
#include "rendering/effects/actor_effects.h"
#include "resources/actor_data.h"
#include "resources/game_pool.h"
#include "resources/level_terrain.h"

enum {
    ITEM=0x10000,DEFINITION=0x10105,REFERENCES=0x10200,ORDER=0x10300,
    MOUNT=0x11000,EXTRA=0x11200,BASE=0x11400,ORDERED=0x11600
};
static uint8_t arena[65536],world[65536],roster[65536],game[65536];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={
    [1]={arena,sizeof arena},[0x4a]={world,sizeof world},[0x50]={roster,sizeof roster},
    [0x51]={game,sizeof game}
};
static unsigned allocated,rejected,specialized,fields,freed;
static int malformed,no_table;
void fc_build_flight_field(void) {
    assert(fc_get_u32(0x4a2910)==0x76543200);
    ++fields;
}
int fc_read_actor_resource(uint32_t item,FcActorResource *out) {
    assert(item==ITEM && fields==1);
    *out=(FcActorResource){.item=item,.definition=DEFINITION,.references=no_table?0:REFERENCES};
    return !malformed;
}
int fc_reject_actor_resource(uint32_t item,const char *reason) {
    assert(item==ITEM && *reason && !allocated);
    ++rejected;
    return 0;
}
int fc_load_actor_data(const FcActorResource *actor,unsigned index) {
    assert(index==9 && actor->item==ITEM && !allocated);
    ++specialized;
    return 1;
}
uint32_t fc_resolve_actor_references(const FcActorResource *actor) {
    assert(actor->references==REFERENCES && !allocated);
    fc_set_u8(DEFINITION+4,33);
    return REFERENCES+4;
}
uint32_t fc_pool_alloc(uint32_t bytes,uint32_t kind) {
    assert(bytes==512 && kind==3 && allocated<4);
    if (allocated==3) {
        fc_set_u32(ORDER,FC_ACTOR_SQUAD);
        fc_set_u32(ORDER+4,REFERENCES+24);
    }
    return MOUNT+512*allocated++;
}
void fc_pool_free(uint32_t item) {
    assert(item==ITEM && fc_get_u32(ITEM+4)==71);
    assert(fc_get_u32(PC_ACTOR_TAIL)==MOUNT);
    ++freed;
}

uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    if (message.method==FC_ACTOR_SIZE_METHOD) {
        assert(!message.actor && !message.argument && !message.request && !message.setup);
        assert(target==(allocated<2?FC_ACTOR_AIMING:allocated==2?FC_ACTOR_LINKED_MODEL:FC_ACTOR_CARRIER));
        return 512;
    }
    uint32_t actor=message.actor;
    assert(message.method==FC_ACTOR_INIT_METHOD && !message.extra);
    assert(fc_get_u32(actor+PC_ACTOR_ID)==allocated);
    assert(fc_get_u32(actor+PC_ACTOR_METHOD)==target);
    if (actor==ORDERED) {
        assert(target==FC_ACTOR_SQUAD && message.argument==ORDER && !message.setup && !message.request);
        assert(fc_actor_references(message)==REFERENCES+24 && fc_actor_hooks(message)==ITEM);
        assert(!(fc_get_u32(actor+PC_ACTOR_FLAGS)&FC_ACTOR_ORDERED));
        fc_set_u32(actor+PC_ACTOR_ID,90);
    } else if (actor==BASE) {
        assert(target==FC_ACTOR_LINKED_MODEL && !message.setup && !message.argument);
        assert(message.request->link.definition==DEFINITION && message.request->link.model_slot==22);
        assert(!fc_get_u32(PC_ACTOR_HEAD));
    } else {
        assert(target==FC_ACTOR_AIMING && !message.request && !message.argument);
        assert(fc_actor_definition(message)==DEFINITION && fc_actor_hooks(message)==ITEM);
        assert(fc_actor_references(message)==REFERENCES+4 && fc_get_u32(ITEM)==REFERENCES+4);
        assert(!fc_get_u32(ITEM+8));
        if (actor==MOUNT) {
            assert(fc_get_u8(DEFINITION+4)==33);
            fc_set_u8(DEFINITION+4,6);
            assert(fc_create_setup_actor(message.setup)==EXTRA);
            assert(fc_get_u32(PC_ACTOR_HEAD)==BASE && fc_get_u32(PC_ACTOR_TAIL)==EXTRA);
            assert(fc_actor_definition(message)==DEFINITION && fc_actor_hooks(message)==ITEM);
            assert(fc_get_u32(BASE+PC_ACTOR_NEXT)==EXTRA && !fc_get_u32(EXTRA+PC_ACTOR_NEXT));
            fc_set_u32(actor+PC_ACTOR_ID,71);
        } else {
            assert(actor==EXTRA && fc_get_u8(DEFINITION+4)==6);
            FcActorRequest local={.target=FC_ACTOR_LINKED_MODEL,.link={DEFINITION,22,0}};
            assert(fc_create_local_actor(&local)==BASE);
        }
    }
    return 0;
}

uint32_t fc_model_overlap(uint32_t first,uint32_t second) { (void)first; (void)second; abort(); }
void fc_publish_injury_effects(uint32_t actor,uint16_t channels) { (void)actor; (void)channels; abort(); }
void fc_retire_actor(uint32_t actor) { (void)actor; abort(); }
uint32_t fc_run_expression(uint32_t program,uint32_t event,uint32_t initial,uint32_t owner) {
    (void)program; (void)event; (void)initial; (void)owner; abort();
}

static void radar_pulse(void) {
    /* Only the three animated entries change between adjacent markers. */
    fc_set_u32(0x511ee4,0);
    fc_set_u32(0x50e3c0,0x11223344);
    fc_set_u32(0x50e3d0,0x55667788);
    fc_publish_actor_palette();
    assert(fc_get_u32(0x50e3c0)==0x11223344 && fc_get_u32(0x50e3d0)==0x55667788);
    assert(fc_get_u32(0x50e3c4)==0x4000 && fc_get_u32(0x50e3c8)==0x40202000);
    assert(fc_get_u32(0x50e3cc)==0x400000);
}

static void retained_links(void) {
    /* No actor or saved-ID record is mapped on page zero. */
    assert(fc_actor_link(0,0)==FC_ACTOR_LINK_EMPTY);
    assert(fc_actor_link_id(0,0)==FC_ACTOR_LINK_EMPTY);
    /* The link compares identities independently of roster membership. */
    fc_set_u32(ORDERED+PC_ACTOR_ID,0);
    assert(fc_actor_link_id(ORDERED,0)==FC_ACTOR_LINK_MATCH);
    uint32_t key=REFERENCES+4,id=REFERENCES;
    const uint32_t tags[]={0xabcd0123u,0xcafe1234u};
    for (unsigned i=0;i<sizeof tags/sizeof *tags;i++) {
        fc_set_u32(ORDERED+PC_ACTOR_ID,tags[i]);
        fc_store_actor_link(key,id,ORDERED);
        assert(fc_get_u32(key)==ORDERED && fc_get_u32(id)==tags[i]);
        assert(fc_actor_link(ORDERED,id)==FC_ACTOR_LINK_MATCH);
        for (unsigned bit=0;bit<32;bit++) {
            fc_set_u32(ORDERED+PC_ACTOR_ID,tags[i]^(1u<<bit));
            assert(fc_actor_link(ORDERED,id)==FC_ACTOR_LINK_STALE);
        }
        fc_store_actor_link(key,id,0);
        assert(!fc_get_u32(key) && fc_get_u32(id)==tags[i]);
    }

    /* Key publication can itself change the ID before it is sampled. */
    fc_store_actor_link(ORDERED+PC_ACTOR_ID,id,ORDERED);
    assert(fc_get_u32(id)==ORDERED);
}

/* A 14 by 16 map with a four-section border has 52 by 60 contact
   cells. Assault trims 12 cells on both sides but only 16 rows total. */
static void assault_contacts(void) {
    enum { SESSION=0x12000, GRID=0x12200, CELLS=0x13000, USED=28*44 };
    fc_set_u32(0x511f80,SESSION);
    fc_set_u32(SESSION+92,1);
    fc_set_u32(0x511f50,1);
    fc_set_u32(0x4a31ac,GRID);
    fc_set_u32(GRID+24,4);
    fc_set_u32(0x4a3038,52);
    fc_set_u32(0x4a303c,60);
    fc_set_u32(0x4a31b0,CELLS);
    memset(fc_game_pointer(CELLS),0x6a,52*60);
    fc_prepare_contacts();
    assert(fc_get_u32(0x4a3028)==12 && fc_get_u32(0x4a302c)==12);
    assert(fc_get_u32(0x4a3030)==28 && fc_get_u32(0x4a3034)==44);
    assert(fc_get_u32(0x4a3038)==52 && fc_get_u32(0x4a303c)==60);
    for (unsigned i=0;i<52*60;i++) assert(fc_get_u8(CELLS+i)==(i<USED?0:0x6a));
}

int main(void) {
    radar_pulse();
    assault_contacts();
    fc_set_u32(0x4a2910,0x76543201);
    malformed=1;
    assert(!fc_setup_actor(ITEM) && rejected==1);
    malformed=0;
    no_table=1;
    assert(!fc_setup_actor(ITEM) && rejected==2);
    fc_set_u8(DEFINITION+4,96);
    assert(fc_setup_actor(ITEM) && specialized==1);
    no_table=0;
    fc_set_u8(DEFINITION+4,FC_CLASS_PLAYER);
    fc_set_u32(ITEM+8,UINT32_MAX);
    assert(fc_setup_actor(ITEM) && allocated==3 && freed==1);
    assert(fc_get_u32(EXTRA+PC_ACTOR_NEXT)==MOUNT && !fc_get_u32(MOUNT+PC_ACTOR_NEXT));
    fc_set_u32(ORDER,FC_ACTOR_CARRIER);
    fc_set_u32(ORDER+12,ITEM);
    assert(fc_create_ordered_actor(ORDER)==90 && allocated==4);
    assert(fc_get_u32(ORDERED+PC_ACTOR_FLAGS)&FC_ACTOR_ORDERED);
    assert(fc_get_u32(MOUNT+PC_ACTOR_NEXT)==ORDERED && fc_get_u32(PC_ACTOR_TAIL)==ORDERED);
    retained_links();
    return 0;
}

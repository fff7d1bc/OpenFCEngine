/* A class 33 mount can initialize several children before it reaches
   the roster. A live paid order can also change across allocation. */
#include "record_setup.h"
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
#include "actor_setup.h"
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
static unsigned allocated,specialized,fields,freed;
enum { HEADER=DEFINITION-8, LINKS=REFERENCES-4, CHUNK_BYTES=LINKS-HEADER };

void fc_test_build_flight_field(void) {
    assert(fc_get_u32(0x4a2910)==0x76543200);
    ++fields;
}

int fc_test_actor_data(uint32_t actor_class,const FcActorResource *actor) {
    assert(actor_class==96 && actor->item==ITEM && !allocated && !actor->references);
    ++specialized;
    return 1;
}

void fc_test_actor_references(uint32_t definition,uint32_t references) {
    assert(definition==DEFINITION && references==REFERENCES+4 && !allocated);
    assert(fc_get_u32(references)==2 && !fc_get_u32(references+8));
    assert(!fc_get_u32(references+16));
    /* Route the subsequent request by the live class, even if it changed
       while a fixture was inspecting the resolved references. */
    assert(fc_get_u8(definition+4)==FC_CLASS_PLAYER);
    fc_set_u8(definition+4,33);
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
    assert(item==ITEM && fields==1);
    if (allocated) {
        assert(fc_get_u32(ITEM+4)==71);
        assert(fc_test_last_actor()==MOUNT);
    }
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
            assert(fc_get_u32(PC_ACTOR_HEAD)==BASE && fc_test_last_actor()==EXTRA);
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

void fc_publish_injury_effects(uint32_t actor,uint16_t channels) { (void)actor; (void)channels; abort(); }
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
    assert(fc_get_u32(0x4a3038)==52 && fc_get_u32(0x4a303c)==60);
    for (unsigned i=0;i<52*60;i++) assert(fc_get_u8(CELLS+i)==(i<USED?0:0x6a));
}

int main(void) {
    /* Runtime children need their own owner, part or wreck payload.
       A loader setup must fail before size dispatch or ID issuance.
       The first valid nested construction below still starts at ID 1. */
    const enum FcActorHandler runtime[]={
        FC_ACTOR_PLAYER_PROXY,FC_ACTOR_COMPOUND_PART,FC_ACTOR_REMAINS
    };
    for (unsigned i=0;i<sizeof runtime/sizeof *runtime;i++) {
        const FcActorSetup invalid={.target=runtime[i]};
        assert(!fc_create_setup_actor(&invalid));
        assert(!allocated && !fc_get_u32(PC_ACTOR_HEAD));
    }
    radar_pulse();
    assault_contacts();
    fc_set_u32(0x4a2910,0x76543201);
    /* The tACT header is deliberately unaligned. Partial and missing
       tables reject before construction. A setup-only prop has no table. */
    fc_set_u32(ITEM,HEADER);
    fc_set_u32(ITEM+28,7);
    fc_set_u32(ITEM+32,CHUNK_BYTES-1);
    fc_set_u32(HEADER,0x74414354);
    fc_set_u32(HEADER+4,CHUNK_BYTES);
    fc_set_u32(HEADER+8,7);
    assert(!fc_setup_actor(ITEM) && fields==1 && !allocated && !specialized && freed==1);
    fc_set_u32(ITEM+32,CHUNK_BYTES);
    assert(!fc_setup_actor(ITEM) && fields==1 && !allocated && !specialized && freed==2);
    fc_set_u8(DEFINITION+4,96);
    assert(fc_setup_actor(ITEM) && specialized==1 && freed==3);
    fc_set_u32(ITEM+32,CHUNK_BYTES+28);
    fc_set_u32(LINKS,0x6152534c);
    fc_set_u32(LINKS+4,28);
    fc_set_u32(LINKS+8,7);
    fc_set_u32(LINKS+16,42);
    fc_set_u8(DEFINITION+4,FC_CLASS_PLAYER);
    fc_set_u32(ITEM+8,UINT32_MAX);
    assert(fc_setup_actor(ITEM) && allocated==3 && freed==4 && fields==1);
    assert(fc_get_u32(EXTRA+PC_ACTOR_NEXT)==MOUNT && !fc_get_u32(MOUNT+PC_ACTOR_NEXT));
    fc_set_u32(ORDER,FC_ACTOR_CARRIER);
    fc_set_u32(ORDER+12,ITEM);
    assert(fc_create_ordered_actor(ORDER)==90 && allocated==4);
    assert(fc_get_u32(ORDERED+PC_ACTOR_FLAGS)&FC_ACTOR_ORDERED);
    assert(fc_get_u32(MOUNT+PC_ACTOR_NEXT)==ORDERED && fc_test_last_actor()==ORDERED);
    retained_links();
    return 0;
}

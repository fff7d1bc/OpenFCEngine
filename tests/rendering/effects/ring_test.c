/* Damage can spawn another effect before the outer ring has finished
   moving. Both traversals must retain their own current ring. */
#include "record_setup.h"
#include "rendering/effects/effect_callbacks.h"
#include "rendering/effects/rewrite_dome_layout.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "wave_queries.h"
#include "platform/records.h"
#include "resources/game_pool.h"
#include <assert.h>

void fc_update_rings(uint32_t first,uint32_t elapsed);

enum { FIRST=TEST_RECORD(0x5000), SECOND=TEST_RECORD(0x5100), NESTED=TEST_RECORD(0x5200), DEF=TEST_RECORD(0x7000), MESH=TEST_RECORD(0x8000) };
uint32_t fc_create_ring(uint32_t definition);
static uint32_t next;
static unsigned hits,released,allocations;
uint32_t fc_pool_alloc(uint32_t bytes,uint32_t kind) {
    assert(kind==1);
    if (bytes==160) return next;
    static const unsigned sizes[]={PC_DOME_BYTES,8*13,5*8};
    assert(allocations<3 && bytes==sizes[allocations]);
    return MESH+256*allocations++;
}
void fc_pool_free(uint32_t key) {
    static const uint32_t order[]={MESH+256,MESH+512,MESH,FIRST};
    assert(released<4 && key==order[released++]);
}
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    (void)target;
    (void)message;
    assert(0);
    return 0;
}
static void create(uint32_t ring,unsigned power,unsigned radius) {
    uint32_t def=DEF+(ring-FIRST);
    fc_set_u16(def+64,13);
    fc_set_u16(def+46,power);
    fc_set_u16(def+52,4096);
    fc_set_u16(def+56,116);
    fc_set_u16(def+76,radius);
    fc_set_u16(def+82,ring==FIRST?64:0);
    next=ring;
    assert(fc_create_ring(def)==ring);
    assert(fc_get_u16(def+64)==8);
    fc_set_u32(ring+PC_FX_DEFINITION,def);
    assert(fc_ring_effect((FcEffectMessage){.owner=ring,.method=FC_FX_METHOD_START}));
}

void fc_ring_damage(const volatile uint32_t point[3],uint32_t power,uint32_t radius,
                    uint32_t inner,uint32_t owner,uint8_t planes) {
    (void)point;
    ++hits;
    assert(!owner && planes==(hits==1?2:0));
    if (hits==1) {
        assert(power==7 && radius==(116<<4) && inner==(100<<4));
        create(NESTED,10,20);
        fc_update_rings(NESTED,3);
        /* The outer traversal must follow the changed link after damage. */
        fc_set_u32(FIRST+PC_FX_NEXT,SECOND);
    } else if (hits==2) {
        assert(power==10 && radius==(68<<4) && inner==(20<<4));
    } else {
        assert(hits==3 && power==8 && radius==(66<<4) && inner==(50<<4));
    }
}
void fc_cone_damage(const volatile uint32_t point[3],uint32_t power,uint32_t radius,
                    uint32_t inner,const volatile uint32_t direction[3],uint32_t threshold,
                    uint32_t owner) {
    (void)point; (void)power; (void)radius; (void)inner;
    (void)direction; (void)threshold; (void)owner;
    assert(0);
}

int main(void) {
    assert(fc_test_world_begin());
    assert(!fc_create_ring(DEF));
    create(FIRST,7,100);
    assert(allocations==3 && fc_get_u8(MESH+PC_DOME_FLAGS)==FC_DOME_POSITIVE_Y);
    create(SECOND,8,50);
    fc_set_u32(PC_FRAME_SERIAL,3);
    fc_update_rings(FIRST,1);
    assert(hits==3);
    assert(fc_get_u16(FIRST+PC_FX_WIDTH)==116 && (fc_get_u8(FIRST+PC_FX_FLAGS)&1));
    assert(fc_get_u16(SECOND+PC_FX_WIDTH)==66 && !fc_get_u8(SECOND+PC_FX_FLAGS));
    assert(fc_get_u16(NESTED+PC_FX_WIDTH)==68 && !fc_get_u8(NESTED+PC_FX_FLAGS));
    fc_ring_effect((FcEffectMessage){.owner=FIRST,.method=FC_FX_METHOD_RELEASE});
    assert(released==4);
    fc_game_storage_end();
    return 0;
}

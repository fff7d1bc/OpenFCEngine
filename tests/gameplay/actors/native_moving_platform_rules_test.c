/* Exercise a class 25 movement through the actor method. The signed
   height, angle and step boundaries also have exhaustive Rust checks. */
#include "record_setup.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/rewrite_moving_platform_layout.h"
#include "audio/game_audio.h"
#include "terrain_queries.h"
#include <assert.h>
#include <stdlib.h>

enum {
    ACTOR=TEST_RECORD(0), MODEL=TEST_RECORD(0x100), BOXES=TEST_RECORD(0x200),
    DEF=TEST_RECORD(0x300), REQUEST=TEST_RECORD(0x400)
};

uint32_t fc_common_actor_method(FcActorMessage message) {
    assert(message.actor==ACTOR && message.method==2);
    fc_set_u32(ACTOR+PC_ACTOR_MODEL,MODEL);
    fc_set_u32(MODEL+52,BOXES);
    fc_set_u32(REQUEST+8,DEF);
    return 0;
}
static uint32_t ground(const volatile uint32_t point[3],int32_t rank) {
    assert(!point[1] && rank==-1);
    return 100;
}
void fc_stop_actor_sound(int voice) { (void)voice; abort(); }
void fc_sound_point(uint32_t code,uint32_t x,uint32_t z) {
    (void)code; (void)x; (void)z; abort();
}

static void send(uint32_t method,uint32_t argument) {
    assert(fc_moving_platform_method(fc_actor_message(method,ACTOR,argument,0))==0);
}

static void begin(unsigned mode,unsigned flags,uint32_t distance,uint32_t rate) {
    memset(fc_game_pointer(ACTOR),0,PC_PLATFORM_BYTES);
    fc_set_u8(DEF+PC_PLATFORM_DEF_MODE,mode);
    fc_set_u8(DEF+PC_PLATFORM_DEF_FLAGS,flags);
    fc_set_u32(DEF+PC_PLATFORM_DEF_TRAVEL,distance);
    fc_set_u32(DEF+PC_PLATFORM_DEF_RATE,rate);
    send(2,REQUEST);
}

static void vertical(void) {
    /* Start at the far endpoint, return immediately and bounce. The
       distance moves the origin before the center follows on step one. */
    begin(3,1|2|8,200,3000);
    assert(fc_get_u32(ACTOR+PC_ACTOR_Y)==300 && fc_get_u32(ACTOR+PC_ACTOR_CENTER_Y)==100);
    send(6,1);
    assert(fc_get_u32(ACTOR+PC_ACTOR_Y)==290 && fc_get_u32(ACTOR+PC_ACTOR_CENTER_Y)==290);
    send(6,20);
    assert(fc_get_u32(ACTOR+PC_ACTOR_Y)==100 && fc_get_u8(ACTOR+PC_PLATFORM_DIRECTION)==1);
    send(6,21);
    assert(fc_get_u32(ACTOR+PC_ACTOR_Y)==300 && !fc_get_u8(ACTOR+PC_PLATFORM_DIRECTION));
}

static void horizontal(void) {
    begin(1,2,-200,3000);
    fc_set_u16(ACTOR+12,80+256);
    fc_set_u16(ACTOR+14,60+2*256);
    fc_set_u16(ACTOR+16,80+42*256);
    send(6,21);
    assert(fc_get_u32(ACTOR+PC_ACTOR_X)==(uint32_t)-200);
    assert(fc_get_u8(ACTOR+PC_PLATFORM_DIRECTION)==1);
    assert(fc_get_u16(ACTOR+12)==60+2*256 && !fc_get_u8(ACTOR+14));
    begin(2,8,90,3000);
    send(6,5);
    assert(fc_get_u32(ACTOR+PC_ACTOR_Z)==50);
}

static void rotate(void) {
    /* A tiny negative movement still advances one unit. Half turns
       always follow the positive arc, on each of the three axes. */
    const uint8_t modes[]={0,4,5};
    for (unsigned i=0;i<3;i++) {
        begin(modes[i],8,2048u<<16,(uint32_t)-300);
        send(6,1);
        assert(fc_get_u32(ACTOR+PC_PLATFORM_ANGLE)==1);
        send(6,65536*2048);
        assert(fc_get_u32(ACTOR+PC_PLATFORM_ANGLE)==2048);
    }
}

int main(void) {
    assert(fc_test_world_begin());
    fc_test_terrain(NULL,ground,NULL,NULL);
    vertical();
    horizontal();
    rotate();
    fc_game_storage_end();
}

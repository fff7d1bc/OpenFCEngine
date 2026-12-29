/* A vehicle collision can change the recipient of the common hit.
   A script can then start a fall on the original car. */
#include <assert.h>
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/rewrite_animated_layout.h"
#include "gameplay/player/vitals.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "math/native_rng.h"
#include "rendering/effects/actor_effects.h"
#include "rendering/view/camera.h"

void fc_animated_hit(FcActorMessage message);
void fc_vehicle_encounter(FcActorMessage message);

enum { CAR=0x10000, PEER=CAR+512 };
static uint8_t bytes[1024];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={[1]={bytes,sizeof bytes}};
static unsigned scripts;

void fc_start_impact_effect(uint32_t actor) { (void)actor; assert(0); }
void fc_shake_view(uint32_t actor,uint32_t impulse) { (void)actor; (void)impulse; assert(0); }
void fc_refresh_injury(uint32_t actor,int32_t previous) {
    (void)actor; (void)previous;
    assert(0);
}

uint32_t fc_run_expression(uint32_t program,uint32_t mode,uint32_t number,uint32_t actor) {
    assert(actor==PEER && program==33 && mode==1 && number==71);
    assert(fc_get_u32(PEER+140)==29 && fc_get_u16(PEER+28)==65535);
    assert(fc_get_u32(PEER+132)==180 && fc_get_u32(CAR+132)==50);
    assert((int16_t)fc_get_u16(PEER+284)==-300 && fc_get_u16(CAR+284)==300);
    ++scripts;
    fc_set_u16(CAR+28,65535);
    fc_set_u32(CAR+280,0x2005);
    fc_set_u16(CAR+258,1);
    return 0;
}

static void reset(void) {
    memset(bytes,0,sizeof bytes);
    scripts=0;
    fc_random_seed(17);
    fc_set_u8(CAR+22,5);
    fc_set_u32(CAR+132,100);
    fc_set_u32(CAR+280,128);
    fc_set_u32(PEER+8,29);
    fc_set_u16(PEER+20,71);
    fc_set_u16(PEER+26,6);
    fc_set_u16(PEER+28,5);
    fc_set_u32(PEER+36,0x80000000);
    fc_set_u32(PEER+132,160);
    fc_set_u32(PEER+148,33);
    fc_set_u32(PEER+248,1);
    fc_set_u16(PEER+268,90);
}

int main(void) {
    FcActorMessage contact=fc_actor_message(11,CAR,PEER,0x80004000);
    reset();
    fc_animated_hit(contact);
    assert(scripts==1 && fc_random_snapshot().stream[0].cursor==18);
    assert(fc_get_u32(CAR+280)==0x40002000 && !fc_get_u16(CAR+28));
    assert(fc_get_u16(CAR+170)==2 && fc_get_u8(CAR+165)==1);

    /* A patrol uses the same exchange without the animated fall. */
    reset();
    fc_vehicle_encounter(contact);
    assert(scripts==1 && fc_random_snapshot().stream[0].cursor==20);
    assert(fc_get_u16(CAR+28)==65535 && fc_get_u32(CAR+280)==0x2005);

    /* A terminal animation suppresses all hits only on class 5. */
    reset();
    fc_set_u8(CAR+346,1);
    fc_animated_hit(contact);
    assert(!scripts && fc_get_u32(PEER+132)==160);
    fc_set_u8(CAR+22,20);
    fc_animated_hit(contact);
    assert(scripts==1);

    reset();
    FcDamagePacket packet={.amount=2};
    fc_set_u16(CAR+28,1);
    fc_set_u32(CAR+280,0x40002000);
    fc_set_u16(CAR+258,1);
    fc_animated_hit(fc_packet_message(CAR,&packet));
    assert(!fc_get_u16(CAR+28) && fc_random_snapshot().stream[0].cursor==20);
    fc_set_u16(PEER+26,0);
    fc_animated_hit(contact);
    assert(fc_get_u16(CAR+28)==65535 && fc_get_u32(CAR+280)==0xc0002000);
    return 0;
}

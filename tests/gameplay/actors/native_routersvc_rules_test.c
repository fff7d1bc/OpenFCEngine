/* Actor catalog slots and per-class responses to contact and damage. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/rewrite_component_layout.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "rendering/models/animation.h"

static void catalog(void) {
    assert(FC_CATALOG_CLASSES==80 && FC_CLASS_PLAYER==1);
    assert(FC_CLASS_PLAYER_PROXY==18 && FC_CLASS_COMPOUND_PART==21);
    assert(fc_catalog_handler(0)==FC_ACTOR_PLAYER);
    for (unsigned i=0;i<27;i++) {
        enum FcActorHandler handler=fc_catalog_handler(i);
        assert(handler!=FC_ACTOR_NONE && handler!=FC_ACTOR_PLAYER_PROXY &&
               handler!=FC_ACTOR_COMPOUND_PART);
        assert((handler==FC_ACTOR_AIMING)==(i==2 || i==3 || i==17 || i==20 || i==23));
        assert((handler==FC_ACTOR_TRIGGER)==(i==9 || i==25));
    }
    for (unsigned i=27;i<256;i++) assert(fc_catalog_handler(i)==FC_ACTOR_NONE);
    assert(fc_catalog_handler(256)==FC_ACTOR_NONE);
    assert(fc_catalog_handler(UINT32_MAX)==FC_ACTOR_NONE);
}

enum { LINK=0x10000, PARENT=0x10200, OTHER=0x10400 };
static uint8_t bytes[2048];
FcRecordPage fc_record_pages[FC_RECORD_PAGES]={[1]={bytes,sizeof bytes}};
enum Route { IGNORED, COMMON, FORWARDED };
static enum Route route;
static FcActorMessage sent;

static void observe(FcActorMessage message,uint32_t actor,enum Route result) {
    assert(!route && message.actor==actor && message.method==sent.method);
    assert(message.argument==sent.argument && message.extra==sent.extra);
    if (message.method==FC_HIT_PACKET) assert(message.packet==sent.packet);
    if (message.method==FC_HIT_IMPACT) assert(message.impact==sent.impact);
    route=result;
}
uint32_t fc_common_actor_method(FcActorMessage message) {
    observe(message,LINK,COMMON);
    return 17;
}
uint32_t fc_actor_dispatch(enum FcActorHandler target,FcActorMessage message) {
    assert(target==FC_ACTOR_AIMING);
    observe(message,PARENT,FORWARDED);
    return 33;
}
void fc_queue_actor_effect(uint32_t actor) { (void)actor; abort(); }
void fc_clip_initialize(uint32_t header,uint32_t state,int forward,uint32_t index) {
    (void)header; (void)state; (void)forward; (void)index; abort();
}
uint32_t fc_clip_step(uint32_t actor,uint32_t state,uint32_t elapsed,uint32_t selector) {
    assert(actor==LINK && state==LINK+160 && elapsed==19 && !selector);
    fc_set_u16(state+12,(uint16_t)-3);
    return 0;
}
static unsigned bounds;
void fc_frame_bounds(uint32_t instance,uint32_t frame) {
    assert(instance==LINK+PC_ACTOR_MODEL && frame==(uint32_t)-3);
    ++bounds;
}

static enum Route deliver(FcActorMessage message,uint32_t parent) {
    sent=message;
    route=IGNORED;
    fc_set_u32(LINK+PC_LINKED_PARENT,parent);
    uint32_t result=fc_linked_model_method(message);
    assert(result==(route==COMMON ? 17u : 0u));
    return route;
}

static void linked_model(void) {
    /* A class 33 owner builds a model and an extra aiming component.
       The extra uses class 6 so it won't build another model. */
    assert(fc_catalog_handler(fc_catalog_slot(11))==FC_ACTOR_LINKED_MODEL);
    for (unsigned type=0;type<=UINT8_MAX;type++) {
        if (type==6 || type==8 || type==33 || type==36)
            assert(fc_catalog_handler(fc_catalog_slot(type))==FC_ACTOR_AIMING);
    }
    FcDamagePacket packet={.amount=14};
    FcActorImpact impact={.amount=7};
    const FcActorMessage hits[]={
        fc_packet_message(LINK,&packet),
        fc_actor_message(FC_HIT_CONTACT,LINK,OTHER,0x80000001u),
        fc_impact_message(LINK,&impact,73)
    };
    static const char *const names[]={"hit packet","contact","impact"};
    static const char *const results[]={"ignored","common handler","parent"};
    for (unsigned i=0;i<3;i++) {
        enum Route alone=deliver(hits[i],0);
        enum Route attached=deliver(hits[i],PARENT);
        assert(alone==COMMON && attached==(i?FORWARDED:IGNORED));
        printf("Method %u (%s) -> standalone %s, attached %s\n",
               hits[i].method,names[i],results[alone],results[attached]);
    }
    fc_set_u32(PARENT+PC_COMPONENT_EXTRA,OTHER);
    assert(!fc_linked_model_method(fc_actor_message(10,LINK,OTHER,0)));
    assert(!fc_linked_model_method(fc_actor_message(10,LINK,PARENT,0)));
    assert(fc_linked_model_method(fc_actor_message(10,LINK,OTHER+4,0))==1);
    fc_set_u32(LINK+PC_ACTOR_MODEL,OTHER);
    fc_set_u32(OTHER+PC_COMPONENT_MODEL_ANIM,1);
    assert(!fc_linked_model_method(fc_actor_message(6,LINK,19,0)) && bounds==1);
}

int main(void) {
    catalog();
    linked_model();
    return 0;
}

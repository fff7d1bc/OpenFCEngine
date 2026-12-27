/* Immediate and proximity-triggered effects share the same attachment
   and creation rules. Registration precedes a zero-delay successor. */
#include "effect_request.h"
#include <stdio.h>
#include "effect_create.h"
#include "effect_pose.h"
#include "effect_callbacks.h"
#include "native_effectsvc.h"
#include "rewrite_effect_layout.h"
#include "rendering/models/rewrite_model_layout.h"
#include "rendering/view/native_view.h"
#include "rendering/view/rewrite_view_layout.h"
#include "resources/effect_catalogue.h"
#include "resources/game_pool.h"
#include "platform/records.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/mission_view.h"
#include "gameplay/combat/damage.h"
#include "gameplay/weapons/rewrite_area_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "audio/game_audio.h"
#include "math/native_geometry.h"

static uint32_t effect_definition(uint32_t code,uint32_t bank) {
    return fc_get_u32(PC_FX_DEFINITIONS+fc_effect_bank_offset(bank,code));
}

static uint32_t override_word(const uint8_t *record,unsigned offset) {
    uint32_t word;
    memcpy(&word,record+offset,sizeof word);
    return word;
}

static void bind_actor(uint32_t link,uint32_t actor) {
    fc_set_u32(link+PC_FX_LINK_OWNER,actor);
    uint32_t id=fc_get_u32(actor+PC_ACTOR_ID);
    fc_set_u32(link+8,id?id:UINT32_MAX);
    fc_set_u8(link+PC_FX_LINK_KIND,0);
    fc_set_u32(link+PC_FX_LINK_SOURCE,actor+PC_ACTOR_MODEL);
    fc_set_u8(link+PC_FX_LINK_U_SHIFT,fc_get_u8(actor+PC_ACTOR_U_SHIFT));
    fc_set_u8(link+PC_FX_LINK_V_SHIFT,fc_get_u8(actor+PC_ACTOR_V_SHIFT));
    uint32_t answer=fc_actor_dispatch(fc_get_u32(actor+PC_ACTOR_METHOD),
                                      fc_actor_message(16,actor,0,0));
    fc_set_u8(link+PC_FX_LINK_GROUPS,answer);
}

static void detached(uint32_t link,const uint8_t *record) {
    fc_set_u8(link+PC_FX_LINK_GROUPS,1);
    fc_set_u8(link+PC_FX_LINK_V_SHIFT,0);
    fc_set_u8(link+PC_FX_LINK_U_SHIFT,0);
    if (record && (record[73]&8)) memcpy(fc_game_pointer(link+4),record+28,PC_BASIS_BYTES);
    else memcpy(fc_game_pointer(link+4),fc_game_pointer(PC_MODEL_IDENTITY),PC_BASIS_BYTES);
    fc_set_u8(link+PC_FX_LINK_KIND,1);
}

uint32_t fc_attach_effect(uint32_t owner,uint32_t code,uint32_t bank,
                          const void *overrides,uint32_t handler,int force) {
    uint32_t link=fc_pool_alloc(76,1);
    if (!link) return 0;
    const uint8_t *record=overrides;
    fc_set_u32(link+PC_FX_LINK_HANDLER,handler);
    fc_set_u32(link+PC_FX_LINK_SOURCE,0);
    fc_set_u32(link+PC_FX_LINK_REQUEST,0);
    if (owner) bind_actor(link,owner);
    else detached(link,record);
    unsigned flags=record?record[73]:0;
    if (flags&64) fc_set_u32(link+PC_FX_LINK_SOURCE,override_word(record,68));
    if ((flags&4) && fc_get_u8(link+PC_FX_LINK_KIND))
        memcpy(fc_game_pointer(link+40),record+16,12);
    uint32_t source=fc_get_u32(link+PC_FX_LINK_SOURCE),scale=256;
    if (source) scale=fc_shift_signed(fc_get_u32(source+64),4);
    else if ((flags&1) && (int32_t)override_word(record,0)>0) scale=override_word(record,0)>>4;
    fc_set_u16(link+60,scale);

    uint32_t definition=effect_definition(code,bank);
    int selected=definition && ((uint8_t)force || (fc_get_u8(definition+50)&64) ||
                                (fc_get_u8(fc_effect_control(code,bank))&4));
    fc_set_u8(link+PC_FX_LINK_FLAGS,selected?4:0);
    fc_set_u16(link+PC_FX_LINK_COUNT,0);
    fc_set_u16(link+PC_FX_LINK_RETAINED,0);
    fc_set_u32(link,fc_get_u32(PC_FX_ATTACHMENTS));
    fc_set_u32(PC_FX_ATTACHMENTS,link);
    return link;
}

void fc_effect_center(uint32_t player,volatile uint32_t point[3]) {
    uint32_t center=PC_VIEW_CENTERS+8*player;
    uint32_t z=fc_get_u32(center);
    point[1]=0;
    point[2]=z;
    point[0]=fc_get_u32(center+4);
}

static int eligible(uint32_t code,uint32_t bank,const volatile uint32_t point[3]) {
    if (fc_get_u8(fc_effect_control(code,bank))&5) return 1;
    for (int32_t i=0;i<(int32_t)fc_get_u32(PC_PLAYER_COUNT);i++) {
        uint32_t center[3];
        fc_effect_center(i,center);
        uint32_t delta[3]={point[0]-center[0],point[1]-center[1],point[2]-center[2]};
        if (fc_effect_within_range(fc_vector_length(delta))) return 1;
    }
    return 0;
}

static int valid_socket(uint32_t source,uint8_t selector) {
    uint32_t asset=fc_get_u32(source);
    if (!asset) return 0;
    if (fc_get_u32(asset+PC_MODEL_FEATURES)&PC_MODEL_ARTICULATED) {
        uint32_t table=fc_get_u32(asset+PC_MODEL_SHADE);
        return table && (int8_t)selector>=0 && selector<fc_get_u32(table);
    }
    /* Rigid selectors use the signed byte offset, including -1. */
    return fc_get_u8(asset+PC_MODEL_SOCKET_INDICES+(int8_t)selector)!=255;
}

static uint32_t send(uint32_t owner,uint32_t method,const void *overrides) {
    FcEffectMessage message={.owner=owner,.method=method,.overrides=overrides};
    return fc_effect_dispatch(fc_get_u32(owner+PC_FX_METHOD),message);
}

static uint32_t distance_to(uint32_t actor,const volatile uint32_t point[3],int from_player) {
    FcVector delta={point[0]-fc_get_u32(actor+PC_ACTOR_X),
                    point[1]-fc_get_u32(actor+PC_ACTOR_Y),
                    point[2]-fc_get_u32(actor+PC_ACTOR_Z)};
    if (from_player) {
        delta.x=0u-delta.x;
        delta.y=0u-delta.y;
        delta.z=0u-delta.z;
    }
    return fc_distance_value(fc_distance3(delta));
}

static void dispatch_birth(uint32_t owner,const volatile uint32_t point[3]) {
    uint16_t policy=fc_get_u16(owner+PC_FX_POLICY);
    if (policy&0x2010) {
        uint32_t amount=(policy&0x2000)?1000:300;
        for (unsigned i=0;i<2;i++) {
            if (i && (int32_t)fc_get_u32(PC_PLAYER_COUNT)<=1) break;
            uint32_t actor=fc_get_u32(PC_PLAYER_ACTORS+4*i);
            uint32_t distance=fc_magnitude32(distance_to(actor,point,1));
            if (fc_effect_within_range(distance)) fc_shake_view(actor,amount);
        }
    }
    if (fc_get_u8(owner+PC_FX_POLICY)&32) fc_flash_range(point);
    uint32_t definition=fc_get_u32(owner+PC_FX_DEFINITION);
    uint16_t power=fc_get_u16(definition+PC_FX_DEF_RELAY);
    if (power) {
        int16_t radius=(int16_t)fc_get_u16(definition+48);
        if (radius>0) fc_area_damage(point,power,radius,fc_get_u32(PC_AREA_PENDING_SOURCE));
        else send(owner,9,NULL);
    }
}

static void play_cue(uint32_t owner,uint32_t code) {
    uint8_t cue=fc_get_u8(owner+PC_FX_CUE);
    if (!cue) return;
    uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
    uint32_t source=link?fc_get_u32(link+PC_FX_LINK_SOURCE):0;
    const volatile uint32_t *point=fc_game_pointer(source?source+40:owner+88);
    if (!fc_effect_local_cue(code)) {
        fc_sound_point(cue,point[0],point[2]);
        return;
    }
    uint32_t actor=fc_get_u32(PC_PLAYER_ACTORS);
    uint32_t first=distance_to(actor,point,0);
    int play=fc_effect_within_range(first);
    if ((int32_t)fc_get_u32(PC_PLAYER_COUNT)>1) {
        uint32_t other=fc_get_u32(PC_PLAYER_ACTORS+4);
        play=fc_effect_first_listener(first,distance_to(other,point,0));
    }
    if (play) fc_sound_event(cue,actor);
}

static uint32_t spawn(uint32_t link,uint32_t parent,uint32_t code,
                      const void *overrides,uint32_t bank,uint32_t seen[8]);

static void successor(uint32_t link,uint32_t owner,uint32_t parent,uint32_t code,
                      uint32_t definition,uint32_t bank,uint32_t seen[8]) {
    if (link && (fc_get_u8(owner+PC_FX_POLICY)&64))
        fc_set_u8(link+PC_FX_LINK_FLAGS,fc_get_u8(link+PC_FX_LINK_FLAGS)|8);
    if (parent) {
        uint32_t previous=fc_get_u32(parent+PC_FX_DEFINITION);
        if (fc_get_u8(previous+PC_FX_DEF_ID)==(uint8_t)code &&
            !fc_get_u8(parent+PC_FX_SUCCESSOR)) return;
    }
    if (fc_get_u32(definition+PC_FX_DEF_DELAY)) return;
    uint8_t next=fc_get_u8(definition+PC_FX_DEF_SUCCESSOR);
    if (!next || (fc_get_u8(definition+PC_FX_DEF_POLICY_HIGH)&FC_FX_AT_LAST_REPEAT)) return;
    spawn(link,owner,next,NULL,bank,seen);
    /* A failed nested request also consumes the parent's successor. */
    fc_set_u8(owner+PC_FX_SUCCESSOR,0);
    fc_set_u8(owner+PC_FX_FLAGS,fc_get_u8(owner+PC_FX_FLAGS)|FC_FX_DELAY_DONE);
}

uint32_t fc_spawn_effect(uint32_t link,uint32_t parent,uint32_t code,
                         const void *overrides,uint32_t bank) {
    uint32_t seen[8]={0};
    return spawn(link,parent,code,overrides,bank,seen);
}

static uint32_t spawn(uint32_t link,uint32_t parent,uint32_t code,
                      const void *overrides,uint32_t bank,uint32_t seen[8]) {
    uint32_t definition=effect_definition(code,bank);
    if (!definition) return 0;
    /* Only the immediate successor path shares this set. Timer repeats
       and separate requests are free to start the same effect again. */
    unsigned id=(uint8_t)code;
    uint32_t bit=UINT32_C(1)<<(id%32);
    if (seen[id/32]&bit) {
        fprintf(stderr,"Stopped a zero-delay effect cycle in bank %u at ID %u\n",bank,id);
        return 0;
    }
    seen[id/32]|=bit;
    uint32_t source=link?fc_get_u32(link+PC_FX_LINK_SOURCE):0;
    uint32_t pose[12];
    uint16_t width;
    uint8_t selector=parent?fc_get_u8(parent+PC_FX_SELECTOR):0;
    fc_refresh_effect_pose(definition,parent,link,overrides,pose,&width,&selector);
    const volatile uint32_t *point=fc_effect_origin(source,fc_get_u16(definition+50),link,pose);
    if (!eligible(code,bank,point)) return 0;
    uint32_t owner=fc_create_effect(definition);
    if (!owner) return 0;
    fc_set_u32(owner+PC_FX_DEFINITION,definition);
    uint8_t mode=fc_get_u8(owner+PC_FX_MODE);
    if (effect_definition(code,bank)) mode|=fc_get_u8(fc_effect_control(code,bank));
    if (bank==1) mode|=FC_FX_MODE_BANK;
    fc_set_u8(owner+PC_FX_MODE,mode);
    fc_set_u32(owner+PC_FX_ATTACHMENT,link);
    if (link) {
        fc_set_u16(link+PC_FX_LINK_COUNT,fc_get_u16(link+PC_FX_LINK_COUNT)+1);
        if (!(mode&FC_FX_MODE_STOP))
            fc_set_u16(link+PC_FX_LINK_RETAINED,fc_get_u16(link+PC_FX_LINK_RETAINED)+1);
    }
    if (source && !valid_socket(source,selector)) selector=255;
    fc_set_u8(owner+PC_FX_SELECTOR,selector);
    memcpy(fc_game_pointer(owner+PC_FX_POSE),pose,sizeof pose);
    fc_set_u16(owner+PC_FX_WIDTH,width);
    if (!send(owner,FC_FX_METHOD_START,overrides)) {
        send(owner,FC_FX_METHOD_RELEASE,NULL);
        return 0;
    }
    dispatch_birth(owner,point);
    fc_set_u32(owner+PC_FX_NEXT,fc_get_u32(PC_FX_NEWEST));
    fc_set_u32(PC_FX_NEWEST,owner);
    play_cue(owner,code);
    successor(link,owner,parent,code,definition,bank,seen);
    return owner;
}

uint32_t fc_request_effect(uint32_t owner,uint32_t code,const void *overrides,
                           uint32_t bank,uint32_t handler) {
    if (!effect_definition(code,bank)) return 0;
    if (fc_effect_queues(fc_get_u8(fc_effect_control(code,bank)))) {
        if (owner && fc_get_u32(owner+PC_ACTOR_ID))
            fc_queue_nearby_effect(code,bank,owner,0);
        return 0;
    }
    uint32_t link=fc_attach_effect(owner,code,bank,overrides,handler,
                                   fc_get_u8(PC_FX_INJURY_PUBLISH));
    return fc_spawn_effect(link,0,code,overrides,bank);
}

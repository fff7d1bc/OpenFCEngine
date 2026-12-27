/* Effect timers and proximity requests. A callback can change the live
   flags or select another handler, so resolve both at each notification. */
#include "effect_update.h"
#include "effect_callbacks.h"
#include "effect_request.h"
#include "native_effectsvc.h"
#include "rewrite_effect_layout.h"
#include "sprites.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "math/native_geometry.h"
#include "platform/records.h"
#include "resources/game_pool.h"

static uint32_t notify(uint32_t owner,uint32_t method) {
    return fc_effect_dispatch(fc_get_u32(owner+PC_FX_METHOD),
                              (FcEffectMessage){.method=method,.owner=owner});
}

void fc_stop_effect(uint32_t owner) {
    notify(owner,FC_FX_METHOD_STOP);
    fc_set_u8(owner+PC_FX_REPEATS,FC_FX_NO_REPEAT);
    fc_set_u16(owner+PC_FX_DELAY,FC_FX_NO_DELAY);
    fc_set_u16(owner+PC_FX_REPEAT_TIMER,0);
    fc_set_u8(owner+PC_FX_SUCCESSOR,0);
    fc_set_u8(owner+PC_FX_FLAGS,fc_get_u8(owner+PC_FX_FLAGS)|FC_FX_DELAY_DONE);
}

static int expired(uint32_t owner,unsigned offset,uint32_t elapsed) {
    uint32_t timer=owner+offset;
    FcEffectCountdown next=fc_effect_countdown(fc_get_u16(timer),elapsed,offset==PC_FX_DELAY);
    if (next.tick) fc_set_u16(timer,next.difference);
    return next.expired;
}

static uint8_t advance_delay(uint32_t owner,uint32_t elapsed) {
    if ((fc_get_u8(owner+PC_FX_POLICY_HIGH)&FC_FX_AT_LAST_REPEAT) ||
        (fc_get_u8(owner+PC_FX_FLAGS)&FC_FX_DELAY_DONE) ||
        !expired(owner,PC_FX_DELAY,elapsed)) return 0;
    uint8_t successor=fc_get_u8(owner+PC_FX_SUCCESSOR);
    if (successor) {
        FcEffectLimit limit=fc_effect_limit((int16_t)fc_get_u16(owner+PC_FX_LIMIT));
        if (limit.decrement) fc_set_u16(owner+PC_FX_LIMIT,limit.remaining);
        if (limit.publish) fc_set_u8(owner+PC_FX_SUCCESSOR,0);
        else successor=0;
    }
    fc_set_u8(owner+PC_FX_FLAGS,fc_get_u8(owner+PC_FX_FLAGS)|FC_FX_DELAY_DONE);
    return successor;
}

static uint8_t repeat_effect(uint32_t owner,uint8_t successor) {
    uint32_t definition=fc_get_u32(owner+PC_FX_DEFINITION);
    int16_t period=(int16_t)fc_get_u16(definition+PC_FX_DEF_PERIOD);
    fc_set_u16(owner+PC_FX_REPEAT_TIMER,fc_effect_period(period));
    FcEffectRepeat repeat=fc_effect_repeat((int8_t)fc_get_u8(owner+PC_FX_REPEATS));
    if (repeat.decrement) {
        fc_set_u8(owner+PC_FX_REPEATS,repeat.remaining);
        if (repeat.last) {
            fc_set_u8(owner+PC_FX_REPEATS,FC_FX_NO_REPEAT);
            if (fc_get_u8(owner+PC_FX_POLICY_HIGH)&FC_FX_AT_LAST_REPEAT) {
                successor=fc_get_u8(owner+PC_FX_SUCCESSOR);
                fc_set_u8(owner+PC_FX_SUCCESSOR,0);
                fc_set_u8(owner+PC_FX_FLAGS,fc_get_u8(owner+PC_FX_FLAGS)|FC_FX_DELAY_DONE);
                fc_set_u16(owner+PC_FX_DELAY,FC_FX_NO_DELAY);
            }
        }
    }
    if ((int8_t)fc_get_u8(owner+PC_FX_REPEATS)>=0)
        fc_set_u8(owner+PC_FX_FLAGS,fc_get_u8(owner+PC_FX_FLAGS)|FC_FX_RENEW);
    return successor;
}

static int stopped_with_owner(uint32_t owner) {
    uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
    if (!link || fc_get_u32(link+PC_FX_LINK_SOURCE) || !(fc_get_u8(link+PC_FX_LINK_FLAGS)&1))
        return 0;
    enum FcEffectStop stop=fc_effect_stop_policy(fc_get_u8(owner+PC_FX_POLICY_HIGH),
                                                 fc_get_u8(owner+PC_FX_MODE));
    if (stop==FC_FX_KEEP) return 0;
    fc_stop_effect(owner);
    if (stop==FC_FX_FORCE_STOP)
        fc_set_u8(owner+PC_FX_FLAGS,fc_get_u8(owner+PC_FX_FLAGS)|FC_FX_REMOVE);
    return 1;
}

static void spawn_successor(uint32_t owner,uint8_t id,int renewal) {
    uint32_t bank=(fc_get_u8(owner+PC_FX_MODE)&FC_FX_MODE_BANK)!=0;
    uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
    uint32_t child=fc_spawn_effect(link,owner,id,NULL,bank);
    if (!child) return;
    fc_set_u16(child+PC_FX_LIMIT,fc_get_u16(owner+PC_FX_LIMIT));
    if (!renewal) return;
    fc_set_u8(child+PC_FX_REPEATS,FC_FX_NO_REPEAT);
    fc_set_u16(child+PC_FX_POLICY,fc_get_u16(child+PC_FX_POLICY)&0xf7ff);
    fc_set_u16(child+PC_FX_REPEAT_TIMER,0);
    fc_set_u16(child+PC_FX_DELAY,FC_FX_NO_DELAY);
    fc_set_u8(child+PC_FX_FLAGS,fc_get_u8(child+PC_FX_FLAGS)|FC_FX_DELAY_DONE);
}

static void advance_effect(uint32_t owner,uint32_t elapsed) {
    /* Expiring the last repeat can change the successor ID without
       changing the renewal policy chosen by the earlier notification. */
    uint8_t successor=advance_delay(owner,elapsed);
    int renewal=0;
    if ((fc_get_u8(owner+PC_FX_FLAGS)&FC_FX_RENEW) && !successor) {
        if (notify(owner,1)!=1) {
            uint32_t definition=fc_get_u32(owner+PC_FX_DEFINITION);
            renewal=1;
            successor=fc_get_u8(definition+PC_FX_DEF_ID);
        }
        fc_set_u8(owner+PC_FX_FLAGS,fc_get_u8(owner+PC_FX_FLAGS)&~FC_FX_RENEW);
    }
    if (expired(owner,PC_FX_REPEAT_TIMER,elapsed)) successor=repeat_effect(owner,successor);
    if (expired(owner,PC_FX_FINAL_TIMER,elapsed)) notify(owner,FC_FX_METHOD_FINAL);
    if (!stopped_with_owner(owner) && successor) spawn_successor(owner,successor,renewal);
}

static void defer_removal(uint32_t owner) {
    uint8_t flags=fc_get_u8(owner+PC_FX_FLAGS);
    if (!(flags&FC_FX_REMOVE)) return;
    int8_t repeats=(int8_t)fc_get_u8(owner+PC_FX_REPEATS);
    int16_t delay=(int16_t)fc_get_u16(owner+PC_FX_DELAY);
    if (!fc_effect_may_defer(repeats,delay)) return;
    fc_set_u8(owner+PC_FX_FLAGS,(flags&~FC_FX_REMOVE)|FC_FX_DEFER);
    uint32_t definition=fc_get_u32(owner+PC_FX_DEFINITION);
    if (fc_get_u8(definition+PC_FX_DEF_KIND)!=FC_EFFECT_SPRITE) return;
    uint32_t sprite=fc_get_u32(owner+PC_FX_AUXILIARY);
    if (sprite) {
        fc_remove_sprite(sprite);
        fc_set_u32(owner+PC_FX_AUXILIARY,0);
    }
}

int fc_age_effect(uint32_t owner,uint32_t elapsed) {
    uint8_t flags=fc_get_u8(owner+PC_FX_FLAGS);
    if (!(flags&FC_FX_REMOVE)) {
        if ((flags&FC_FX_DEFER) &&
            fc_effect_deferred_done(fc_get_u8(owner+PC_FX_REPEATS),
                                    (int16_t)fc_get_u16(owner+PC_FX_DELAY)))
            fc_set_u8(owner+PC_FX_FLAGS,flags|FC_FX_REMOVE);
        advance_effect(owner,elapsed);
    }
    defer_removal(owner);
    return (fc_get_u8(owner+PC_FX_FLAGS)&FC_FX_REMOVE)!=0;
}

static void enter_range(uint32_t item) {
    uint32_t owner=fc_get_u32(item+PC_FX_REQUEST_OWNER);
    uint8_t id=fc_get_u8(item+PC_FX_REQUEST_ID);
    uint32_t bank=fc_get_u32(item+PC_FX_REQUEST_BANK);
    const void *placement=fc_game_pointer(fc_get_u32(item+PC_FX_REQUEST_OVERRIDES));
    uint32_t link=fc_attach_effect(owner,id,bank,placement,0,1);
    if (!link) return;
    fc_set_u32(link+PC_FX_LINK_REQUEST,item);
    id=fc_get_u8(item+PC_FX_REQUEST_ID);
    bank=fc_get_u32(item+PC_FX_REQUEST_BANK);
    placement=fc_game_pointer(fc_get_u32(item+PC_FX_REQUEST_OVERRIDES));
    if (fc_spawn_effect(link,0,id,placement,bank))
        fc_set_u8(item+PC_FX_REQUEST_FLAGS,fc_get_u8(item+PC_FX_REQUEST_FLAGS)|1);
}

/* Release every published instance of this request. A pending birth
   remains on its own list until the end of the current update. */
static void leave_range(uint32_t item) {
    for (uint32_t bucket=PC_FX_ACTIVE;bucket<PC_FX_ACTIVE_END;bucket+=4) {
        uint32_t slot=bucket;
        for (uint32_t effect=fc_get_u32(slot);effect;) {
            uint32_t link=fc_get_u32(effect+PC_FX_ATTACHMENT);
            uint32_t next=fc_get_u32(effect+PC_FX_NEXT);
            if (link && fc_get_u32(link+PC_FX_LINK_REQUEST)==item) {
                fc_set_u32(slot,next);
                fc_set_u32(effect+PC_FX_NEXT,0);
                notify(effect,FC_FX_METHOD_RELEASE);
            } else slot=effect+PC_FX_NEXT;
            effect=next;
        }
    }
    fc_set_u8(item+PC_FX_REQUEST_FLAGS,fc_get_u8(item+PC_FX_REQUEST_FLAGS)&~1);
}

static int within_range(uint32_t position,const uint32_t center[3]) {
    uint32_t delta[3];
    for (unsigned i=0;i<3;++i) delta[i]=fc_get_u32(position+4*i)-center[i];
    return fc_effect_within_range(fc_vector_length(delta));
}

static uint32_t request_position(uint32_t item,uint32_t actor,uint32_t definition) {
    if (actor) return actor+PC_ACTOR_X;
    uint32_t placement=fc_get_u32(item+PC_FX_REQUEST_OVERRIDES);
    if (placement && (fc_get_u8(placement+73)&4)) return placement+16;
    return definition+8;
}

void fc_update_proximity(void) {
    uint32_t center[2][3]={{0}};
    fc_effect_center(0,center[0]);
    if ((int32_t)fc_get_u32(PC_PLAYER_COUNT)>1) fc_effect_center(1,center[1]);
    uint32_t slot=PC_FX_PROXIMITY;
    for (uint32_t item=fc_get_u32(slot);item;) {
        uint32_t bank=fc_get_u32(item+PC_FX_REQUEST_BANK);
        uint8_t id=fc_get_u8(item+PC_FX_REQUEST_ID);
        uint32_t next=fc_get_u32(item+PC_FX_REQUEST_NEXT);
        uint32_t definition=fc_get_u32(PC_FX_DEFINITIONS+fc_effect_bank_offset(bank,id));
        /* A missing definition advances the cursor without changing the
           predecessor used if a later request has a stale actor ID. */
        if (definition) {
            uint32_t actor=fc_get_u32(item+PC_FX_REQUEST_OWNER);
            if (actor && fc_get_u32(actor+PC_ACTOR_ID)!=fc_get_u32(item+PC_FX_REQUEST_OWNER_ID)) {
                fc_set_u32(slot,next);
                fc_set_u32(item+PC_FX_REQUEST_NEXT,0);
                fc_pool_free(item);
            } else {
                uint32_t point=request_position(item,actor,definition);
                int nearby=within_range(point,center[0]);
                if ((int32_t)fc_get_u32(PC_PLAYER_COUNT)>1 && within_range(point,center[1]))
                    nearby=1;
                int active=fc_get_u8(item+PC_FX_REQUEST_FLAGS)&1;
                if (active && !nearby) leave_range(item);
                if (!active && nearby) enter_range(item);
                slot=item+PC_FX_REQUEST_NEXT;
            }
        }
        item=next;
    }
}

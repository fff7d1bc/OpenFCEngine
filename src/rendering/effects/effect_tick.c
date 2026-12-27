/* Age the previous frame before advancing geometry. New effects become
   visible together, after attachment and camera-proximity callbacks. */
#include "effect_pass.h"
#include "effect_callbacks.h"
#include "effect_links.h"
#include "native_genservice.h"
#include "effect_update.h"
#include "particles.h"
#include "rewrite_effect_layout.h"
#include "ribbon.h"
#include "ring.h"
#include "sprites.h"
#include "strand.h"
#include "gameplay/weapons/area_pulse.h"
#include "platform/player_exit.h"
#include "platform/records.h"

static void age_bucket(uint32_t slot,uint32_t elapsed) {
    for (uint32_t owner=fc_get_u32(slot);owner;) {
        /* Follow the saved successor. When a callback edits the link,
           unlink through its current value before sending release. */
        uint32_t next=fc_get_u32(owner+PC_FX_NEXT);
        if (fc_age_effect(owner,elapsed)) {
            fc_set_u32(slot,fc_get_u32(owner+PC_FX_NEXT));
            fc_set_u32(owner+PC_FX_NEXT,0);
            fc_effect_dispatch(fc_get_u32(owner+PC_FX_METHOD),
                               (FcEffectMessage){.method=FC_FX_METHOD_RELEASE,.owner=owner});
        } else slot=owner+PC_FX_NEXT;
        owner=next;
    }
}

static uint32_t first(enum FcEffectBucket bucket) {
    return fc_get_u32(pc_fx_bucket(bucket));
}

static void notify_attachments(uint32_t elapsed) {
    for (uint32_t owner=first(FC_BUCKET_RIBBON);owner;owner=fc_get_u32(owner+PC_FX_NEXT)) {
        uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
        if (!link) continue;
        uint32_t handler=fc_get_u32(link+PC_FX_LINK_HANDLER);
        if (handler)
            fc_effect_dispatch(fc_get_u32(handler+4),
                               (FcEffectMessage){.method=1,.owner=owner,.argument=elapsed});
    }
}

static void publish_pending(void) {
    /* Prepending to each bucket reverses the pending list, restoring
       birth order for effects created during this simulation step. */
    for (uint32_t owner=fc_get_u32(PC_FX_NEWEST);owner;) {
        uint32_t next=fc_get_u32(owner+PC_FX_NEXT);
        uint32_t definition=fc_get_u32(owner+PC_FX_DEFINITION);
        unsigned kind=fc_get_u8(definition+PC_FX_DEF_KIND);
        enum FcEffectBucket bucket=fc_generator_bucket(kind,FC_BUCKET_UNKNOWN);
        /* Creation rejects unsupported kinds before allocation. */
        if (bucket==FC_BUCKET_UNKNOWN) fc_player_fatal("Invalid active effect type %u",kind);
        fc_set_u32(owner+PC_FX_NEXT,first(bucket));
        fc_set_u32(pc_fx_bucket(bucket),owner);
        fc_set_u32(PC_FX_NEWEST,next);
        owner=next;
    }
}

void fc_tick_effects(uint32_t delta) {
    fc_tick_area_weapons(delta);
    fc_update_effect_links();
    for (uint32_t slot=PC_FX_ACTIVE;slot<PC_FX_ACTIVE_END;slot+=4) age_bucket(slot,delta);

    fc_update_strands(delta);
    fc_update_bolts(delta);
    fc_update_rings(first(FC_BUCKET_RING),delta);
    fc_tick_clouds(first(FC_BUCKET_CLOUD),delta);
    fc_update_sprites(first(FC_BUCKET_SPRITE),delta);
    fc_update_fragments(first(FC_BUCKET_PIECES),delta);
    fc_remove_fragments(first(FC_BUCKET_PIECES));
    fc_tick_glows(first(FC_BUCKET_GLOW),delta);
    fc_update_ribbons(first(FC_BUCKET_RIBBON),delta);
    notify_attachments(delta);
    if (fc_get_u32(PC_FX_PROXIMITY)) fc_update_proximity();
    publish_pending();
}

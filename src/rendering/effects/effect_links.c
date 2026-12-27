/* A live link borrows its actor's model. Once that actor is replaced
   the final pose or a private model survives for the remaining effects. */
#include "effect_links.h"
#include "rewrite_effect_layout.h"
#include "rendering/models/sockets.h"
#include "resources/game_pool.h"
#include "platform/records.h"
#include "gameplay/actors/rewrite_actor_layout.h"

enum { DETACHED=1, OWNS_MODEL=2, FIXED_POSE=4, SETTLE=8 };

static void settle(uint32_t link,uint32_t model) {
    uint32_t pose[12],point[3];
    memcpy(pose,fc_game_pointer(model+4),sizeof pose);
    fc_local_socket(model,255,0,point);
    for (unsigned i=0;i<3;i++) pose[9+i]+=point[i];
    memcpy(fc_game_pointer(link+4),pose,sizeof pose);
    fc_set_u32(link+PC_FX_LINK_SOURCE,0);
}

static void detach(uint32_t link) {
    uint32_t actor=fc_get_u32(link+PC_FX_LINK_OWNER);
    if (!actor || fc_get_u32(actor+PC_ACTOR_ID)==fc_get_u32(link+8)) return;
    uint8_t flags=fc_get_u8(link+PC_FX_LINK_FLAGS);
    uint32_t model=actor+PC_ACTOR_MODEL;
    uint32_t copy=(flags&FIXED_POSE)?0:fc_pool_alloc(76,1);
    if (copy) {
        memcpy(fc_game_pointer(copy),fc_game_pointer(model),76);
        fc_set_u32(link+PC_FX_LINK_SOURCE,copy);
        flags|=OWNS_MODEL;
    } else settle(link,model);
    fc_set_u8(link+PC_FX_LINK_KIND,1);
    fc_set_u8(link+PC_FX_LINK_FLAGS,flags|DETACHED);
}

static void release(uint32_t link) {
    if (fc_get_u8(link+PC_FX_LINK_FLAGS)&OWNS_MODEL)
        fc_pool_free(fc_get_u32(link+PC_FX_LINK_SOURCE));
    fc_pool_free(link);
}

void fc_update_effect_links(void) {
    uint32_t slot=PC_FX_ATTACHMENTS;
    for (uint32_t link; (link=fc_get_u32(slot))!=0;) {
        if (!fc_get_u8(link+PC_FX_LINK_KIND)) detach(link);
        uint8_t flags=fc_get_u8(link+PC_FX_LINK_FLAGS);
        if (!fc_get_u16(link+PC_FX_LINK_RETAINED)) flags|=SETTLE;
        uint32_t model=fc_get_u32(link+PC_FX_LINK_SOURCE);
        if (model && (flags&(OWNS_MODEL|SETTLE))==(OWNS_MODEL|SETTLE)) {
            settle(link,model);
            fc_pool_free(model);
            flags=(flags&~(OWNS_MODEL|SETTLE))|DETACHED;
            fc_set_u8(link+PC_FX_LINK_KIND,1);
        }
        fc_set_u8(link+PC_FX_LINK_FLAGS,flags);
        if (fc_get_u16(link+PC_FX_LINK_COUNT)) slot=link;
        else {
            fc_set_u32(slot,fc_get_u32(link));
            fc_set_u32(link,0);
            release(link);
        }
    }
}

void fc_clear_effect_links(void) {
    uint32_t link=fc_get_u32(PC_FX_ATTACHMENTS);
    while (link) {
        uint32_t next=fc_get_u32(link);
        release(link);
        link=next;
    }
    fc_set_u32(PC_FX_ATTACHMENTS,0);
}

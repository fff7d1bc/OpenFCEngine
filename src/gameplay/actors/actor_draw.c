#include "actor_callbacks.h"
#include "rewrite_actor_layout.h"
#include "platform/records.h"
#include "rendering/models/model_draw.h"
#include "rendering/opengl/wide.h"

uint8_t fc_draw_actor(uint32_t actor,uint8_t groups) {
    if (!fc_get_u32(actor+PC_ACTOR_MODEL)) return 0;
    uint8_t u=fc_get_u8(actor+PC_ACTOR_ROUTE_FIRST);
    uint8_t v=fc_get_u8(actor+PC_ACTOR_ROUTE_SECOND);
    if (u || v) fc_set_model_uv(u,v);
    uint8_t visible=fc_wide_model(actor+PC_ACTOR_MODEL,fc_game_pointer(actor+PC_ACTOR_FLAGS),groups);
    /* The model callback can change the actor's current selectors. */
    if (fc_get_u8(actor+PC_ACTOR_ROUTE_FIRST) || fc_get_u8(actor+PC_ACTOR_ROUTE_SECOND))
        fc_set_model_uv(0,0);
    return visible;
}

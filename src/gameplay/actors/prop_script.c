/* Script edits walk cells in reverse order, then each cell forwards. */
#include "native_props.h"
#include "rewrite_prop_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "platform/records.h"
#include "resources/game_pool.h"

static void apply_prop_edit(uint32_t link,uint32_t prop,uint32_t command,uint32_t value) {
    if (command==FC_PROP_LIFETIME) {
        if (!value) {
            fc_set_u32(link,fc_get_u32(prop+PC_PROP_NEXT));
            fc_pool_return(fc_get_u32(PC_PROP_POOL),prop);
            return;
        }
        /* Negative disables expiry. A positive lifetime counts seconds
           from now. Both replace the swing parameters in place. */
        uint32_t deadline=(int32_t)value<0?UINT32_MAX:fc_get_u32(PC_MISSION_CLOCK)+FC_PROP_HZ*value;
        fc_set_u32(prop+PC_PROP_DEADLINE,deadline);
        fc_set_u8(prop+PC_PROP_FLAGS,fc_get_u8(prop+PC_PROP_FLAGS)&~(uint32_t)FC_PROP_SWING);
    } else if (command==FC_PROP_ANIMATION_RATE) {
        uint32_t flags=fc_get_u8(prop+PC_PROP_FLAGS);
        FcPropRate rate=fc_props_script_rate((int32_t)value);
        fc_set_u8(prop+PC_PROP_FLAGS,rate.paused?flags|FC_PROP_PAUSED:flags&~(uint32_t)FC_PROP_PAUSED);
        if (!rate.paused) fc_set_u8(prop+PC_PROP_ANIM_TICKS,rate.interval);
    } else if (command==FC_PROP_VISIBILITY) {
        uint32_t flags=fc_get_u8(prop+PC_PROP_FLAGS);
        fc_set_u8(prop+PC_PROP_FLAGS,value?flags&~(uint32_t)FC_PROP_HIDDEN:flags|FC_PROP_HIDDEN);
    }
}

void fc_edit_prop(uint32_t number,uint32_t command,uint32_t value) {
    uint32_t last=fc_get_u32(PC_PROP_ROWS)*fc_get_u32(PC_PROP_COLUMNS)-1;
    if ((int32_t)last<0) return;
    uint32_t grid=fc_get_u32(PC_PROP_GRID);
    /* Remove through the incoming link, including the cell head. */
    for (uint32_t i=last;(int32_t)i>=0;--i) {
        uint32_t link=pc_prop_cell(grid,i);
        for (uint32_t prop=fc_get_u32(link);prop;prop=fc_get_u32(link)) {
            if (fc_get_u16(prop+PC_PROP_NUMBER)==number) {
                apply_prop_edit(link,prop,command,value);
                return;
            }
            link=prop+PC_PROP_NEXT;
        }
    }
}

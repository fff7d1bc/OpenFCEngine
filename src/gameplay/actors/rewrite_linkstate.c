/* One-shot actor retirement. The script can change the pending sound. */
#include "gameplay/actors/rewrite_linkstate.h"
#include "gameplay/actors/rewrite_props.h"
#include "platform/records.h"
#include "rendering/models/rewrite_model_layout.h"
#include "audio/game_audio.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "native_linkstate.h"
#include "gameplay/scripts/native_commands.h"
#include "rewrite_actor_layout.h"
#include "actor_callbacks.h"

/* A retirement script runs with a live identity and can replace the
   pending voice or its owner. An already retired actor cannot count the
   same objective twice. */
void fc_retire_actor(uint32_t actor) {
    if (!fc_get_u32(actor+PC_ACTOR_ID)) return;
    uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS);
    enum FcRetirementScript mode=fc_retirement_script(flags);
    if (mode!=FC_RETIRE_SCRIPT_BLOCKED) {
        uint32_t script=fc_get_u32(actor+PC_ACTOR_RETIRE_SCRIPT);
        if (script) {
            if (fc_get_u32(actor+PC_ACTOR_METHOD)==FC_ACTOR_AIMING) fc_wreckage_script(mode);
            fc_run_expression(script,mode,UINT32_MAX,actor);
        }
    }
    if (fc_get_u32(actor+PC_ACTOR_FLAGS)&FC_ACTOR_CHANNEL_ACTIVE) {
        uint32_t handle=(uint32_t)(int8_t)fc_get_u8(actor+PC_ACTOR_CHANNEL_HANDLE);
        fc_stop_actor_sound(handle);
    }
    fc_set_u32(actor+PC_ACTOR_ID,0);
}

/* Frame zero supplies the volume, height and horizontal radius. A
   replacement model retains the transform unless the caller resets it. */
void fc_bind_model(uint32_t view,uint32_t model,uint32_t flags) {
    fc_set_u32(view+PC_SHAPE_MODEL,model);
    if (model) {
        uint32_t boxes=fc_get_u32(model+PC_MODEL_BOXES);
        fc_set_u32(view+PC_SHAPE_VOLUME_RADIUS,(uint32_t)(int16_t)fc_get_u16(boxes+PC_BOX_FIRST+PC_BOX_VOLUME_RADIUS)<<4);
        boxes=fc_get_u32(model+PC_MODEL_BOXES);
        fc_set_u16(view+PC_SHAPE_HEIGHT,fc_get_u16(boxes+PC_BOX_FIRST+PC_BOX_EXTENT+2));
        boxes=fc_get_u32(model+PC_MODEL_BOXES);
        fc_set_u16(view+PC_SHAPE_RADIUS,fc_get_u16(boxes+PC_BOX_FIRST+PC_BOX_RADIUS));
    } else {
        fc_set_u32(view+PC_SHAPE_VOLUME_RADIUS,0);
        fc_set_u16(view+PC_SHAPE_HEIGHT,0);
        fc_set_u16(view+PC_SHAPE_RADIUS,0);
    }
    fc_set_u16(view+PC_SHAPE_FRAME,0);
    fc_set_u8(view+PC_SHAPE_DRAW_FLAGS,fc_frame_mode(flags));
    if (model && (fc_get_u32(model+PC_MODEL_FEATURES)&0x40000000u))
        fc_set_u8(view+PC_SHAPE_DRAW_FLAGS,fc_get_u8(view+PC_SHAPE_DRAW_FLAGS)|64);
}

void fc_initialize_model(uint32_t view,uint32_t model,uint32_t flags) {
    fc_bind_model(view,model,flags);
    for (unsigned i=0;i<PC_BASIS_BYTES;i+=4)
        fc_set_u32(view+PC_SHAPE_BASIS+i,fc_get_u32(PC_MODEL_IDENTITY+i));
}

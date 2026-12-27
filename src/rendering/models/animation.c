/* Per-actor animated model playback. The elapsed time belongs to one
   update, even if the remaining budget passes through several clips. */
#include "animation.h"
#include "rewrite_anim_layout.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/scripts/actor_inbox.h"
#include "math/native_rng.h"
#include "platform/records.h"

uint32_t fc_clip_select(uint32_t state,uint32_t index,uint32_t request,uint8_t flags) {
    uint32_t table=fc_get_u32(state+PC_ANIM_TABLE);
    if (!table) return 0;
    fc_set_u8(state+PC_ANIM_INDEX,index);
    uint32_t clip=table+PC_CLIP_BYTES*index;
    fc_set_u32(state+PC_ANIM_CLIP,clip);
    FcClipStart start=fc_clip_start(request);
    if (!start.carry) fc_set_u32(state+PC_ANIM_BUDGET,0);
    fc_set_u8(state+PC_ANIM_DIRECTION,start.direction);
    fc_set_u16(state+PC_ANIM_END,fc_get_u16(clip+(start.use_last?PC_CLIP_LAST:PC_CLIP_FIRST)));
    uint16_t first=fc_get_u16(clip+PC_CLIP_FIRST),last=fc_get_u16(clip+PC_CLIP_LAST);
    if (fc_anim_descending(first,last))
        fc_set_u8(state+PC_ANIM_DIRECTION,fc_clip_reverse(fc_get_u8(state+PC_ANIM_DIRECTION)));
    flags|=fc_get_u8(state+PC_ANIM_FLAGS);
    fc_set_u16(state+PC_ANIM_FRAME,fc_get_u16(clip+PC_CLIP_FIRST));
    fc_set_u8(state+PC_ANIM_FLAGS,flags);
    return clip;
}

void fc_clip_initialize(uint32_t header,uint32_t state,int forward,uint32_t index) {
    fc_set_u32(state+PC_ANIM_TABLE,header?header+4:0);
    if (!header) return;
    fc_set_u8(state+PC_ANIM_HEADER,fc_get_u8(header));
    fc_clip_select(state,index,forward?1:UINT32_MAX,0);
    fc_set_u32(state+PC_ANIM_BUDGET,0);
    fc_set_u8(state+PC_ANIM_FLAGS,0);
}

static void commands(uint32_t actor,uint32_t state) {
    for (unsigned i=0;i<FC_INBOX_SIZE;) {
        uint32_t pair=pc_inbox_slot(actor,i);
        uint8_t opcode=fc_get_u8(pair);
        if (!opcode) break;
        FcFrameCommand action=fc_frame_command(opcode);
        if (action==FC_PASS) { ++i; continue; }
        uint8_t value=fc_get_u8(pair+PC_MESSAGE_ARGUMENT);
        if (action==FC_SELECT_CLIP) {
            fc_clip_select(state,value,1,0);
        } else {
            uint8_t flags=fc_get_u8(state+PC_ANIM_FLAGS);
            fc_set_u8(state+PC_ANIM_FLAGS,fc_frame_flags(action,flags));
            fc_set_u16(state+PC_ANIM_FRAME,value);
        }
        fc_remove_message(actor,i);
    }
}

typedef struct {
    uint32_t cursor,packet;
} FrameEvents;

static void append_event(FrameEvents *events,uint32_t clip,uint32_t state) {
    uint16_t event=fc_get_u16(clip+PC_CLIP_EVENT);
    if (!event || !fc_event_fits(events->cursor)) return;
    if ((event&FC_EVENT_FRAME_MASK)!=fc_get_u16(state+PC_ANIM_FRAME)) return;
    events->packet|=fc_event_payload(event,events->cursor);
    events->cursor+=FC_EVENT_BITS;
}

static uint16_t other_end(uint32_t clip,uint16_t end) {
    return fc_clip_end_sum(fc_get_u16(clip+PC_CLIP_FIRST),fc_get_u16(clip+PC_CLIP_LAST))-end;
}

uint32_t fc_clip_step(uint32_t actor,uint32_t state,uint32_t elapsed,uint32_t selector) {
    if (!fc_get_u32(state+PC_ANIM_TABLE)) return 0;
    if (actor) commands(actor,state);
    if (fc_get_u8(state+PC_ANIM_FLAGS)&FC_FRAME_HOLD) return 0;
    FrameEvents events={1,0};
    uint32_t clip=fc_get_u32(state+PC_ANIM_CLIP);
    for (;;) {
        uint8_t flags=fc_get_u8(state+PC_ANIM_FLAGS);
        if (flags&FC_FRAME_INITIAL) {
            fc_set_u8(state+PC_ANIM_FLAGS,flags&~FC_FRAME_INITIAL);
            append_event(&events,clip,state);
        }
        enum FcClipMode mode=fc_clip_mode(fc_get_u8(clip+PC_CLIP_KIND));
        if (mode==FC_CLIP_STILL) {
            append_event(&events,clip,state);
            return events.packet;
        }
        if (mode==FC_CLIP_ABSOLUTE) {
            int16_t from=fc_get_u16(clip+PC_CLIP_FIRST),to=fc_get_u16(clip+PC_CLIP_LAST);
            fc_set_u16(state+PC_ANIM_FRAME,from+fc_clip_sample(from,to,elapsed));
            return events.packet;
        }
        uint8_t options=fc_get_u8(clip+PC_CLIP_OPTIONS);
        if (options&FC_CLIP_RANDOM_NEXT) selector=fc_clip_choice(fc_random_primary());
        if (!fc_get_u8(state+PC_ANIM_DIRECTION)) return events.packet;
        if (options&FC_CLIP_JITTER) elapsed=fc_clip_jitter(elapsed,fc_random_primary());
        uint32_t budget=fc_get_u32(state+PC_ANIM_BUDGET)+elapsed;
        fc_set_u32(state+PC_ANIM_BUDGET,budget);
        elapsed=0;
        for (;;) {
            uint32_t period=fc_get_u32(clip+PC_CLIP_PERIOD);
            if (!fc_clip_due(budget,period)) return events.packet;
            int8_t movement=fc_get_u8(state+PC_ANIM_DIRECTION);
            FcClipAdvance step=fc_clip_advance(budget,period,fc_get_u16(state+PC_ANIM_FRAME),movement);
            fc_set_u16(state+PC_ANIM_FRAME,step.frame);
            fc_set_u32(state+PC_ANIM_BUDGET,step.remainder);
            append_event(&events,clip,state);

            uint16_t end=fc_get_u16(state+PC_ANIM_END);
            int past=fc_clip_past_end((int16_t)step.frame,(int16_t)end,movement);
            enum FcClipEnd mode_end=fc_clip_end(fc_get_u8(clip+PC_CLIP_END_MODE));
            if (mode_end==FC_CLIP_FOLLOW && past) {
                events.packet|=1;
                uint8_t next=fc_get_u8(clip+pc_clip_successor(selector));
                if (next!=fc_get_u8(state+PC_ANIM_INDEX)) {
                    clip=fc_clip_select(state,next,FC_CLIP_CARRY,FC_FRAME_INITIAL);
                    break;
                }
                fc_set_u16(state+PC_ANIM_FRAME,other_end(clip,end));
                append_event(&events,clip,state);
            } else if (mode_end==FC_CLIP_BOUNCE && step.frame==end) {
                fc_set_u8(state+PC_ANIM_DIRECTION,fc_clip_reverse(movement));
                fc_set_u16(state+PC_ANIM_END,other_end(clip,end));
            } else if (mode_end==FC_CLIP_FINISH && past) {
                fc_set_u16(state+PC_ANIM_FRAME,end);
                append_event(&events,clip,state);
                events.packet|=1;
            }
            budget=fc_get_u32(state+PC_ANIM_BUDGET);
        }
    }
}

void fc_frame_bounds(uint32_t instance,uint32_t frame) {
    if ((uint32_t)(int16_t)fc_get_u16(instance+PC_SHAPE_FRAME)==frame) return;
    uint32_t model=fc_get_u32(instance+PC_SHAPE_MODEL);
    fc_set_u16(instance+PC_SHAPE_FRAME,frame);
    uint32_t box=pc_contact_boxes(fc_get_u32(model+PC_MODEL_CONTACT_BOXES),frame);
    uint32_t radius=(int16_t)fc_get_u16(box+PC_BOX_VOLUME_RADIUS);
    fc_set_u32(instance+PC_SHAPE_VOLUME_RADIUS,radius<<4);
    box=pc_contact_boxes(fc_get_u32(model+PC_MODEL_CONTACT_BOXES),frame);
    fc_set_u16(instance+PC_SHAPE_HEIGHT,fc_get_u16(box+PC_BOX_EXTENT+2));
    box=pc_contact_boxes(fc_get_u32(model+PC_MODEL_CONTACT_BOXES),frame);
    fc_set_u16(instance+PC_SHAPE_RADIUS,fc_get_u16(box+PC_BOX_RADIUS));
}

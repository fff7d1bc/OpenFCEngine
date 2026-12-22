/* PC animation semantics. Endpoints are signed shorts. A queued frame
   number is an unsigned byte, including 255. */
#include "native_anim.h"
#include "math/native_vector.h"

/* Only a successor request carries the old clock. Even a reverse start
   initializes the current frame to the descriptor's first frame. */
FcClipStart fc_clip_start(uint32_t request) {
    int forward=(int32_t)request>0;
    return (FcClipStart){forward?1:UINT8_MAX,forward,request==FC_CLIP_CARRY};
}
enum FcClipMode fc_clip_mode(uint8_t kind) {
    if (!kind) return FC_CLIP_STILL;
    return kind==3?FC_CLIP_ABSOLUTE:FC_CLIP_CLOCKED;
}
enum FcClipEnd fc_clip_end(uint8_t control) {
    switch (control) {
    case 0: return FC_CLIP_FOLLOW;
    case 1: return FC_CLIP_BOUNCE;
    case 2: return FC_CLIP_FINISH;
    default: return FC_CLIP_CONTINUE;
    }
}
FcClipAdvance fc_clip_advance(uint32_t budget,uint32_t period,uint16_t frame,int8_t movement) {
    return (FcClipAdvance){budget-period,(uint16_t)(frame+movement)};
}
/* Compare in a full word. A short that wrapped from 32767 to -32768
   does not equal the unwrapped endpoint plus one. */
int fc_clip_past_end(int16_t frame,int16_t end,int8_t movement) {
    return frame==end+movement;
}
uint8_t fc_clip_reverse(uint8_t movement) {
    return (uint8_t)(0u-movement);
}
uint16_t fc_clip_end_sum(uint16_t first,uint16_t last) {
    return (uint16_t)(first+last);
}
int fc_anim_descending(uint32_t from,uint32_t to) {
    return (from^0x8000u)>(to^0x8000u);
}
uint8_t fc_frame_flags(FcFrameCommand action,uint8_t flags) {
    if (action==FC_HOLD_FRAME) return flags|FC_FRAME_HOLD;
    if (action==FC_RESUME_FRAME) return flags&~FC_FRAME_HOLD;
    return flags;
}
int fc_event_fits(uint32_t cursor) {
    return (cursor>>31) || cursor<=FC_EVENT_CURSOR_LIMIT;
}
uint32_t fc_event_payload(uint32_t event,uint32_t cursor) {
    return (event>>10&63u)<<(cursor&31);
}

uint32_t fc_clip_choice(uint32_t draw) {
    uint32_t sample=draw&63;
    return (sample>21)+(sample>42);
}
uint32_t fc_clip_jitter(uint32_t increment,uint32_t draw) {
    uint32_t change=(128u-(draw&255))*increment;
    return increment+fc_shift_signed(change,9);
}
uint32_t fc_clip_sample(uint32_t from,uint32_t to,uint32_t blend) {
    return fc_shift_signed((to-from)*blend,16);
}
int fc_clip_due(uint32_t budget,uint32_t period) {
    return (budget^0x80000000u)>(period^0x80000000u);
}

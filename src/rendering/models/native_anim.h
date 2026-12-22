#ifndef FC_NATIVE_ANIM_H
#define FC_NATIVE_ANIM_H
#include <stdint.h>

enum {
    FC_FRAME_INITIAL=1, FC_FRAME_HOLD=2, FC_CLIP_JITTER=0x20, FC_CLIP_RANDOM_NEXT=0x40,
    FC_CLIP_CARRY=2, FC_EVENT_CURSOR_LIMIT=25, FC_EVENT_BITS=6, FC_EVENT_FRAME_MASK=1023
};
enum FcClipMode { FC_CLIP_STILL, FC_CLIP_CLOCKED, FC_CLIP_ABSOLUTE };
enum FcClipEnd { FC_CLIP_FOLLOW, FC_CLIP_BOUNCE, FC_CLIP_FINISH, FC_CLIP_CONTINUE };
typedef struct {
    uint8_t direction;
    int use_last, carry;
} FcClipStart;
typedef struct {
    uint32_t remainder;
    uint16_t frame;
} FcClipAdvance;

FcClipStart fc_clip_start(uint32_t request);
enum FcClipMode fc_clip_mode(uint8_t kind);
enum FcClipEnd fc_clip_end(uint8_t control);
FcClipAdvance fc_clip_advance(uint32_t budget,uint32_t period,uint16_t frame,int8_t movement);
int fc_clip_past_end(int16_t frame,int16_t end,int8_t movement);
uint8_t fc_clip_reverse(uint8_t movement);
uint16_t fc_clip_end_sum(uint16_t first,uint16_t last);
typedef enum { FC_PASS, FC_SELECT_CLIP, FC_RESUME_FRAME, FC_HOLD_FRAME } FcFrameCommand;
int fc_anim_descending(uint32_t from,uint32_t to);
/* The ordinary clock executes these commands. A terminal animation
   removes the same commands before the clock can see them. */
static inline FcFrameCommand fc_frame_command(uint32_t opcode) {
    switch (opcode) {
    case 0x32:return FC_SELECT_CLIP;
    case 0x33:return FC_RESUME_FRAME;
    case 0x34:return FC_HOLD_FRAME;
    default:return FC_PASS;
    }
}
uint8_t fc_frame_flags(FcFrameCommand action,uint8_t flags);
uint32_t fc_event_payload(uint32_t event,uint32_t cursor);
int fc_event_fits(uint32_t cursor);
uint32_t fc_clip_choice(uint32_t draw);
uint32_t fc_clip_jitter(uint32_t increment,uint32_t draw);
uint32_t fc_clip_sample(uint32_t from,uint32_t to,uint32_t blend);
int fc_clip_due(uint32_t budget,uint32_t period);
#endif

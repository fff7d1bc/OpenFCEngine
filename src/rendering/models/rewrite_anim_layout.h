/* Live actor animation and the variable-length table of 16-byte clips.
   Frame numbers are signed shorts. A queued replacement frame is a byte. */
#ifndef FC_REWRITE_ANIM_LAYOUT_H
#define FC_REWRITE_ANIM_LAYOUT_H
#include "native_anim.h"
#include "gameplay/scripts/native_messages.h"
#include "gameplay/scripts/rewrite_message_layout.h"

enum {
    PC_ANIM_TABLE=0, PC_ANIM_CLIP=4, PC_ANIM_BUDGET=8, /* u32 */
    PC_ANIM_FRAME=12, PC_ANIM_END=14,                 /* i16 */
    PC_ANIM_DIRECTION=16,                            /* i8 */
    PC_ANIM_INDEX=17, PC_ANIM_HEADER=18, PC_ANIM_FLAGS=19
};
enum {
    PC_CLIP_NEXT=0, PC_CLIP_KIND=1, PC_CLIP_END_MODE=2, PC_CLIP_OPTIONS=3,
    PC_CLIP_FIRST=4, PC_CLIP_LAST=6, PC_CLIP_ALT_ONE=8, PC_CLIP_ALT_TWO=9,
    PC_CLIP_EVENT=10, PC_CLIP_PERIOD=12, PC_CLIP_BYTES=16
};
static inline unsigned pc_clip_successor(unsigned selector) {
    return selector==0?PC_CLIP_NEXT:selector==1?PC_CLIP_ALT_ONE:PC_CLIP_ALT_TWO;
}
#endif

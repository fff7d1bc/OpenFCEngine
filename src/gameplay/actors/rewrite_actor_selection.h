/* Shared solo and dual actor selection. A resume enters with its frame
   already set up. Preserve every live reread around the per-actor work. */
#ifndef FC_REWRITE_ACTOR_SELECTION_H
#define FC_REWRITE_ACTOR_SELECTION_H
#include "gameplay/rewrite_session_layout.h"
#include "native_actor_selection.h"
#include "gameplay/scripts/native_commands.h"
#include "gameplay/scripts/rewrite_message_layout.h"
#include "gameplay/player/rewrite_player_frame.h"

enum {
    PC_SELECTION_FOCUS=0x511c08,
    PC_SELECTION_DEADLINE=0x4a2a9c, PC_ACTIVE_LIMIT=0x50e424
};
/* Both frames begin with the saved registers, count, radius and first
   center. Only the dual frame stores the output cursor in a local slot. */
enum {
    PC_PICK_COUNT=16, PC_PICK_RADIUS=20, PC_PICK_X=24, PC_PICK_Z=28,
    PC_SOLO_DUE=32, PC_SOLO_DISTANCE=36, PC_SOLO_BEST=40,
    PC_PAIR_X=32, PC_PAIR_Z=36, PC_PAIR_DUE=40, PC_PAIR_DISTANCE=44,
    PC_PAIR_CURSOR=48, PC_PAIR_BEST=52, PC_PAIR_DX=56
};
enum PcSelectionStart { PC_PICK_BEGIN, PC_PICK_VISIT, PC_PICK_APPEND };

typedef struct {
    enum FcSelectionView view;
    uint32_t (*word)(uint32_t);
    uint32_t (*byte)(uint32_t);
    void (*store)(uint32_t,uint32_t);
    int (*visit)(uint32_t frame);
} PcSelection;

static inline void pc_selection_capacity(const PcSelection *ops,uint32_t session) {
    uint32_t mode=ops->word(session+PC_SESSION_MODE);
    uint32_t configured=mode==FC_SESSION_ASSAULT?0:ops->word(session+PC_SESSION_PLAYERS);
    unsigned limit=fc_selection_capacity(ops->view,mode,configured);
    /* Outside PA the two-center path publishes 200 before the optional
       second write. Preserve that first store even when both will run. */
    if (ops->view==FC_TWO_CENTERS && mode!=FC_SESSION_ASSAULT) {
        ops->store(PC_ACTIVE_LIMIT,FC_SELECTION_NORMAL);
        if (limit==FC_SELECTION_NORMAL) return;
    }
    ops->store(PC_ACTIVE_LIMIT,limit);
}

static inline int pc_select_actor(const PcSelection *ops,uint32_t f) {
    g_eax=ops->word(g_esi+PC_ACTOR_FLAGS);
    uint32_t radius=(g_eax&FC_ACTOR_FORCE_ACTIVE)?0:MEM32(f+PC_PICK_RADIUS);
    FcActorAdmission a=fc_select_actor(g_eax,g_ecx,radius);
    g_eax=a.flags;
    ops->store(g_esi+PC_ACTOR_FLAGS,g_eax);
    return a.selected;
}

/* Called only within the smaller range. Equal distances keep the earlier
   actor. The best actor and its distance survive a capacity restart. */
static inline void pc_selection_script(const PcSelection *ops,uint32_t f) {
    int pair=ops->view==FC_TWO_CENTERS;
    uint32_t distance=f+(pair?PC_PAIR_DISTANCE:PC_SOLO_DISTANCE);
    g_edx=MEM32(f+(pair?PC_PAIR_DUE:PC_SOLO_DUE));
    if (fc_selection_script(g_edx,g_eax) &&
        fc_selection_candidate(ops->byte(g_esi+PC_ACTOR_CLASS)) &&
        (int32_t)g_ecx<(int32_t)MEM32(distance)) {
        MEM32(distance)=g_ecx;
        MEM32(f+(pair?PC_PAIR_BEST:PC_SOLO_BEST))=g_esi;
    }
}

static inline void pc_build_selection(const PcSelection *ops,uint32_t f,enum PcSelectionStart phase) {
    int pair=ops->view==FC_TWO_CENTERS;
    for (;;) {
        if (phase==PC_PICK_BEGIN) {
            g_eax=ops->word(PC_MISSION_CLOCK);
            g_ecx=ops->word(PC_SELECTION_DEADLINE);
            FcSelectionTick tick=fc_selection_tick(g_eax,g_ecx);
            if (tick.due) {
                g_eax=tick.deadline;
                MEM32(f+(pair?PC_PAIR_DUE:PC_SOLO_DUE))=1;
                ops->store(PC_SELECTION_DEADLINE,g_eax);
            }
            g_esi=ops->word(PC_ACTOR_HEAD);
            if (pair) MEM32(f+PC_PAIR_CURSOR)=PC_ACTIVE_SLOTS;
            else g_ebx=PC_ACTIVE_SLOTS;
            MEM32(f+PC_PICK_COUNT)=0;
            phase=PC_PICK_VISIT;
        }
        if (phase==PC_PICK_VISIT && !g_esi) break;
        /* Visit writes the selected flag before the capacity check.
           With 202 actors at one point and a limit of 200, the first 201
           pass the range test on each retry. Only 200 get slots and the
           last actor is never visited. A callback can change the limit
           or the next link, so both loads stay here. */
        if (phase==PC_PICK_APPEND || ops->visit(f)) {
            g_ecx=MEM32(f+PC_PICK_COUNT);
            g_eax=ops->word(PC_ACTIVE_LIMIT);
            if ((int32_t)g_ecx>=(int32_t)g_eax) {
                FcSelectionRetry retry=fc_tighten_selection(MEM32(f+PC_PICK_RADIUS));
                g_eax=retry.radius;
                MEM32(f+PC_PICK_RADIUS)=g_eax;
                if (!retry.restart) break;
                phase=PC_PICK_BEGIN;
                continue;
            }
            if (pair) {
                g_eax=MEM32(f+PC_PAIR_CURSOR);
                g_edx=g_ecx+1;
                ops->store(g_eax,g_esi);
                g_eax+=4;
                MEM32(f+PC_PICK_COUNT)=g_edx;
                MEM32(f+PC_PAIR_CURSOR)=g_eax;
            } else {
                ops->store(g_ebx,g_esi);
                MEM32(f+PC_PICK_COUNT)=++g_ecx;
                g_ebx+=4;
            }
        }
        g_esi=ops->word(g_esi+PC_ACTOR_NEXT);
        phase=PC_PICK_VISIT;
    }
    g_eax=MEM32(f+(pair?PC_PAIR_BEST:PC_SOLO_BEST));
    g_edx=MEM32(f+PC_PICK_COUNT);
    player_test(g_eax);
    ops->store(PC_ACTIVE_COUNT,g_edx);
}
#endif

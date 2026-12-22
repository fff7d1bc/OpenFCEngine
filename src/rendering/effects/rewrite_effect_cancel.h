/* Both cancellation entries walk the active buckets, then the proximity
   requests. Pending births have their own list and are never visited. */
#ifndef FC_REWRITE_EFFECT_CANCEL_H
#define FC_REWRITE_EFFECT_CANCEL_H
#include "native_effectsvc.h"
#include "rewrite_effect_layout.h"
#include "core/abi/rewrite_transfer.h"

/* Preserve the observer and three call sites of each entry. */
typedef struct {
    enum FcEffectCancelScope scope;
    uint32_t (*word)(uint32_t);
    uint32_t (*byte)(uint32_t);
    void (*store)(uint32_t,uint32_t);
    void (*store8)(uint32_t,uint32_t);
    void (*call)(uint32_t,void (*)(void),uint32_t,unsigned);
    uint32_t stop,free_head,free_after;
} PcEffectCancel;

/* Both frames reuse saved ECX for the previous request. Only the
   ID-specific entry has a second argument. Read it again for each match. */
enum { PC_CANCEL_PREVIOUS=16, PC_CANCEL_ID=28 };

static inline void pc_cancel_instance(const PcEffectCancel *ops,uint32_t f) {
    if (ops->scope==FC_FX_CANCEL_BY_ID) {
        g_eax=ops->word(g_esi+PC_FX_DEFINITION);
        g_ecx=ops->byte(g_eax+PC_FX_DEF_ID);
        g_eax=MEM32(f+PC_CANCEL_ID);
        if (g_ecx!=g_eax) return;
    }

    /* A missing or detached attachment matches a null owner. A detached
       transform occupies the same storage as the live owner pointer. */
    g_eax=ops->word(g_esi+PC_FX_ATTACHMENT);
    if (g_eax) {
        g_ecx=fc_frame_low8(g_ecx,ops->byte(g_eax+PC_FX_LINK_KIND));
        g_eax=(uint8_t)g_ecx?0:ops->word(g_eax+PC_FX_LINK_OWNER);
    }
    if (g_eax!=g_ebp) return;

    uint32_t mode=ops->byte(g_esi+PC_FX_MODE);
    switch (fc_effect_cancel_action(ops->scope,mode)) {
    case FC_FX_CANCEL_STOP:
        fc_frame_test8(mode,ops->scope==FC_FX_CANCEL_BY_ID?FC_FX_MODE_STOP:g_ebx);
        MEM32(f-4)=g_esi;
        ops->call(ops->stop,FC_ENTRY(fc_guest_effectstop),f-8,1);
        break;
    case FC_FX_CANCEL_MARK:
        ops->store8(g_esi+PC_FX_FLAGS,ops->byte(g_esi+PC_FX_FLAGS)|FC_FX_REMOVE);
        break;
    case FC_FX_CANCEL_KEEP:
        break;
    }
}

static inline void pc_cancel_requests(const PcEffectCancel *ops,uint32_t f) {
    g_eax=ops->word(PC_FX_PROXIMITY);
    player_test(g_eax);
    while (g_eax) {
        g_ecx=ops->word(g_eax+PC_FX_REQUEST_OWNER);
        g_esi=ops->word(g_eax+PC_FX_REQUEST_NEXT);
        int match=g_ecx==g_ebp;
        if (match && ops->scope==FC_FX_CANCEL_BY_ID) {
            g_ecx=MEM32(f+PC_CANCEL_ID);
            g_edx=ops->byte(g_eax+PC_FX_REQUEST_ID);
            match=g_edx==g_ecx;
        }
        /* Keep the same predecessor over consecutive removals. The
           release sees the relinked list and an isolated request. */
        if (match) {
            g_ecx=MEM32(f+PC_CANCEL_PREVIOUS);
            player_test(g_ecx);
            ops->store(g_ecx?g_ecx+PC_FX_REQUEST_NEXT:PC_FX_PROXIMITY,g_esi);
            MEM32(f-4)=g_eax;
            ops->store(g_eax+PC_FX_REQUEST_NEXT,0);
            ops->call(g_ecx?ops->free_after:ops->free_head,FC_ENTRY(fc_guest_poolfree),f-8,1);
        } else MEM32(f+PC_CANCEL_PREVIOUS)=g_eax;
        g_eax=g_esi;
        player_test(g_esi);
    }
}

static inline void pc_cancel_effects(const PcEffectCancel *ops,uint32_t f) {
    MEM32(f+PC_CANCEL_PREVIOUS)=0;
    g_ebx=FC_FX_MODE_STOP;
    for (g_edi=PC_FX_ACTIVE;g_edi<PC_FX_ACTIVE_END;g_edi+=4) {
        g_esi=ops->word(g_edi);
        while (g_esi) {
            pc_cancel_instance(ops,f);
            /* A stop callback may have changed the active link. */
            g_esi=ops->word(g_esi+PC_FX_NEXT);
        }
    }
    pc_cancel_requests(ops,f);
}
#endif

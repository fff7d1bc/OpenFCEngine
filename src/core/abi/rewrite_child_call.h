#ifndef FC_REWRITE_CHILD_CALL_H
#define FC_REWRITE_CHILD_CALL_H
#include <stddef.h>
#include "rewrite_transfer.h"

typedef void (*FcChildObserver)(uint32_t site,unsigned after);

/* Arguments are already on the guest stack above the return slot. The
   observer sees the caller before writing the return address and after
   restoring its owner. Clean up from the stack position the child left. */
static inline void fc_frame_call(uint32_t site,void (*child)(void),uint32_t slot,
                                 unsigned pop,FcChildObserver on_child_call) {
    uint32_t parent=g_cur_func;
    g_esp=slot+4;
    if (on_child_call) on_child_call(site,0);
    MEM32(slot)=RECOMP_RETADDR;
    g_esp=slot;
    child();
    g_cur_func=parent;
    if (on_child_call) on_child_call(site,1);
    fc_frame_drop_words(pop);
}
#endif

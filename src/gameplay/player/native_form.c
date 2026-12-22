/* Walking and hovering share a transition. Preserve the last active
   animation at either endpoint until the blend has crossed it. */
#include "native_form.h"
#include "math/native_vector.h"

FcFormInput fc_form_input(uint32_t retained,uint8_t suppress) {
    /* Suppression discards only the local copy. A previous request may
       still start a change even without a new toggle. */
    uint32_t local=suppress?0:retained;
    return (FcFormInput){local,(local&FC_FORM_TOGGLE)==FC_FORM_TOGGLE};
}

FcFormAnimation fc_form_start(uint32_t blend) {
    /* Any nonzero blend starts the reverse animation, including a
       partial blend. Both clips receive a full-width signed direction. */
    return (FcFormAnimation){2,12,blend?UINT32_MAX:1};
}

FcFormStep fc_form_step(uint32_t old,uint32_t delta,uint8_t direction) {
    int reverse=(direction&128)!=0;
    uint32_t step=delta*160u;
    if (reverse) step=0u-step;
    uint32_t raw=old+step;
    int negative=(raw>>31)!=0;
    int complete=reverse?negative:!negative && raw>FC_FORM_UNIT;
    return (FcFormStep){step,raw,reverse?0:FC_FORM_UNIT,reverse,complete};
}

uint32_t fc_form_height(uint32_t blend) {
    /* The original conversion truncates high bits before sign extension. */
    return fc_shift_signed(blend<<12,16);
}

uint32_t fc_mover_actions(uint32_t actions) {
    return (actions&FC_FORM_OPPOSING)==FC_FORM_OPPOSING?actions&~(uint32_t)FC_FORM_OPPOSING:actions;
}

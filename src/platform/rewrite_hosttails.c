/* Shared-return service adapters for the private Windows player.
   The HLE provider inherits the original return word, arguments, owner
   and flags. No new call frame is pushed. In particular, enumeration can
   run a guest callback with the same parent that entered this thunk. */
#include "gameplay/player/rewrite_player_frame.h"
#include "rewrite_hosttails.h"

static inline void ht_jump(uint32_t entry,uint32_t slot) {
    (void)entry;
    /* Read even if the previous invocation used the same import. */
    uint32_t target=MEM32(slot);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t service=RECOMP_RESOLVE_SITE(target);
    if (service) {
        service();
    } else if (target!=RECOMP_RETADDR &&
               (!recomp_eh_jump_hook || !recomp_eh_jump_hook(target))) {
        recomp_itail_miss(target);
    }
}

void fc_guest_drawcreatehost(void) { ht_jump(0x460cde,0x51444c); }
void fc_guest_soundcreatehost(void) { ht_jump(0x460ce4,0x514460); }
void fc_guest_soundenumhost(void) { ht_jump(0x460cea,0x514464); }
void fc_guest_inputcreatehost(void) { ht_jump(0x4645b8,0x514458); }
void fc_guest_drawenumhost(void) { ht_jump(0x483ada,0x514450); }

/* The two CRT slots 497eb8 and 497ec4 share this default math-error
   callback. Return zero without inspecting the exception record. Its
   caller owns the one incoming pointer, unlike the imports above. */
void fc_guest_mathdefaulthost(void) {
    g_eax=0;
    player_test(0);
    g_esp+=4;
}

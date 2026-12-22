/* The private local build has no network transport. Its normal menu
 * still polls for messages before it reads the local input devices. */
#ifndef FC_REWRITE_DESKTOP_H
#define FC_REWRITE_DESKTOP_H
#include <stdlib.h>

void hle_fatal(const char *fmt,...);

static inline void fc_desktop_reject(uint32_t site) {
    hle_fatal("unsupported PC device path at %08x",site);
    abort();
}

static inline void fc_local_poll(void) {
    uint32_t role=MEM32(0x511fa0);
    if ((int32_t)role>=0) fc_desktop_reject(0x401990);
    const uint32_t sp=g_esp;
    MEM32(sp-36)=g_ebx;
    MEM32(sp-40)=g_esi;
    MEM32(sp-44)=g_edi;
    g_eax=(role&~255u)|1;
    g_flag_k=FK_ADD;
    g_flag_a=sp-32;
    g_flag_b=32;
    g_flag_cf=(sp<32);
    g_esp=sp+4;
}
#endif

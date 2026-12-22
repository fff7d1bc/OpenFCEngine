/* The startup call requests binary64 precision in the simulated x87 unit.
 * Its input mask and arguments are fixed. Leave the host FPU alone. */
#ifndef FC_REWRITE_PRECISION_H
#define FC_REWRITE_PRECISION_H

static void fc_crt_set_precision(void) {
    const uint32_t sp=g_esp;
    const uint32_t old=g_fpu_cw;
    /* Keep exception masks, rounding and infinity control. The original
     * conversion drops reserved bits (including bit 6 of the initial 027F). */
    const uint32_t next=(old&0x1c3fu)|0x0200u;

    /* The CRT represents the same settings with a separate set of flags.
     * Its precision result is always _PC_53. */
    const uint32_t precision=0x10000u;
    const uint32_t status=precision | ((old&0x0c00u)>>2) | ((old&0x1000u)<<6)
        | ((old&1u)<<4) | ((old&2u)<<18) | ((old&4u)<<1)
        | ((old&8u)>>1) | ((old&16u)>>3) | ((old&32u)>>5);

    /* Preserve the final guest scratch values as well as the live frame. */
    MEM32(sp-4)=0x30000u;
    MEM32(sp-8)=precision;
    MEM32(sp-12)=RECOMP_RETADDR;
    MEM32(sp-16)=next;
    MEM32(sp-20)=precision;
    MEM32(sp-24)=RECOMP_RETADDR;
    MEM32(sp-28)=g_ebp;
    MEM32(sp-32)=precision|old;
    MEM32(sp-36)=g_esi;
    MEM32(sp-40)=status;
    MEM32(sp-44)=RECOMP_RETADDR;
    MEM32(sp-48)=g_ebx;

    g_fpu_cw=(uint16_t)next;
    g_eax=g_edx=status;
    g_ecx=precision;
    g_flag_k=FK_ADD;
    g_flag_a=sp-8;
    g_flag_b=8;
    g_flag_cf=(sp<8);
    g_esp=sp+4;
}
#endif

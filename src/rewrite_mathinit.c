/* CRT division check, floating-point initialization and the guest
   timer's floor helper. Retain the preview's precision provider and
   exception boundaries. No CPU queries or changes to the host FP mode. */
#include "rewrite_mathinit_frame.h"

enum {
    MI_MODULE_NAME=0x484814, MI_FEATURE_NAME=0x4847f8,
    MI_FIND_MODULE=0x5145f4, MI_FIND_SYMBOL=0x5144b8,
    MI_MARGIN=0x4847f0, MI_BAD_DIVIDER=0x4cd698, MI_FLOOR_CW=0x4953e4
};

#include "rewrite_precision.h"
void fc_guest_mathstartup(void) {
    mi_call(0x477f30,FC_ENTRY(fc_guest_formatinit));
    mi_call(0x477f35,FC_ENTRY(fc_guest_testdivision));
    mi_put(MI_BAD_DIVIDER,g_eax);

    /* This fixed-argument child already has a native implementation
       with the original scratch layout. It has no guest entry probe. */
    mi_boundary(0x477f3f,0);
    mi_push(RECOMP_RETADDR);
    fc_crt_set_precision();
    mi_boundary(0x477f3f,1);
    /* FNCLEX has no effect on values, TOP or the control word. The
       preview runtime carries no sticky exception register. */
    g_esp+=4;
}

/* The feature lookup falls through a tail jump to this same routine.
   Preserve the caller's saved return and the two local FP spills. */
static void mi_probe(void) {
    uint32_t sp=g_esp;
    mi_push(g_ebp);
    g_ebp=g_esp;
    player_sub(g_esp,24);
    g_esp-=24;
    mi_save(sp-12,3145727.);
    mi_save(sp-20,4195835.);
    mi_fp_push(mathinit_division_residue(g_fpu_cw));
    mi_save(sp-28,mi_fp_pop());
    mi_fp_push(mi_load(sp-28));
    double limit=mi_constant(MI_MARGIN);
    double residual=mi_fp_pop();
    uint32_t status=mathinit_compare(residual,limit,mi_top());
    if (status&0x4100) {
        g_eax=0;
        player_test(0);
    } else {
        g_eax=1;
        player_flags(FK_NARROW(FK_TEST,24),status<<16,0x41000000,0);
    }
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_divisionprobe(void) { mi_probe(); }

void fc_guest_testdivision(void) {
    mi_push(MI_MODULE_NAME);
    mi_method(0x47ba75,MI_FIND_MODULE,0);
    player_test(g_eax);
    if (g_eax) {
        mi_push(MI_FEATURE_NAME);
        mi_push(g_eax);
        mi_method(0x47ba85,MI_FIND_SYMBOL,0);
        player_test(g_eax);
        if (g_eax) {
            mi_push(0);
            mi_method(0x47ba91,g_eax,1);
            g_esp+=4;
            return;
        }
    }
    mi_probe();
}

void fc_guest_setrounding(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    MEM32(sp-8)=g_ecx;
    MEM16(sp-8)=g_fpu_cw;
    uint32_t mask=MEM32(sp+8);
    uint32_t value=MEM32(sp+4);
    g_ecx=MEM32(sp-8);
    g_edx=mathinit_control(g_ecx,value,mask);
    MEM32(sp+8)=g_edx;
    player_test(g_edx);
    g_eax=((g_ecx&0xffffu)^0x8000u)-0x8000u;
    g_fpu_cw=MEM16(sp+8);
    g_esp=sp+4;
}

void fc_guest_roundintegral(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    player_sub(sp-4,8);
    double x=mi_load(sp+4);
    mi_fp_push(mathinit_integral(x,g_fpu_cw));
    mi_save(sp-12,mi_fp_pop());
    mi_fp_push(mi_load(sp-12));
    g_esp=sp+4;
}

#include "rewrite_clock.h"
void fc_guest_counterfloor(void) {
    g_eax=mi_word(MI_FLOOR_CW);
    player_sub(g_esp,8);
    g_esp-=8;
    mi_push(g_ebx);
    mi_push(g_esi);
    mi_push(g_edi);
    mi_push(0xffff);
    mi_push(g_eax);
    mi_call(0x477fa1,FC_ENTRY(fc_guest_setrounding));

    /* The PC inspects an unaligned dword starting at byte six of the
       argument. Only the biased exponent bits survive the mask. */
    uint32_t high;
    memcpy(&high,(const void *)ADDR(g_esp+38),sizeof high);
    g_esi=MEM32(g_esp+36);
    g_edi=MEM32(g_esp+32);
    g_esp+=8;
    g_ecx=high&0x7ff0u;
    g_ebx=g_eax;
    player_sub(g_ecx,0x7ff0);
    mi_push(g_esi);
    mi_push(g_edi);
    if (g_ecx==0x7ff0) fc_clock_reject(0x477fc7);
    mi_call(0x478030,FC_ENTRY(fc_guest_roundintegral));

    /* Reload the stored result before comparing it with the original
       argument. Retain physical TOP in FNSTSW and the low byte of BL
       when the inexact comparison also tests the old exception mask. */
    mi_save(g_esp+20,mi_fp_pop());
    mi_fp_push(mi_load(g_esp+20));
    double source=mi_load(g_esp+32);
    double integral=mi_fp_pop();
    g_esp+=8;
    uint32_t status=mathinit_compare(integral,source,mi_top());
    g_eax=(g_eax&0xffff0000u)|status;
    if (status&0x4000u) {
        player_flags(FK_NARROW(FK_TEST,24),status<<16,0x40000000,0);
    } else {
        player_flags(FK_NARROW(FK_TEST,24),g_ebx<<24,0x20000000,0);
        if (!(g_ebx&0x20)) {
            g_edx=MEM32(g_esp+16);
            g_eax=MEM32(g_esp+12);
            mi_push(g_ebx);
            mi_push(g_edx);
            mi_push(g_eax);
            mi_push(g_esi);
            mi_push(g_edi);
            mi_push(11);
            mi_push(16);
            fc_clock_reject(0x47807a);
        }
    }
    mi_push(0xffff);
    mi_push(g_ebx);
    mi_call(0x478056,FC_ENTRY(fc_guest_setrounding));
    mi_fp_push(mi_load(g_esp+20));
    g_esp+=8;
    g_edi=MEM32(g_esp);
    g_esi=MEM32(g_esp+4);
    g_ebx=MEM32(g_esp+8);
    g_esp+=12;
    mi_drop(8);
    g_esp+=4;
}

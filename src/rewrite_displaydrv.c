/* Windows software display path. Keep each entry guard even for
   inactive displays. No hardware library or accelerator service is linked. */
#include "rewrite_displaydrv_frame.h"
#include "rewrite_display_layout.h"
#include "native_display_policy.h"

static inline int drv_active(void) {
    g_eax=drv_low(g_eax,drv_byte(PC_DISPLAY_ACTIVE));
    drv_test_low(g_eax);
    return (uint8_t)g_eax!=0;
}
static inline void drv_status_ok(void) {
    g_eax=0;
    player_test(0);
}

static FcDisplaySubmission drv_submission(int active,int clear) {
    if (!active) return fc_display_submit(0,0,clear);
    (void)drv_byte(PC_DISPLAY_GLIDE);
    (void)drv_byte(PC_DISPLAY_THRASH);
    g_eax=drv_low(g_eax,drv_byte(PC_DISPLAY_SUSPENDED));
    drv_test_low(g_eax);
    return fc_display_submit(1,(uint8_t)g_eax,clear);
}

static void drv_finish(FcDisplaySubmission submission) {
    if (submission.code==FC_DISPLAY_OK) drv_status_ok();
    else g_eax=submission.code;
}

void fc_guest_presentclear(void) {
    FC_DISPLAYDRV_SELECT();
    const uint32_t sp=g_esp;
    int active=drv_active();
    if (active) MEM32(sp-4)=g_esi;
    FcDisplaySubmission submission=drv_submission(active,1);
    if (submission.action==FC_DISPLAY_PRESENT_CLEAR) {
        g_esi=MEM32(sp+4);
        DRV_CALL(sp-4,0x415112,FC_ENTRY(fc_guest_presentframe),g_esi);
        DRV_CALL(sp-4,0x41511b,FC_ENTRY(fc_guest_fillback),g_esi);
    }
    drv_finish(submission);
    if (active) g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_presentonly(void) {
    FC_DISPLAYDRV_SELECT();
    const uint32_t sp=g_esp;
    FcDisplaySubmission submission=drv_submission(drv_active(),0);
    if (submission.action==FC_DISPLAY_PRESENT_ONLY)
        DRV_CALL(sp,0x4153dc,FC_ENTRY(fc_guest_presentframe),UINT32_MAX);
    drv_finish(submission);
    g_esp=sp+4;
}

void fc_guest_patternbank(void) {
    FC_DISPLAYDRV_SELECT();
    uint32_t sp=g_esp,pool=drv_word(PC_DISPLAY_TEXELS);
    MEM32(sp-16)=g_ebx;
    MEM32(sp-20)=g_ebp;
    g_ebp=MEM32(sp+4);
    MEM32(sp-24)=g_esi;
    g_esi=pool+DRV_BANK_START;
    MEM32(sp+4)=DRV_BANK_WORDS-1;
    MEM32(sp-28)=g_edi;
    g_edi=MEM32(sp+8);
    MEM32(sp-4)=pool+0x1a0000;
    g_eax=MEM32(sp+4);
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=0;
    /* In software mode no palette or index is fetched. The first
       argument doubles as the countdown. AX keeps its initial word.
       The four planes each receive twelve 64-pixel rows plus edging. */
    do {
        (void)drv_byte(PC_DISPLAY_GLIDE);
        (void)drv_byte(PC_DISPLAY_THRASH);
        uint32_t column=MEM8(sp+4)&(DRV_BANK_COLUMNS-1);
        drv_put(g_esi,g_eax);
        g_esi+=2;
        if (!column) {
            uint32_t phase=(MEM32(sp-12)+1)&3;
            drv_put(g_esi,g_eax);
            MEM32(sp-12)=phase;
            g_esi=drv_advance(g_esi,phase);
        }
        g_ecx=MEM32(sp+4)-1;
        MEM32(sp+4)=g_ecx;
    } while (!(g_ecx>>31));
    g_eax=MEM32(sp-8);
    drv_copy_tail(g_eax);
    g_ecx=drv_byte(PC_DISPLAY_GLIDE);
    g_eax=drv_low(g_eax,drv_byte(PC_DISPLAY_THRASH));
    g_edi=MEM32(sp-28);
    g_esi=MEM32(sp-24);
    g_ebp=MEM32(sp-20);
    g_ebx=MEM32(sp-16);
    player_add(sp-12,12);
    g_esp=sp+4;
}

void fc_guest_restorebanks(void) {
    FC_DISPLAYDRV_SELECT();
    uint32_t sp=g_esp;
    (void)drv_byte(PC_DISPLAY_GLIDE);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    (void)drv_byte(PC_DISPLAY_THRASH);
    g_edi=MEM32(sp-8);
    drv_status_ok();
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_displaypause(void) {
    FC_DISPLAYDRV_SELECT();
    if (drv_active()) {
        (void)drv_byte(PC_DISPLAY_GLIDE);
        (void)drv_byte(PC_DISPLAY_THRASH);
        drv_status_ok();
    } else g_eax=FC_DISPLAY_ERROR;
    g_esp+=4;
}

void fc_guest_displayresume(void) {
    FC_DISPLAYDRV_SELECT();
    uint32_t sp=g_esp;
    int running=drv_active();
    MEM32(sp-36)=g_esi;
    if (running) {
        (void)drv_byte(PC_DISPLAY_GLIDE);
        g_ecx=drv_low(g_ecx,drv_byte(PC_DISPLAY_THRASH));
    }
    g_eax=running?FC_DISPLAY_OK:FC_DISPLAY_ERROR;
    g_esi=MEM32(sp-36);
    player_add(sp-32,32);
    g_esp=sp+4;
}

/* Cache GetDeviceCaps once, and use the exact signed multiply flags
   across the next query just as in the direct desktop setup routine. */
static void drv_measure(uint32_t frame) {
    DRV_SLOT(frame,0x415be6,PC_WIN_GET_DC,0);
    g_edi=drv_word(PC_WIN_DEVICE_CAPS);
    g_esi=g_eax;
    DRV_CACHED(frame,0x415bf7,g_edi,g_esi,PC_WIN_BITS_PIXEL);
    g_ebp=g_eax;
    DRV_CACHED(frame,0x415bfe,g_edi,g_esi,PC_WIN_PLANES);
    uint32_t old=recomp_eflags(g_flag_k,g_flag_a,g_flag_b,g_flag_cf,1);
    uint32_t flags=old;
    g_ebp=di_desktop_bits(g_ebp,g_eax,&flags);
    if (old!=flags) player_flags(FK_EFLAGS,flags,0,flags&1);
    DRV_CACHED(frame,0x415c06,g_edi,g_esi,PC_WIN_HORZ_RES);
    g_ebx=g_eax;
    DRV_CACHED(frame,0x415c0d,g_edi,g_esi,PC_WIN_VERT_RES);
    g_edi=g_eax;
    uint32_t dc=g_esi;
    g_esi=0;
    player_test(0);
    DRV_SLOT(frame,0x415c15,PC_WIN_RELEASE_DC,0,dc);
    DRV_CALL(frame,0x415c1e,FC_ENTRY(fc_guest_desktoplimit),g_ebx,g_edi,g_ebp);
}

static int drv_start(uint32_t frame) {
    uint32_t mode=drv_word(PC_DISPLAY_RENDERER);
    g_ebx=1;
    drv_zero(PC_DISPLAY_GLIDE);
    drv_zero(PC_DISPLAY_THRASH);
    g_eax=drv_word(PC_DISPLAY_WINDOW);
    player_sub(mode,g_esi);
    DRV_SLOT(frame,0x415c8c,PC_WIN_SHOW,g_eax,PC_WIN_SHOW_DEFAULT);
    /* Showing the window can replace the handle. Preserve the fresh
       lookup and all but the low byte of the final mode parameter. */
    g_ecx=drv_word(PC_DISPLAY_WINDOW);
    DRV_SLOT(frame,0x415c99,PC_WIN_UPDATE,g_ecx);
    if (!drv_byte(PC_DISPLAY_GLIDE)) (void)drv_byte(PC_DISPLAY_THRASH);
    g_eax=drv_low(g_eax,drv_byte(PC_DISPLAY_GLIDE));
    drv_test_low(g_eax);
    g_ecx=drv_low(g_ecx,drv_byte(PC_DISPLAY_FULL));
    /* The software desktop starts in a logical 640x480, 16-bit mode.
       The host window and enhanced renderer choose their own sizes. */
    DRV_CALL(frame,0x415dd6,FC_ENTRY(fc_guest_displaysetup),640,480,16,g_ecx,g_ebx);
    drv_test_low(g_eax);
    if (!(uint8_t)g_eax) return 0;
    DRV_NOARGS(frame,0x415dec,FC_ENTRY(fc_guest_modehighest));
    return 1;
}

void fc_guest_desktopsetup(void) {
    FC_DISPLAYDRV_SELECT();
    uint32_t frame=g_esp-16;
    MEM32(frame+12)=g_ebx;
    MEM32(frame+8)=g_ebp;
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
    drv_measure(frame);
    if (drv_active() || drv_start(frame)) drv_status_ok();
    else g_eax=FC_DISPLAY_ERROR;
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_ebp=MEM32(frame+8);
    g_ebx=MEM32(frame+12);
    g_esp=frame+20;
}

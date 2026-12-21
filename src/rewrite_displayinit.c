/* Legacy display setup. Host choices and previews are made
   outside these adapters. All public state belongs to the guest. */
#include "rewrite_displayinit_frame.h"
#include "rewrite_display_layout.h"
#include "native_display_policy.h"

void fc_guest_displayrelease(void) {
    const uint32_t sp=g_esp;
    g_eax=di_word(PC_DISPLAY_CLIPPER);
    MEM32(sp-4)=g_esi;
    g_esi=0;
    if (g_eax) {
        player_sub(g_eax,0);
        g_ecx=di_word(g_eax);
        DI_SLOT(sp-4,0x41315f,g_ecx+PC_COM_RELEASE,g_eax);
        di_put(PC_DISPLAY_CLIPPER,0);
    }
    g_eax=di_word(PC_DISPLAY_BACK);
    if (g_eax) {
        player_sub(g_eax,0);
        g_edx=di_word(g_eax);
        DI_SLOT(sp-4,0x413174,g_edx+PC_COM_RELEASE,g_eax);
        di_put(PC_DISPLAY_BACK,0);
    }
    g_eax=di_word(PC_DISPLAY_FRONT);
    player_sub(g_eax,0);
    if (g_eax) {
        g_ecx=di_word(g_eax);
        DI_SLOT(sp-4,0x413189,g_ecx+PC_COM_RELEASE,g_eax);
        di_put(PC_DISPLAY_FRONT,0);
        di_put(PC_DISPLAY_BACK,0);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_displaygdi(void) {
    const uint32_t sp=g_esp,caps=sp-PC_CAPS_BYTES;
    g_eax=di_low(g_eax,di_byte(PC_DISPLAY_ACTIVE));
    if ((uint8_t)g_eax) {
        g_eax=di_low(g_eax,di_byte(PC_DISPLAY_SUSPENDED));
        if (!(uint8_t)g_eax) {
            g_eax=di_word(PC_DISPLAY_DEVICE);
            if (g_eax) {
                player_test(g_eax);
                g_eax=caps;
                DI_CALL(caps,0x4131c6,FC_ENTRY(fc_guest_displaycaps),caps);
                if ((uint8_t)g_eax==1) {
                    g_eax=MEM32(caps+PC_CAPS_FLAGS);
                    if (g_eax&PC_CAPS_GDI) {
                        di_test_byte(g_eax>>8,PC_CAPS_GDI>>8);
                        g_eax=di_word(PC_DISPLAY_DEVICE);
                        g_ecx=di_word(g_eax);
                        DI_SLOT(caps,0x4131e3,g_ecx+PC_DDRAW_FLIP_TO_GDI,g_eax);
                    }
                }
            }
        }
    }
    player_add(caps,PC_CAPS_BYTES);
    g_esp=sp+4;
}

void fc_guest_displaycaps(void) {
    const uint32_t sp=g_esp;
    uint32_t suspended=di_byte(PC_DISPLAY_SUSPENDED);
    di_test_byte(0,0);
    if (suspended) g_eax=di_low(g_eax,0);
    else {
        g_eax=MEM32(sp+4);
        di_put(g_eax,PC_CAPS_BYTES);
        g_ecx=di_word(PC_DISPLAY_DEVICE);
        g_edx=di_word(g_ecx);
        DI_SLOT(sp,0x413212,g_edx+PC_DDRAW_GET_CAPS,g_ecx,g_eax,0);
        player_test(g_eax);
        g_eax=di_low(g_eax,!g_eax);
    }
    g_esp=sp+4;
}

void fc_guest_displayfill(void) {
    const uint32_t sp=g_esp,fx=sp-PC_BLT_BYTES;
    g_eax=di_low(g_eax,di_byte(PC_DISPLAY_ACTIVE));
    if ((uint8_t)g_eax) {
        g_eax=di_low(g_eax,di_byte(PC_DISPLAY_SUSPENDED));
        if (!(uint8_t)g_eax) {
            di_test_al();
            g_edx=fx;
            MEM32(fx+PC_BLT_COLOR)=MEM32(sp+4);
            g_eax=di_word(PC_DISPLAY_FRONT);
            MEM32(fx)=PC_BLT_BYTES;
            g_ecx=di_word(g_eax);
            DI_SLOT(fx,0x41325d,g_ecx+PC_SURFACE_BLT,g_eax,0,0,0,PC_DDBLT_WAIT_COLORFILL,fx);
        }
    }
    player_add(fx,PC_BLT_BYTES);
    g_esp=sp+4;
}

void fc_guest_displaybind(void) {
    g_eax=MEM32(g_esp+4);
    di_put(PC_DISPLAY_DEVICE,g_eax);
    g_esp+=4;
}

void fc_guest_modeavailable(void) {
    uint32_t index=MEM32(g_esp+4);
    g_eax=di_low(5*index,di_byte(pc_display_mode(index)+PC_MODE_AVAILABLE));
    g_esp+=4;
}

void fc_guest_modeclear(void) {
    for (unsigned i=0;i<DI_MODES;i++) di_store_byte(pc_display_mode(i)+PC_MODE_AVAILABLE,0);
    g_eax=pc_display_mode(DI_MODES)+PC_MODE_AVAILABLE;
    player_sub(g_eax,g_eax);
    g_esp+=4;
}

/* Each recognized mode stores the latest matching enumeration index.
   A 15-bit descriptor shares the same table entry as 16-bit. */
void fc_guest_modematch(void) {
    const uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    uint32_t width=MEM32(sp+8),bits=di_storage_bits(MEM32(sp+16));
    g_edx=MEM32(sp+12);
    for (g_ecx=0;g_ecx<DI_MODES;g_ecx++) {
        uint32_t offset=di_mode_offset(g_ecx),row=PC_DISPLAY_MODES+offset;
        if (di_word(row+PC_MODE_WIDTH)!=width || di_word(row+PC_MODE_HEIGHT)!=g_edx ||
            di_word(row+PC_MODE_BITS)!=bits) continue;
        g_eax=offset;
        g_ecx=MEM32(sp+4);
        player_shift(offset,0);
        di_store_byte(row+PC_MODE_AVAILABLE,1);
        di_put(row+PC_MODE_ENUM_INDEX,g_ecx);
        g_esp=sp+4;
        return;
    }
    g_eax=pc_display_mode(DI_MODES)+PC_MODE_HEIGHT;
    player_sub(g_eax,g_eax);
    g_esp=sp+4;
}

void fc_guest_modehighest(void) {
    g_ecx=DI_MODES-1;
    g_eax=pc_display_mode(g_ecx)+PC_MODE_AVAILABLE;
    while (g_eax>=PC_DISPLAY_MODES+PC_MODE_AVAILABLE) {
        uint32_t available=di_byte(g_eax);
        if (available) {
            di_compare_byte(available,0);
            di_put(PC_DISPLAY_HIGHEST,g_ecx);
            g_esp+=4;
            return;
        }
        g_eax-=PC_MODE_BYTES;
        --g_ecx;
    }
    player_sub(g_eax,PC_DISPLAY_MODES+PC_MODE_AVAILABLE);
    di_put(PC_DISPLAY_HIGHEST,0);
    g_esp+=4;
}

void fc_guest_displaybars(void) {
    const uint32_t sp=g_esp;
    g_eax=di_word(PC_DISPLAY_LEFT);
    if (!g_eax) g_eax=di_word(PC_DISPLAY_TOP);
    player_test(g_eax);
    if (g_eax) {
        g_eax=di_word(PC_DISPLAY_RENDERER);
        player_test(g_eax);
        if (!g_eax) DI_CALL(sp,0x41350d,FC_ENTRY(fc_guest_displayfill),0);
    }
    g_esp=sp+4;
}

/* DirectDraw's stdcall callback publishes the last row before reporting
   capacity reached. The descriptor pointer belongs to the enumerator. */
void fc_guest_moderecord(void) {
    const uint32_t sp=g_esp;
    g_ecx=di_word(PC_DISPLAY_COUNT);
    g_edx=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    const uint32_t entry=PC_DISPLAY_ENUMERATED+PC_ENUM_BYTES*g_ecx++;
    di_put(entry+PC_ENUM_WIDTH,di_word(g_edx+PC_DESC_WIDTH));
    di_put(entry+PC_ENUM_HEIGHT,di_word(g_edx+PC_DESC_HEIGHT));
    g_edx=di_word(g_edx+PC_DESC_FORMAT+PC_FORMAT_BITS);
    di_put(entry+PC_ENUM_BITS,g_edx);
    player_sub(g_ecx,DI_RECORDS);
    di_put(PC_DISPLAY_COUNT,g_ecx);
    g_eax=fc_display_less(g_ecx,DI_RECORDS);
    g_esp=sp+12;
}

void fc_guest_desktoplimit(void) {
    const uint32_t sp=g_esp;
    g_edx=MEM32(sp+8);
    MEM32(sp-4)=g_esi;
    const uint32_t width=MEM32(sp+4);
    g_ecx=0;
    for (;g_ecx<DI_MODES;g_ecx++) {
        uint32_t row=pc_display_mode(g_ecx);
        g_eax=row+PC_MODE_HEIGHT;
        uint32_t a=di_word(row+PC_MODE_WIDTH),b=width;
        if (!fc_display_less(b,a)) {
            a=di_word(g_eax);
            b=g_edx;
            if (!fc_display_less(b,a)) continue;
        }
        /* An undersized desktop produces -1. DEC preserves the carry
           of the signed comparison that stopped the search. */
        player_flags(FK_DEC,g_ecx,1,a<b);
        di_put(PC_DISPLAY_LIMIT,--g_ecx);
        g_esp=sp+4;
        return;
    }
    g_eax=pc_display_mode(DI_MODES)+PC_MODE_HEIGHT;
    player_sub(g_eax,g_eax);
    di_put(PC_DISPLAY_LIMIT,DI_MODES-1);
    g_esp=sp+4;
}

/* The descriptor is shared by the flipping and separate-surface paths.
   STOSD clears precisely its 27 words. Locals preceding it are separate. */
static void di_surface_desc(uint32_t frame) {
    const uint32_t desc=frame+20;
    g_eax=0;
    g_edi=desc;
    g_ecx=DI_DESC_SIZE/4;
    player_test(0);
    for (unsigned i=0;i<DI_DESC_SIZE;i+=4) MEM32(desc+i)=0;
    g_edi=desc+DI_DESC_SIZE;
    g_ecx=0;
    MEM32(frame+4)=0;
    MEM32(frame+12)=0;
    MEM32(frame+8)=0;
    MEM32(desc)=DI_DESC_SIZE;
}
static int di_primary(uint32_t frame,FcDisplayPrimary primary) {
    uint32_t desc=frame+20;
    g_eax=di_word(PC_DISPLAY_DEVICE);
    g_edx=desc;
    MEM32(desc+PC_DESC_FLAGS)=primary.flags;
    if (primary.back_count) MEM32(desc+PC_DESC_BACK_COUNT)=primary.back_count;
    MEM32(desc+PC_DESC_CAPS)=primary.caps;
    g_ecx=di_word(g_eax);
    uint32_t site=primary.back_count?0x413cef:0x413d4c;
    DI_SLOT(frame,site,g_ecx+PC_DDRAW_CREATE_SURFACE,g_eax,desc,frame+4,0);
    player_test(g_eax);
    if (fc_display_warn_mode(primary,g_eax)) {
        player_sub(g_eax,FC_DISPLAY_UNSUPPORTED_MODE);
        g_eax=di_word(PC_DISPLAY_WINDOW);
        DI_SLOT(frame,0x413d70,PC_WIN_MESSAGE_BOX,g_eax,0x48aef0,0x48af2c,16);
        return 0;
    }
    return !g_eax;
}
static int di_attached_buffer(uint32_t frame) {
    g_eax=MEM32(frame+4);
    g_edx=frame+16;
    MEM32(frame+16)=PC_DDSCAPS_BACKBUFFER;
    g_ecx=di_word(g_eax);
    DI_SLOT(frame,0x413d13,g_ecx+PC_SURFACE_GET_ATTACHED,g_eax,g_edx,frame+12);
    return !g_eax;
}
static int di_separate_buffer(uint32_t frame,uint32_t sp) {
    g_ecx=MEM32(sp+20);
    g_edx=MEM32(sp+8);
    g_eax=MEM32(sp+4);
    DI_CALL(frame,0x413d97,FC_ENTRY(fc_guest_bitmapsurface),g_eax,g_edx,g_ecx,0);
    MEM32(frame+12)=g_eax;
    player_test(g_eax);
    if (!g_eax) return 0;
    g_eax=di_word(PC_DISPLAY_DEVICE);
    g_edx=frame+8;
    g_ecx=di_word(g_eax);
    DI_SLOT(frame,0x413db8,g_ecx+PC_DDRAW_CREATE_CLIPPER,g_eax,0,g_edx,0);
    player_test(g_eax);
    if (g_eax) return 0;
    g_eax=MEM32(frame+8);
    g_edx=di_word(PC_DISPLAY_WINDOW);
    g_ecx=di_word(g_eax);
    DI_SLOT(frame,0x413dcf,g_ecx+PC_CLIPPER_SET_WINDOW,g_eax,0,g_edx);
    player_test(g_eax);
    if (g_eax) return 0;
    g_eax=MEM32(frame+4);
    g_edx=MEM32(frame+8);
    g_ecx=di_word(g_eax);
    DI_SLOT(frame,0x413de2,g_ecx+PC_SURFACE_SET_CLIPPER,g_eax,g_edx);
    return !g_eax;
}
void fc_guest_displaybuffers(void) {
    const uint32_t sp=g_esp,frame=sp-128;
    MEM32(frame)=g_edi;
    g_esp=frame;
    di_surface_desc(frame);
    unsigned full=MEM8(sp+16);
    unsigned hardware=full?di_byte(PC_DISPLAY_HARDWARE):0;
    unsigned system=hardware?MEM8(sp+20):0;
    di_test_byte(system,system);
    FcDisplayPrimary primary=fc_display_primary(full,hardware,system);
    if (di_primary(frame,primary) &&
        (primary.back_count?di_attached_buffer(frame):di_separate_buffer(frame,sp))) {
        g_eax=MEM32(frame+4);
        g_ecx=MEM32(frame+12);
        g_edx=MEM32(frame+8);
        di_put(PC_DISPLAY_FRONT,g_eax);
        di_put(PC_DISPLAY_BACK,g_ecx);
        di_put(PC_DISPLAY_CLIPPER,g_edx);
        g_eax=di_low(g_eax,1);
    } else g_eax=di_low(g_eax,0);
    g_edi=MEM32(frame);
    player_add(frame+4,124);
    g_esp=sp+4;
}

static uint32_t di_shifted_row(uint32_t index) {
    uint32_t offset=di_mode_offset(index);
    player_shift(offset,(5*index>>30)&1);
    return offset;
}
/* Scan upward for exact availability byte 1. If no further entry is
   supported, probe highest+1. A failed probe chooses row four. */
static void di_fullscreen_choice(uint32_t frame) {
    const uint32_t last=pc_display_mode(DI_MODES-1)+PC_MODE_AVAILABLE;
    g_esi=di_word(PC_DISPLAY_REQUEST);
    g_eax=pc_display_mode(g_esi)+PC_MODE_AVAILABLE;
    for (;;) {
        g_ecx=di_low(g_ecx,di_byte(g_eax));
        di_compare_byte(g_ecx,1);
        FcDisplayScan step=fc_display_scan(g_ecx,!fc_display_less(g_eax,last));
        if (step==FC_DISPLAY_PROBE) break;
        if (step==FC_DISPLAY_FALLBACK) {
            player_sub(g_eax,last);
            g_eax=di_word(PC_DISPLAY_HIGHEST);
            di_put(PC_DISPLAY_REQUEST,g_eax);
            g_esi=g_eax+1;
            break;
        }
        ++g_esi;
        g_eax+=PC_MODE_BYTES;
    }
    DI_CALL(frame,0x4135ed,FC_ENTRY(fc_guest_modeavailable),g_esi);
    if ((uint8_t)g_eax) g_ecx=di_word(PC_DISPLAY_REQUEST);
    else {
        g_ecx=g_esi=DI_DEFAULT;
        di_put(PC_DISPLAY_REQUEST,DI_DEFAULT);
    }
    if (g_esi==g_ecx) {
        g_eax=g_ecx=0;
        di_put(PC_DISPLAY_TOP,0);
        di_put(PC_DISPLAY_LEFT,0);
    } else {
        uint32_t source=pc_display_mode(g_esi);
        g_edx=di_mode_offset(g_ecx);
        uint32_t requested=PC_DISPLAY_MODES+g_edx;
        g_ecx=di_word(source+PC_MODE_WIDTH);
        g_eax=di_word(source+PC_MODE_HEIGHT);
        g_edi=di_word(requested+PC_MODE_WIDTH);
        g_ecx=di_half_margin(g_ecx,g_edi);
        g_edi=di_word(requested+PC_MODE_HEIGHT);
        g_eax=di_half_margin(g_eax,g_edi);
        di_put(PC_DISPLAY_LEFT,g_ecx);
        di_put(PC_DISPLAY_TOP,g_eax);
    }
    g_esi=di_shifted_row(g_esi);
    uint32_t row=PC_DISPLAY_MODES+g_esi;
    uint32_t bottom=fc_display_last_pixel(g_eax,di_word(row+PC_MODE_HEIGHT));
    g_edx=fc_display_last_pixel(g_ecx,di_word(row+PC_MODE_WIDTH));
    DI_SLOT(frame,0x41367d,PC_WIN_SET_RECT,PC_DISPLAY_REGION,g_ecx,g_eax,g_edx,bottom);
    g_eax=di_word(row+PC_MODE_BITS);
    g_ecx=di_word(row+PC_MODE_HEIGHT);
    g_edx=di_word(row+PC_MODE_WIDTH);
    DI_CALL(frame,0x4136cc,FC_ENTRY(fc_guest_displaysetup),g_edx,g_ecx,g_eax,1,1);
}
void fc_guest_modeselect(void) {
    const uint32_t sp=g_esp,frame=sp-8;
    MEM32(sp-4)=g_esi;
    MEM32(frame)=g_edi;
    g_esp=frame;
    unsigned full=MEM8(sp+4);
    int require_one=1;
    if (full) di_fullscreen_choice(frame);
    else {
        uint32_t request=di_word(PC_DISPLAY_REQUEST);
        g_ecx=di_word(PC_DISPLAY_LIMIT);
        FcDisplayWindowMode mode=fc_display_window_mode(request,g_ecx);
        require_one=mode.limited;
        uint32_t row=PC_DISPLAY_MODES+di_shifted_row(mode.index);
        g_ecx=di_word(row+PC_MODE_BITS);
        g_edx=di_word(row+PC_MODE_HEIGHT);
        g_eax=di_word(row+PC_MODE_WIDTH);
        DI_CALL(frame,mode.limited?0x4136cc:0x4136fc,FC_ENTRY(fc_guest_displaysetup),g_eax,g_edx,g_ecx,0,1);
    }
    if (require_one) di_compare_byte(g_eax,1);
    if (!fc_display_mode_accepted(require_one,g_eax)) {
        g_eax=di_low(g_eax,0);
        di_test_al();
    } else g_eax=di_low(g_eax,1);
    g_edi=MEM32(frame);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

enum {
    DI_SETUP_FRAME=192, DI_LOCAL_DRIVER=16, DI_LOCAL_RECT=20,
    DI_LOCAL_WORK=DI_LOCAL_RECT+PC_RECT_BYTES,
    DI_LOCAL_FORMAT=DI_LOCAL_WORK+PC_RECT_BYTES,
    DI_LOCAL_DESC=DI_LOCAL_FORMAT+PC_FORMAT_BYTES
};
_Static_assert(DI_LOCAL_DESC+DI_DESC_SIZE==DI_SETUP_FRAME,"saved displaysetup frame");

/* The desktop metrics are retrieved through the same cached procedure.
   The signed multiply defines only carry and overflow before the next
   service. Keep the existing lazy representation when both already match. */
static void di_measure_desktop(uint32_t frame) {
    DI_SLOT(frame,0x413868,PC_WIN_GET_DC,0);
    g_edi=di_word(PC_WIN_DEVICE_CAPS);
    g_esi=g_eax;
    DI_CACHED(frame,0x413879,g_edi,g_esi,PC_WIN_BITS_PIXEL);
    g_ebp=g_eax;
    DI_CACHED(frame,0x413880,g_edi,g_esi,PC_WIN_PLANES);
    uint32_t previous=recomp_eflags(g_flag_k,g_flag_a,g_flag_b,g_flag_cf,1);
    uint32_t updated=previous;
    g_ebp=di_desktop_bits(g_ebp,g_eax,&updated);
    if (previous!=updated) player_flags(FK_EFLAGS,updated,0,updated&1);
    DI_CACHED(frame,0x413888,g_edi,g_esi,PC_WIN_HORZ_RES);
    g_ebx=g_eax;
    DI_CACHED(frame,0x41388f,g_edi,g_esi,PC_WIN_VERT_RES);
    g_edi=g_eax;
    DI_SLOT(frame,0x413896,PC_WIN_RELEASE_DC,0,g_esi);
    DI_CALL(frame,0x41389f,FC_ENTRY(fc_guest_desktoplimit),g_ebx,g_edi,g_ebp);
    g_ecx=MEM32(frame+DI_LOCAL_DRIVER);
    g_edi=MEM32(frame+DI_SETUP_FRAME+8);
    g_ebp=MEM32(frame+DI_SETUP_FRAME+4);
    g_ebx=MEM32(frame+DI_SETUP_FRAME+16);
}

static void di_enumerate(uint32_t frame) {
    di_put(PC_DISPLAY_COUNT,0);
    g_eax=di_word(g_ecx);
    DI_SLOT(frame,0x41381b,g_eax+PC_DDRAW_ENUM_MODES,g_ecx,PC_DDEDM_STANDARD_VGA,0,0,0x413ea0);
    g_eax=di_word(PC_DISPLAY_RENDERER);
    player_test(g_eax);
    if (g_eax) {
        g_ecx=MEM32(frame+DI_LOCAL_DRIVER);
        return;
    }
    DI_NOARGS(frame,0x41382b,FC_ENTRY(fc_guest_modeclear));
    g_eax=di_word(PC_DISPLAY_COUNT);
    g_edi=0;
    player_test(g_eax);
    if (fc_display_less(0,g_eax)) {
        g_esi=PC_DISPLAY_ENUMERATED+PC_ENUM_HEIGHT;
        do {
            uint32_t row=g_esi-PC_ENUM_HEIGHT;
            g_ecx=di_word(row+PC_ENUM_BITS);
            g_edx=di_word(row+PC_ENUM_HEIGHT);
            g_eax=di_word(row+PC_ENUM_WIDTH);
            DI_CALL(frame,0x41384c,FC_ENTRY(fc_guest_modematch),g_edi,g_eax,g_edx,g_ecx);
            g_eax=di_word(PC_DISPLAY_COUNT);
            ++g_edi;
            g_esi+=PC_ENUM_BYTES;
            player_sub(g_edi,g_eax);
        } while (fc_display_less(g_edi,g_eax));
    }
    DI_NOARGS(frame,0x413861,FC_ENTRY(fc_guest_modehighest));
    di_measure_desktop(frame);
}

/* DirectDrawCreate uses a stdcall thunk. The first call always samples
   its output and the global device again, even on failure. Only the
   successful retry samples them a second time. */
static uint32_t di_create_device(void *context,FcDisplayStep step) {
    uint32_t frame=*(const uint32_t *)context,out=frame+DI_LOCAL_DRIVER;
    const uint32_t args[]={0,out,0};
    int first=step==FC_DISPLAY_FIRST;
    if (first) {
        g_ecx=out;
        player_test(0);
    } else {
        player_test(g_eax);
        g_edx=out;
    }
    di_call(frame,first?0x4137bc:0x4137e2,FC_ENTRY(fc_guest_drawcreatehost),args,3,0);
    if (first || !g_eax) {
        g_ecx=MEM32(out);
        g_edx=di_word(PC_DISPLAY_DEVICE);
    }
    return g_eax;
}

static int di_select_driver(uint32_t frame) {
    uint32_t out=frame+DI_LOCAL_DRIVER;
    g_edx=di_word(PC_DISPLAY_DEVICE);
    g_ebx=MEM32(frame+DI_SETUP_FRAME+16);
    if (g_edx && (uint8_t)g_ebx!=di_byte(PC_DISPLAY_FULL) && !(uint8_t)g_ebx) {
        g_eax=di_low(g_eax,di_byte(PC_DISPLAY_HARDWARE));
        if ((uint8_t)g_eax) {
            di_test_al();
            g_eax=di_word(g_edx);
            DI_SLOT(frame,0x4137a8,g_eax+PC_DDRAW_RESTORE_MODE,g_edx);
            g_edx=di_word(PC_DISPLAY_DEVICE);
        }
    }
    if (g_edx) {
        g_ecx=g_edx;
        g_eax=0;
        MEM32(out)=g_ecx;
    } else if (!fc_display_create_device(di_create_device,&frame)) return 0;
    if (!g_edx && g_ecx) {
        player_test(g_ecx);
        di_enumerate(frame);
    }
    unsigned full=(uint8_t)g_ebx;
    di_test_byte(full,full);
    unsigned hardware=0;
    if (full) {
        hardware=di_byte(PC_DISPLAY_HARDWARE);
        g_eax=di_low(g_eax,hardware);
        di_test_al();
    }
    /* A successful creation must have supplied a real receiver here. */
    g_edx=di_word(g_ecx);
    g_eax=di_word(PC_DISPLAY_WINDOW);
    DI_SLOT(frame,0x4138e4,g_edx+PC_DDRAW_COOPERATE,g_ecx,g_eax,di_cooperation(full,hardware));
    if (g_eax) return 0;
    g_ecx=MEM32(out);
    g_edx=di_word(PC_DISPLAY_WINDOW);
    di_test_byte(full,full);
    di_put(PC_DISPLAY_DEVICE,g_ecx);
    return 1;
}

static int di_exclusive_style(uint32_t frame) {
    DI_SLOT(frame,0x413906,PC_WIN_GET_LONG,g_edx,PC_WIN_STYLE);
    uint32_t style=di_style(g_eax,1);
    player_test(style);
    g_eax=di_word(PC_DISPLAY_WINDOW);
    DI_SLOT(frame,0x41391f,PC_WIN_SET_LONG,g_eax,PC_WIN_STYLE,style);
    g_ecx=di_word(PC_DISPLAY_WINDOW);
    DI_SLOT(frame,0x41392e,PC_WIN_SET_MENU,g_ecx,0);
    g_eax=di_low(g_eax,di_byte(PC_DISPLAY_HARDWARE));
    di_test_al();
    if (!(uint8_t)g_eax) return 1;
    g_ecx=MEM32(frame+DI_SETUP_FRAME+12);
    g_eax=di_word(PC_DISPLAY_DEVICE);
    g_edx=di_word(g_eax);
    DI_SLOT(frame,0x413953,g_edx+PC_DDRAW_SET_MODE,g_eax,g_ebp,g_edi,g_ecx);
    player_test(g_eax);
    return !g_eax;
}

static void di_window_style(uint32_t frame) {
    uint32_t rect=frame+DI_LOCAL_RECT,work=frame+DI_LOCAL_WORK;
    g_esi=di_word(PC_WIN_GET_LONG);
    DI_CACHED(frame,0x413969,g_esi,g_edx,PC_WIN_STYLE);
    uint32_t style=di_style(g_eax,0);
    player_test(style);
    g_eax=di_word(PC_DISPLAY_WINDOW);
    DI_SLOT(frame,0x41397e,PC_WIN_SET_LONG,g_eax,PC_WIN_STYLE,style);
    g_ecx=di_word(PC_DISPLAY_MENU);
    g_edx=di_word(PC_DISPLAY_WINDOW);
    DI_SLOT(frame,0x413992,PC_WIN_SET_MENU,g_edx,g_ecx);
    g_eax=rect;
    DI_SLOT(frame,0x4139a3,PC_WIN_SET_RECT,rect,0,0,g_ebp,g_edi);
    g_ecx=di_word(PC_DISPLAY_WINDOW);
    DI_CACHED(frame,0x4139b2,g_esi,g_ecx,PC_WIN_EX_STYLE);
    /* GetMenu has one argument. The extended style stays on the guest
       stack, as does the menu-present flag while reading the new style. */
    g_edx=di_word(PC_DISPLAY_WINDOW);
    MEM32(frame-4)=g_eax;
    DI_SLOT(frame-4,0x4139bc,PC_WIN_GET_MENU,g_edx);
    uint32_t menu=g_eax!=0;
    player_sub(0,0u-menu);
    MEM32(frame-8)=menu;
    g_eax=di_word(PC_DISPLAY_WINDOW);
    DI_CACHED(frame-8,0x4139d1,g_esi,g_eax,PC_WIN_STYLE);
    g_ecx=rect;
    DI_SLOT(frame-8,0x4139d9,PC_WIN_ADJUST_RECT,rect,g_eax);

    g_edx=MEM32(rect+PC_RECT_BOTTOM)-MEM32(rect+PC_RECT_TOP);
    g_ecx=di_word(PC_DISPLAY_WINDOW);
    g_eax=MEM32(rect+PC_RECT_RIGHT);
    player_sub(g_eax,MEM32(rect+PC_RECT_LEFT));
    g_eax-=MEM32(rect+PC_RECT_LEFT);
    g_esi=di_word(PC_WIN_SET_POSITION);
    DI_CACHED(frame,0x413a0a,g_esi,g_ecx,0,0,0,g_eax,g_edx,PC_WIN_RESIZE_ONLY);
    g_edx=di_word(PC_DISPLAY_WINDOW);
    DI_CACHED(frame,0x413a1f,g_esi,g_edx,PC_WIN_NOT_TOPMOST,0,0,0,0,PC_WIN_ZORDER_ONLY);
    g_eax=work;
    DI_SLOT(frame,0x413a2c,PC_WIN_SYSTEM_PARAMETERS,PC_WIN_GET_WORK_AREA,0,work,0);
    g_edx=di_word(PC_DISPLAY_WINDOW);
    g_ecx=rect;
    DI_SLOT(frame,0x413a3e,PC_WIN_GET_RECT,g_edx,rect);
    g_eax=MEM32(rect+PC_RECT_LEFT);
    g_ecx=MEM32(work+PC_RECT_LEFT);
    if (fc_display_clip_pixels(g_eax,g_ecx)) MEM32(rect+PC_RECT_LEFT)=g_eax=g_ecx;
    g_ecx=MEM32(rect+PC_RECT_TOP);
    g_edx=MEM32(work+PC_RECT_TOP);
    player_sub(g_ecx,g_edx);
    if (fc_display_clip_pixels(g_ecx,g_edx)) MEM32(rect+PC_RECT_TOP)=g_ecx=g_edx;
    uint32_t x=g_eax;
    g_eax=di_word(PC_DISPLAY_WINDOW);
    DI_CACHED(frame,0x413a78,g_esi,g_eax,0,x,g_ecx,0,0,PC_WIN_POSITION_ONLY);
}

static void di_sample_format(uint32_t frame) {
    g_eax=di_word(PC_DISPLAY_FRONT);
    g_edx=frame+DI_LOCAL_FORMAT;
    MEM32(g_edx)=PC_FORMAT_BYTES;
    g_ecx=di_word(g_eax);
    DI_SLOT(frame,0x413abc,g_ecx+PC_SURFACE_GET_FORMAT,g_eax,g_edx);
    uint32_t format=frame+DI_LOCAL_FORMAT;
    uint32_t red=MEM32(format+PC_FORMAT_RED),green=0,blue=0;
    if (red==0xf800) {
        green=MEM32(format+PC_FORMAT_GREEN);
        if (green==0x7e0) {
            g_eax=blue=MEM32(format+PC_FORMAT_BLUE);
            /* This provisional store is observable even when blue fails. */
            di_store_byte(PC_DISPLAY_RGB565,1);
        }
    }
    if (!di_mask565(red,green,blue)) di_store_byte(PC_DISPLAY_RGB565,0);
}

static int di_describe(uint32_t frame,uint32_t surface,uint32_t site) {
    g_eax=di_word(surface);
    g_esi=DI_DESC_SIZE;
    g_edx=frame+DI_LOCAL_DESC;
    MEM32(g_edx)=DI_DESC_SIZE;
    MEM32(g_edx+PC_DESC_FLAGS)=PC_DDSD_PITCH;
    g_ecx=di_word(g_eax);
    DI_SLOT(frame,site,g_ecx+PC_SURFACE_GET_DESC,g_eax,g_edx);
    player_test(g_eax);
    return !g_eax;
}

static unsigned di_install_surfaces(uint32_t frame) {
    const uint32_t sp=frame+DI_SETUP_FRAME;
    g_eax=MEM32(sp+20);
    di_store_byte(PC_DISPLAY_SYSTEM,g_eax);
    DI_CALL(frame,0x413a8c,FC_ENTRY(fc_guest_displaybuffers),g_ebp,g_edi,2,g_ebx,g_eax);
    g_ebx=di_low(g_ebx,1);
    if ((uint8_t)g_eax!=1) return 0;
    di_compare_byte(g_eax,g_ebx);
    di_sample_format(frame);
    unsigned full=MEM8(sp+16);
    di_compare_byte(full,g_ebx);
    if (full==1) DI_NOARGS(frame,0x413af2,FC_ENTRY(fc_guest_displaygdi));
    if (!di_describe(frame,PC_DISPLAY_FRONT,0x413b15)) return FC_DISPLAY_ERROR;
    g_eax=MEM32(frame+DI_LOCAL_DESC+PC_DESC_PITCH);
    di_put(PC_DISPLAY_FRONT_PITCH,g_eax);
    /* The primary pointer reset follows the secondary pointer load. */
    g_eax=di_word(PC_DISPLAY_BACK);
    di_put(PC_DISPLAY_FRONT_BITS,0);
    g_edx=frame+DI_LOCAL_DESC;
    MEM32(g_edx)=g_esi;
    MEM32(g_edx+PC_DESC_FLAGS)=PC_DDSD_PITCH;
    g_ecx=di_word(g_eax);
    DI_SLOT(frame,0x413b55,g_ecx+PC_SURFACE_GET_DESC,g_eax,g_edx);
    player_test(g_eax);
    if (g_eax) return FC_DISPLAY_ERROR;
    g_eax=MEM32(frame+DI_LOCAL_DESC+PC_DESC_PITCH);
    g_ecx=di_low(g_ecx,MEM8(sp+16));
    g_edx=MEM32(sp+12);
    di_put(PC_DISPLAY_BACK_PITCH,g_eax);
    g_eax=di_word(PC_DISPLAY_WINDOW);
    di_put(PC_DISPLAY_BACK_BITS,0);
    di_store_byte(PC_DISPLAY_FULL,g_ecx);
    di_put(PC_DISPLAY_WIDTH,g_ebp);
    di_put(PC_DISPLAY_HEIGHT,g_edi);
    di_put(PC_DISPLAY_DEPTH,g_edx);
    di_store_byte(PC_DISPLAY_ACTIVE,g_ebx);
    DI_CALL(frame,0x413bae,FC_ENTRY(fc_guest_clientupdate),g_eax);
    /* The guest samples this byte before popping the HWND argument.
       It is still the fourth setup word, independent of surface policy. */
    g_eax=di_low(g_eax,MEM8(sp+16));
    di_test_al();
    if ((uint8_t)g_eax) {
        DI_SLOT(frame,0x413bcc,PC_WIN_SET_RECT,PC_DISPLAY_CLIENT,0,0,g_ebp,g_edi);
    } else {
        g_ecx=di_word(PC_DISPLAY_WINDOW);
        DI_SLOT(frame,0x413be0,PC_WIN_CLIENT_RECT,g_ecx,PC_DISPLAY_CLIENT);
        g_edx=di_word(PC_DISPLAY_WINDOW);
        g_esi=di_word(PC_WIN_CLIENT_TO_SCREEN);
        DI_CACHED(frame,0x413bf8,g_esi,g_edx,PC_DISPLAY_CLIENT);
        g_eax=di_word(PC_DISPLAY_WINDOW);
        DI_CACHED(frame,0x413c05,g_esi,g_eax,PC_DISPLAY_CLIENT+PC_RECT_RIGHT);
    }
    return 1;
}

static void di_cursor(uint32_t frame) {
    g_eax=di_low(g_eax,di_byte(PC_DISPLAY_FULL));
    di_test_al();
    if ((uint8_t)g_eax) {
        if (di_word(PC_DISPLAY_REQUEST)==2) {
            player_sub(2,2);
            DI_CALL(frame,0x413c1b,FC_ENTRY(fc_guest_displayfill),0);
        }
        /* A surface call may re-enter the display service. */
        g_eax=di_low(g_eax,di_byte(PC_DISPLAY_FULL));
        di_test_al();
    }
    if ((uint8_t)g_eax) {
        DI_NOARGS(frame,0x413c2c,FC_ENTRY(fc_guest_cursorstate));
        di_test_al();
        if ((uint8_t)g_eax) DI_NOARGS(frame,0x413c35,FC_ENTRY(fc_guest_cursorhide));
    } else {
        DI_NOARGS(frame,0x413c3c,FC_ENTRY(fc_guest_cursorstate));
        di_test_al();
        if (!(uint8_t)g_eax) DI_NOARGS(frame,0x413c45,FC_ENTRY(fc_guest_cursorshow));
    }
}
static void di_setup_return(uint32_t frame,unsigned result) {
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_eax=di_low(g_eax,result);
    g_ebp=MEM32(frame+8);
    g_ebx=MEM32(frame+12);
    player_add(frame+16,DI_SETUP_FRAME-16);
    g_esp=frame+DI_SETUP_FRAME+4;
}
static void di_refresh(uint32_t frame) {
    g_ecx=di_word(PC_DISPLAY_WINDOW);
    DI_SLOT(frame,0x413c55,PC_WIN_INVALIDATE,g_ecx,0,0);
    DI_NOARGS(frame,0x413c5b,FC_ENTRY(fc_guest_pumpmessages));
    di_setup_return(frame,g_ebx);
}
static void di_complete_setup(uint32_t frame) {
    unsigned code=di_install_surfaces(frame);
    if (code!=1) {
        di_setup_return(frame,code);
        return;
    }
    di_cursor(frame);
    di_refresh(frame);
}

void fc_guest_displaysetup(void) {
    const uint32_t sp=g_esp,frame=sp-DI_SETUP_FRAME;
    di_store_byte(PC_DISPLAY_ACTIVE,0);
    MEM32(frame+12)=g_ebx;
    MEM32(frame+8)=g_ebp;
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
    g_esp=frame;
    g_ebp=MEM32(sp+4);
    if (!g_ebp) {
        g_ebp=di_word(PC_DISPLAY_WIDTH);
        g_edi=di_word(PC_DISPLAY_HEIGHT);
        MEM32(sp+4)=g_ebp;
        MEM32(sp+8)=g_edi;
    } else g_edi=MEM32(sp+8);
    uint32_t index=di_word(PC_DISPLAY_REQUEST);
    g_eax=di_mode_offset(index);
    uint32_t row=PC_DISPLAY_MODES+g_eax;
    g_ecx=fc_display_last_pixel(0,di_word(row+PC_MODE_HEIGHT));
    g_edx=fc_display_last_pixel(0,di_word(row+PC_MODE_WIDTH));
    player_flags(FK_DEC,g_edx+1,1,(5*index>>30)&1);
    DI_SLOT(frame,0x413774,PC_WIN_SET_RECT,PC_DISPLAY_LOGICAL,0,0,g_edx,g_ecx);
    DI_NOARGS(frame,0x41377a,FC_ENTRY(fc_guest_displayrelease));
    if (!di_select_driver(frame)) {
        di_setup_return(frame,0);
        return;
    }
    if ((uint8_t)g_ebx) {
        if (!di_exclusive_style(frame)) {
            di_setup_return(frame,0);
            return;
        }
    } else di_window_style(frame);
    di_complete_setup(frame);
}

/* Standalone dispatch shares the active 192-byte frame. No register or
   saved argument is initialized again at a continuation. */
void fc_guest_resume_displaysetup_0(void) { di_complete_setup(g_esp); }
void fc_guest_resume_displaysetup_1(void) {
    const uint32_t frame=g_esp;
    di_cursor(frame);
    di_refresh(frame);
}
void fc_guest_resume_displaysetup_2(void) { di_refresh(g_esp); }

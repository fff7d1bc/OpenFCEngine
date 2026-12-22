/* Window and display-frame adapters. The software selector belongs
   only at the original preview entry points, never an interior jump. */
#include "core/play_session.h"
#include "rewrite_displayframe_frame.h"
#include "rewrite_display_layout.h"
#include "native_display_policy.h"

static inline uint32_t df_flag(uint32_t address) {
    g_eax=df_low(g_eax,df_byte(address));
    df_test_al();
    return (uint8_t)g_eax;
}
static inline void df_save_four(uint32_t frame) {
    MEM32(frame+12)=g_ebx;
    MEM32(frame+8)=g_ebp;
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
}
static inline void df_restore_four(uint32_t frame,unsigned local) {
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_ebp=MEM32(frame+8);
    g_ebx=MEM32(frame+12);
    player_add(frame+16,local);
    g_esp=frame+20+local;
}

void fc_guest_clientbounds(void) {
    if (df_flag(PC_DISPLAY_ACTIVE)) {
        for (unsigned i=0;i<4;i++) {
            g_eax=MEM32(g_esp+4+4*i);
            player_test(g_eax);
            if (!g_eax) continue;
            uint32_t value=df_word(PC_DISPLAY_CLIENT+4*i);
            if (i&1) g_edx=value;
            else g_ecx=value;
            df_put(g_eax,value);
        }
        g_eax=df_low(g_eax,1);
    }
    g_esp+=4;
}

/* Project both corners after correcting the horizontal position, then
   clip to the work area. Negative origins change source offsets as well. */
static void df_project_client(uint32_t frame) {
    const uint32_t bounds=frame+16;
    g_edi=df_word(PC_WIN_CLIENT_TO_SCREEN);
    DF_CACHED(frame,0x414978,g_edi,g_esi,PC_DISPLAY_CLIENT);
    uint32_t client=df_byte(PC_DISPLAY_CLIENT);
    df_test_byte(client,3);
    if (client&3) {
        g_edx=bounds;
        DF_SLOT(frame,0x414989,PC_WIN_GET_RECT,g_esi,g_edx);
        g_ecx=df_word(PC_DISPLAY_CLIENT)&3;
        g_eax=MEM32(bounds+PC_RECT_TOP);
        uint32_t x=MEM32(bounds+PC_RECT_LEFT);
        player_add(x-g_ecx,4);
        g_edx=df_align_window(x,g_ecx);
        DF_SLOT(frame,0x4149b0,PC_WIN_SET_POSITION,g_esi,0,g_edx,g_eax,0,0,
                PC_WIN_NO_SIZE|PC_WIN_NO_ACTIVATE);
    }
    DF_CACHED(frame,0x4149bc,g_ebp,g_esi,PC_DISPLAY_CLIENT);
    g_ebp=0;
    player_test(0);
    g_eax=bounds;
    DF_SLOT(frame,0x4149c9,PC_WIN_SYSTEM_PARAMETERS,PC_WIN_GET_WORK_AREA,0,g_eax,0);
    DF_CACHED(frame,0x4149d5,g_edi,g_esi,PC_DISPLAY_CLIENT);
    DF_CACHED(frame,0x4149dd,g_edi,g_esi,PC_DISPLAY_CLIENT+PC_RECT_RIGHT);
    for (unsigned i=0;i<2;i++) {
        uint32_t edge=PC_RECT_LEFT+4*i;
        g_ecx=df_word(PC_DISPLAY_CLIENT+edge);
        g_eax=MEM32(bounds+edge);
        uint32_t offset=fc_display_clip_pixels(g_ecx,g_eax);
        if (offset) {
            df_put(PC_DISPLAY_CLIENT+edge,g_eax);
            g_edx=offset;
        }
        df_put(PC_DISPLAY_SOURCE_X+4*i,offset);
    }
    for (unsigned i=0;i<2;i++) {
        uint32_t edge=PC_RECT_RIGHT+4*i;
        g_eax=MEM32(bounds+edge);
        g_ecx=df_word(PC_DISPLAY_CLIENT+edge);
        if (fc_display_less(g_eax,g_ecx)) df_put(PC_DISPLAY_CLIENT+edge,g_eax);
    }
}

static void df_publish_region(uint32_t frame) {
    if (!df_flag(PC_DISPLAY_USE_CLIENT) && df_flag(PC_DISPLAY_FULL)) {
        uint32_t index=df_word(PC_DISPLAY_REQUEST);
        g_ecx=df_word(PC_DISPLAY_TOP);
        player_shift(di_mode_offset(index),(5*index>>30)&1);
        uint32_t record=pc_display_mode(index);
        uint32_t y2=fc_display_last_pixel(g_ecx,df_word(record+PC_MODE_HEIGHT));
        uint32_t width=df_word(record+PC_MODE_WIDTH);
        g_eax=df_word(PC_DISPLAY_LEFT);
        g_edx=fc_display_last_pixel(g_eax,width);
        DF_CACHED(frame,0x414a94,g_ebx,PC_DISPLAY_REGION,g_eax,g_ecx,g_edx,y2);
    } else {
        uint32_t y2=df_word(PC_DISPLAY_CLIENT+PC_RECT_BOTTOM);
        g_ecx=df_word(PC_DISPLAY_CLIENT+PC_RECT_RIGHT);
        g_edx=df_word(PC_DISPLAY_CLIENT+PC_RECT_TOP);
        g_eax=df_word(PC_DISPLAY_CLIENT+PC_RECT_LEFT);
        DF_CACHED(frame,0x414abd,g_ebx,PC_DISPLAY_REGION,g_eax,g_edx,g_ecx,y2);
    }
    df_restore_four(frame,16);
}

void fc_guest_clientupdate(void) {
    FC_DISPLAYFRAME_SELECT();
    const uint32_t frame=g_esp-32;
    df_save_four(frame);
    if (!df_flag(PC_DISPLAY_ACTIVE) || df_flag(PC_DISPLAY_SUSPENDED)) {
        df_restore_four(frame,16);
        return;
    }
    uint32_t full=df_flag(PC_DISPLAY_FULL);
    g_ebx=df_word(PC_WIN_SET_RECT);
    uint32_t local=full;
    if (full) {
        g_ecx=df_low(g_ecx,df_byte(PC_DISPLAY_GLIDE));
        if (!(uint8_t)g_ecx) g_ecx=df_low(g_ecx,df_byte(PC_DISPLAY_THRASH));
        df_test_byte(g_ecx,g_ecx);
        local=!(uint8_t)g_ecx;
    }
    if (local) {
        g_eax=df_word(PC_DISPLAY_HEIGHT);
        g_ecx=df_word(PC_DISPLAY_WIDTH);
        DF_CACHED(frame,0x41493a,g_ebx,PC_DISPLAY_CLIENT,0,0,g_ecx,g_eax);
    } else {
        g_esi=MEM32(frame+36);
        g_ebp=df_word(PC_WIN_CLIENT_RECT);
        df_test_al();
        if (!full) DF_CACHED(frame,0x414955,g_ebp,g_esi,PC_DISPLAY_CLIENT);
        DF_CACHED(frame,0x41495d,g_ebp,g_esi,PC_DISPLAY_CLIENT);
        if (!df_flag(PC_DISPLAY_FULL)) df_project_client(frame);
    }
    df_publish_region(frame);
}
void fc_guest_resume_clientupdate_0(void) { df_publish_region(g_esp); }

void fc_guest_registerwindow(void) {
    const uint32_t sp=g_esp,record=sp-PC_WND_BYTES;
    player_sub(sp,PC_WND_BYTES);
    g_eax=df_word(PC_DISPLAY_INSTANCE);
    DF_SLOT(record,0x414b5e,PC_WIN_LOAD_ICON,g_eax,0x91);
    g_ecx=MEM32(sp+8);
    g_edx=MEM32(sp+4);
    df_put(PC_DISPLAY_ICON,g_eax);
    MEM32(record+PC_WND_STYLE)=0x300b;
    MEM32(record+PC_WND_PROC)=g_ecx;
    MEM32(record+PC_WND_CLASS_EXTRA)=0;
    MEM32(record+PC_WND_WINDOW_EXTRA)=4;
    MEM32(record+PC_WND_INSTANCE)=g_edx;
    MEM32(record+PC_WND_ICON)=g_eax;
    DF_SLOT(record,0x414b9c,PC_WIN_LOAD_CURSOR,0,0x7f00);
    MEM32(record+PC_WND_CURSOR)=g_eax;
    DF_SLOT(record,0x414ba8,PC_WIN_STOCK_OBJECT,0);
    MEM32(record+PC_WND_BACKGROUND)=g_eax;
    MEM32(record+PC_WND_MENU)=MEM32(sp+12);
    g_eax=df_word(PC_DISPLAY_REGISTERED);
    player_test(g_eax);
    if (g_eax) MEM32(record+PC_WND_CLASS)=PC_DISPLAY_ALT_CLASS;
    else {
        g_ecx=df_word(PC_DISPLAY_CLASS);
        MEM32(record+PC_WND_CLASS)=g_ecx;
    }
    g_edx=record;
    DF_SLOT(record,0x414bdc,PC_WIN_REGISTER_CLASS,record);
    g_eax&=65535;
    df_put(PC_DISPLAY_REGISTERED,1);
    player_add(record,PC_WND_BYTES);
    g_esp=sp+4;
}

/* Consume a pair at a time. Both the exact title and the signed result
   are live at the next service boundary. */
static int df_special_window(void) {
    uint32_t title=g_ebx;
    g_edi=PC_DISPLAY_SPECIAL_TITLE;
    for (;;) {
        for (unsigned pos=0;pos<2;pos++) {
            uint32_t a=df_byte(title+pos),b=df_byte(g_edi+pos);
            g_edx=df_low(g_edx,a);
            g_ebx=df_low(g_ebx,b);
            g_ecx=df_low(g_ecx,a);
            if (a!=b) {
                g_eax=a<b?UINT32_MAX:1;
                player_test(g_eax);
                return 0;
            }
            if (pos) {
                title+=2;
                g_edi+=2;
            }
            if (!a) {
                g_eax=0;
                player_test(0);
                return 1;
            }
        }
    }
}

static void df_size_client(uint32_t frame) {
    const uint32_t client=frame+32;
    g_eax=client;
    DF_SLOT(frame,0x414ca4,PC_WIN_CLIENT_RECT,g_esi,g_eax);
    uint32_t height=df_word(PC_DISPLAY_HEIGHT);
    g_ebp=MEM32(client+PC_RECT_BOTTOM);
    g_eax=df_word(PC_DISPLAY_WIDTH);
    uint32_t outer_height=df_outer_extent(height,g_ebp);
    g_edx=MEM32(client+PC_RECT_RIGHT);
    g_ecx=df_outer_extent(g_eax,g_edx);
    player_flags(FK_DEC,g_ecx+1,1,2*g_eax<g_edx);
    DF_SLOT(frame,0x414cd4,PC_WIN_SET_POSITION,g_esi,0,0,0,g_ecx,outer_height,PC_WIN_NO_MOVE);
    DF_SLOT(frame,0x414cdb,PC_WIN_GET_MENU,g_esi);
    df_put(PC_DISPLAY_MENU,g_eax);
}

static void df_adjust_client(uint32_t frame) {
    uint32_t outer=frame+16,area=frame+48;
    g_edi=df_word(PC_WIN_GET_LONG);
    DF_CACHED(frame,0x414cf9,g_edi,g_esi,PC_WIN_STYLE);
    g_eax=df_classic_style(g_eax);
    player_test(g_eax);
    DF_SLOT(frame,0x414d09,PC_WIN_SET_LONG,g_esi,PC_WIN_STYLE,g_eax);
    g_edx=df_word(PC_DISPLAY_MENU);
    DF_SLOT(frame,0x414d17,PC_WIN_SET_MENU,g_esi,g_edx);
    g_eax=MEM32(frame+80);
    g_ecx=outer;
    DF_SLOT(frame,0x414d2c,PC_WIN_SET_RECT,outer,0,0,g_ebp,g_eax);

    /* AdjustWindowRectEx arguments accumulate across two nested queries. */
    DF_CACHED(frame,0x414d35,g_edi,g_esi,PC_WIN_EX_STYLE);
    MEM32(frame-4)=g_eax;
    DF_SLOT(frame-4,0x414d39,PC_WIN_GET_MENU,g_esi);
    g_eax=g_eax!=0;
    player_sub(0,0u-g_eax);
    MEM32(frame-8)=g_eax;
    DF_CACHED(frame-8,0x414d49,g_edi,g_esi,PC_WIN_STYLE);
    g_edx=outer;
    DF_SLOT(frame-8,0x414d51,PC_WIN_ADJUST_RECT,g_edx,g_eax);
    g_eax=MEM32(outer+PC_RECT_BOTTOM);
    g_ebx=MEM32(outer+PC_RECT_TOP);
    g_ecx=MEM32(outer+PC_RECT_RIGHT);
    g_edx=MEM32(outer+PC_RECT_LEFT);
    g_edi=df_word(PC_WIN_SET_POSITION);
    g_eax-=g_ebx;
    player_sub(g_ecx,g_edx);
    g_ecx-=g_edx;
    DF_CACHED(frame,0x414d7c,g_edi,g_esi,0,0,0,g_ecx,g_eax,PC_WIN_RESIZE_ONLY);
    DF_CACHED(frame,0x414d8b,g_edi,g_esi,PC_WIN_NOT_TOPMOST,0,0,0,0,PC_WIN_ZORDER_ONLY);
    g_edx=area;
    DF_SLOT(frame,0x414d98,PC_WIN_SYSTEM_PARAMETERS,PC_WIN_GET_WORK_AREA,0,g_edx,0);
    g_eax=outer;
    DF_SLOT(frame,0x414da4,PC_WIN_GET_RECT,g_esi,g_eax);
    g_eax=MEM32(outer+PC_RECT_LEFT);
    g_ecx=MEM32(area+PC_RECT_LEFT);
    if (fc_display_clip_pixels(g_eax,g_ecx)) {
        g_eax=g_ecx;
        MEM32(outer+PC_RECT_LEFT)=g_eax;
    }
    g_ecx=MEM32(outer+PC_RECT_TOP);
    g_edx=MEM32(area+PC_RECT_TOP);
    player_sub(g_ecx,g_edx);
    if (fc_display_clip_pixels(g_ecx,g_edx)) {
        g_ecx=g_edx;
        MEM32(outer+PC_RECT_TOP)=g_ecx;
    }
    DF_CACHED(frame,0x414dd9,g_edi,g_esi,0,g_eax,g_ecx,0,0,PC_WIN_POSITION_ONLY);
    DF_SLOT(frame,0x414dde,PC_WIN_SHOW,g_esi,PC_WIN_SHOW_DEFAULT);
    DF_SLOT(frame,0x414de5,PC_WIN_UPDATE,g_esi);
}

void fc_guest_createwindow(void) {
    const uint32_t sp=g_esp,frame=sp-64;
    g_eax=MEM32(sp+4);
    g_ecx=MEM32(sp+16);
    df_put(PC_DISPLAY_INSTANCE,g_eax);
    df_put(PC_DISPLAY_HEIGHT,g_ecx);
    df_save_four(frame);
    g_ebx=MEM32(sp+8);
    g_ebp=MEM32(sp+12);
    player_test(g_ebx);
    df_put(PC_DISPLAY_WIDTH,g_ebp);
    if (!g_ebx) g_ebx=PC_DISPLAY_DEFAULT_TITLE;
    uint32_t instance=g_eax;
    g_eax=df_word(PC_DISPLAY_CLASS);
    DF_SLOT(frame,0x414c52,PC_WIN_CREATE,0,g_eax,g_ebx,0xcf0000,0x80000000u,
            0x80000000u,g_ebp,g_ecx,0,0,instance,0);
    g_esi=g_eax;
    if (g_esi) {
        if (df_special_window()) df_adjust_client(frame);
        else df_size_client(frame);
        g_eax=g_esi;
    }
    df_restore_four(frame,48);
}

void fc_guest_openwindow(void) {
    const uint32_t sp=g_esp;
    g_eax=MEM32(sp+8);
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    DF_CALL(sp-4,0x414e0d,FC_ENTRY(fc_guest_registerwindow),g_esi,g_eax,0);
    player_test(g_eax);
    if (g_eax) {
        g_ecx=MEM32(sp+20);
        g_edx=MEM32(sp+16);
        g_eax=MEM32(sp+12);
        DF_CALL(sp-4,0x414e2b,FC_ENTRY(fc_guest_createwindow),g_esi,g_eax,g_edx,g_ecx);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_displayclose(void) {
    const uint32_t sp=g_esp;
    g_eax=df_word(PC_DISPLAY_DEVICE);
    player_test(g_eax);
    if (g_eax) {
        g_ecx=df_word(g_eax);
        DF_SLOT(sp,0x414e4c,g_ecx+PC_DDRAW_RESTORE_MODE,g_eax);
        DF_NOARGS(sp,0x414e4f,FC_ENTRY(fc_guest_displayrelease));
        g_eax=df_word(PC_DISPLAY_DEVICE);
        g_edx=df_word(g_eax);
        DF_SLOT(sp,0x414e5c,g_edx+PC_COM_RELEASE,g_eax);
        df_put(PC_DISPLAY_DEVICE,0);
        df_store_byte(PC_DISPLAY_ACTIVE,0);
    }
    g_esp=sp+4;
}

typedef struct {
    uint32_t frame,slot;
    unsigned front;
} DfLock;

/* The initial receiver was sampled before the descriptor size store.
   Restore and retry each reload the slot. The two Lock sites carry the
   same arguments but leave the descriptor in different registers. */
static uint32_t df_lock_call(void *context,FcDisplayStep step) {
    const DfLock *lock=context;
    uint32_t frame=lock->frame,desc=frame+4;
    unsigned front=lock->front;
    uint32_t flags=fc_display_lock_flags(front);
    switch (step) {
    case FC_DISPLAY_FIRST:
        g_ecx=df_word(g_eax);
        g_edx=desc;
        DF_SLOT(frame,front?0x415008:0x414ee0,g_ecx+PC_SURFACE_LOCK,g_eax,0,desc,flags,0);
        break;
    case FC_DISPLAY_RESTORE:
        player_sub(g_eax,FC_DISPLAY_LOST);
        g_eax=df_word(lock->slot);
        g_ecx=df_word(g_eax);
        DF_SLOT(frame,front?0x41501e:0x414ef6,g_ecx+PC_SURFACE_RESTORE,g_eax);
        player_test(g_eax);
        break;
    case FC_DISPLAY_RETRY:
        g_eax=df_word(lock->slot);
        g_ecx=desc;
        g_edx=df_word(g_eax);
        DF_SLOT(frame,front?0x41503f:0x414f10,g_edx+PC_SURFACE_LOCK,g_eax,0,desc,flags,0);
        break;
    }
    return g_eax;
}

static uint32_t df_lock_surface(uint32_t frame,unsigned front) {
    if (!df_flag(PC_DISPLAY_ACTIVE) || df_flag(PC_DISPLAY_SUSPENDED)) return FC_DISPLAY_ERROR;
    if (df_flag(PC_DISPLAY_GLIDE) || df_flag(PC_DISPLAY_THRASH)) return FC_DISPLAY_OK;
    uint32_t desc=frame+4;
    PcDisplaySlots slots=pc_display_slots(front);
    g_ecx=DI_DESC_SIZE/4;
    g_edi=desc;
    g_eax=0;
    player_test(0);
    if (!front) MEM32(frame-4)=0;
    for (unsigned i=0;i<DI_DESC_SIZE;i+=4) MEM32(desc+i)=0;
    g_edi=desc+DI_DESC_SIZE;
    g_ecx=0;
    MEM32(desc+PC_DESC_FLAGS)=0;
    g_eax=df_word(slots.object);
    MEM32(desc)=DI_DESC_SIZE;
    if (front) {
        player_test(g_eax);
        if (!g_eax) return FC_DISPLAY_ERROR;
    }
    DfLock lock={frame,slots.object,front};
    FcDisplayLock result=fc_display_lock(front,df_lock_call,&lock);
    if (result.publish) {
        g_edx=MEM32(desc+PC_DESC_PITCH);
        g_eax=MEM32(desc+PC_DESC_PIXELS);
        df_put(slots.pitch,g_edx);
        df_put(slots.bits,g_eax);
    }
    return result.code;
}
static void df_lock(unsigned front) {
    const uint32_t frame=g_esp-DI_DESC_SIZE-4;
    FC_DISPLAYFRAME_SELECT();
    MEM32(frame)=g_edi;
    g_eax=df_lock_surface(frame,front);
    g_edi=MEM32(frame);
    player_add(frame+4,DI_DESC_SIZE);
    g_esp=frame+DI_DESC_SIZE+8;
}
void fc_guest_lockback(void) { df_lock(0); }
void fc_guest_lockfront(void) { df_lock(1); }

static void df_unlock(unsigned front) {
    FC_DISPLAYFRAME_SELECT();
    if (!df_flag(PC_DISPLAY_ACTIVE) || df_flag(PC_DISPLAY_SUSPENDED)) g_eax=FC_DISPLAY_ERROR;
    else if (df_flag(PC_DISPLAY_GLIDE) || df_flag(PC_DISPLAY_THRASH)) {
        g_eax=0;
        player_test(0);
    } else {
        PcDisplaySlots slots=pc_display_slots(front);
        g_eax=df_word(slots.object);
        g_edx=df_word(slots.bits);
        g_ecx=df_word(g_eax);
        DF_SLOT(g_esp,front?0x4150b3:0x414f83,g_ecx+PC_SURFACE_UNLOCK,g_eax,g_edx);
        player_test(g_eax);
        if (g_eax) g_eax=FC_DISPLAY_ERROR;
        else {
            df_put(slots.pitch,0);
            df_put(slots.bits,0);
        }
    }
    g_esp+=4;
}
void fc_guest_unlockback(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_unlock();
#endif
    df_unlock(0);
}
void fc_guest_unlockfront(void) { df_unlock(1); }

void fc_guest_fillback(void) {
    uint32_t fx=g_esp-PC_BLT_BYTES;
    FC_DISPLAYFRAME_SELECT();
    if (df_flag(PC_DISPLAY_ACTIVE) && !df_flag(PC_DISPLAY_SUSPENDED) &&
        !df_flag(PC_DISPLAY_GLIDE) && !df_flag(PC_DISPLAY_THRASH)) {
        g_eax=df_word(PC_DISPLAY_BACK_BITS);
        if (!g_eax) {
            player_test(0);
            g_eax=MEM32(g_esp+4);
            g_edx=fx;
            MEM32(fx+PC_BLT_COLOR)=g_eax;
            g_eax=df_word(PC_DISPLAY_BACK);
            MEM32(fx)=PC_BLT_BYTES;
            g_ecx=df_word(g_eax);
            DF_SLOT(fx,0x415448,g_ecx+PC_SURFACE_BLT,g_eax,0,0,0,PC_DDBLT_WAIT_COLORFILL,fx);
        }
    }
    player_add(fx,PC_BLT_BYTES);
    g_esp=fx+PC_BLT_BYTES+4;
}

/* The stock x87 stack transports signed qwords exactly. Holding those
   integers directly avoids a double round trip. Four source groups
   prefetch their first lanes before any writes to a potentially aliased
   destination. The 32-byte tail stores lanes 2 and 1 in that order. */
static void df_copy_row(uint32_t src,uint32_t dst,uint32_t bytes) {
    while (bytes>=128) {
        uint64_t seed[4];
        for (unsigned j=0;j<4;j++) seed[j]=DF_QUAD(src+32*j);
        for (unsigned j=0;j<4;j++) {
            uint64_t c=DF_QUAD(src+16);
            uint64_t b=DF_QUAD(src+8);
            uint64_t d=DF_QUAD(src+24);
            DF_QUAD(dst)=seed[j];
            DF_QUAD(dst+8)=b;
            DF_QUAD(dst+16)=c;
            DF_QUAD(dst+24)=d;
            src+=32;
            dst+=32;
        }
        bytes-=128;
    }
    while (bytes>=32) {
        uint64_t a=DF_QUAD(src);
        uint64_t b=DF_QUAD(src+8);
        uint64_t c=DF_QUAD(src+16);
        uint64_t d=DF_QUAD(src+24);
        DF_QUAD(dst)=a;
        DF_QUAD(dst+16)=c;
        DF_QUAD(dst+8)=b;
        DF_QUAD(dst+24)=d;
        src+=32;
        dst+=32;
        bytes-=32;
    }
    while (bytes>=4) {
        uint32_t pair=DF_PAIR(src);
        DF_PAIR(dst)=pair;
        src+=4;
        dst+=4;
        bytes-=4;
    }
    for (unsigned i=0;i<bytes;i++) {
        uint8_t sample=MEM8(src+i);
        MEM8(dst+i)=sample;
    }
}

static void df_copy_rect(uint32_t frame) {
    uint32_t top=df_word(PC_DISPLAY_REGION+PC_RECT_TOP);
    uint32_t first=df_word(PC_DISPLAY_FRONT_BITS);
    uint32_t left=df_word(PC_DISPLAY_REGION+PC_RECT_LEFT);
    uint32_t pitch=df_word(PC_DISPLAY_FRONT_PITCH);
    uint32_t dst=df_source(first,pitch,left,top);
    g_esi=df_word(PC_DISPLAY_BACK_BITS);
    MEM32(frame-12)=dst;
    uint32_t y=df_word(PC_DISPLAY_SOURCE_Y);
    g_esi+=y*df_word(PC_DISPLAY_BACK_PITCH);
    uint32_t src=g_esi+2*df_word(PC_DISPLAY_SOURCE_X);
    MEM32(frame-16)=src;
    /* The original masks the top bit before the final doubling. It
       cancels in modulo-32 arithmetic, including for negative left. */
    g_eax=fc_display_row_bytes(left,df_word(PC_DISPLAY_REGION+PC_RECT_RIGHT));
    g_ecx=df_word(PC_DISPLAY_REGION+PC_RECT_BOTTOM)-top;
    g_edx=top;
    MEM32(frame-4)=g_eax;
    MEM32(frame-8)=g_ecx;
    player_test(g_ecx);
    if (!fc_display_less(0,g_ecx)) return;
    player_test(g_eax);
    if (!fc_display_less(0,g_eax)) return;
    df_copy_hook(frame,0);
    MEM32(frame-28)=g_esi;
    MEM32(frame-32)=g_edi;
    g_edx=g_ecx;
    do {
        MEM32(frame-36)=src;
        MEM32(frame-40)=dst;
        df_copy_row(src,dst,MEM32(frame-4));
        g_eax=df_word(PC_DISPLAY_BACK_PITCH);
        g_ecx=df_word(PC_DISPLAY_FRONT_PITCH);
        src+=g_eax;
        unsigned carry=dst+g_ecx<dst;
        dst+=g_ecx;
        player_flags(FK_DEC,g_edx,1,carry);
        --g_edx;
    } while (g_edx);
    df_copy_hook(frame,1);
    g_edi=MEM32(frame-32);
    g_esi=MEM32(frame-28);
}

static uint32_t df_copy_call(void *context,FcDisplayCopyStep step) {
    const uint32_t frame=*(const uint32_t *)context,base=frame-24;
    switch (step) {
    case FC_DISPLAY_LOCK_BACK:
        DF_NOARGS(base,0x4151ea,FC_ENTRY(fc_guest_lockback));
        player_test(g_eax);
        break;
    case FC_DISPLAY_LOCK_FRONT:
        DF_NOARGS(base,0x4151fb,FC_ENTRY(fc_guest_lockfront));
        player_test(g_eax);
        break;
    case FC_DISPLAY_COPY_RECT:
        df_copy_rect(frame);
        break;
    case FC_DISPLAY_UNLOCK_FRONT:
        DF_NOARGS(base,0x415385,FC_ENTRY(fc_guest_unlockfront));
        break;
    case FC_DISPLAY_UNLOCK_BACK:
    case FC_DISPLAY_ABORT_BACK:
        DF_NOARGS(base,step==FC_DISPLAY_UNLOCK_BACK?0x41538a:0x415204,FC_ENTRY(fc_guest_unlockback));
        break;
    }
    return g_eax;
}

static void df_copy_frame(void) {
    const uint32_t sp=g_esp;
    uint32_t frame=sp-4;
    MEM32(frame)=g_ebp;
    g_ebp=frame;
    MEM32(frame-20)=g_esi;
    MEM32(frame-24)=g_edi;
    int copied=!df_flag(PC_DISPLAY_SUSPENDED) && df_flag(PC_DISPLAY_FOCUS) &&
               fc_display_copy(df_copy_call,&frame);
    g_eax=df_low(g_eax,copied);
    if (!copied) df_test_byte(0,0);
    g_edi=MEM32(frame-24);
    g_esi=MEM32(frame-20);
    g_ebp=MEM32(frame);
    g_esp=sp+4;
}

void fc_guest_copyframe(void) { df_copy_frame(); }
static uint32_t df_flip_call(void *context,FcDisplayStep step) {
    (void)context;
    g_eax=df_word(PC_DISPLAY_FRONT);
    if (step==FC_DISPLAY_RESTORE) {
        g_edx=df_word(g_eax);
        DF_SLOT(g_esp,0x41518e,g_edx+PC_SURFACE_RESTORE,g_eax);
    } else {
        g_ecx=df_word(g_eax);
        uint32_t site=step==FC_DISPLAY_FIRST?0x415178:0x4151a4;
        DF_SLOT(g_esp,site,g_ecx+PC_SURFACE_FLIP,g_eax,0,PC_DDFLIP_WAIT);
    }
    player_test(g_eax);
    if (step==FC_DISPLAY_FIRST && g_eax) player_sub(g_eax,FC_DISPLAY_LOST);
    return g_eax;
}

static void df_flip(void) {
    int shown=!df_flag(PC_DISPLAY_SUSPENDED) && fc_display_flip(df_flip_call,NULL);
    g_eax=df_low(g_eax,shown);
    if (!shown) df_test_byte(0,0);
    g_esp+=4;
}
void fc_guest_presentframe(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_present();
#endif
    if (!df_flag(PC_DISPLAY_ACTIVE)) g_esp+=4;
    else if (df_flag(PC_DISPLAY_FULL) && !df_flag(PC_DISPLAY_SYSTEM)) df_flip();
    else df_copy_frame();
}
void fc_guest_resume_presentframe_0(void) { df_flip(); }

/* A zero palette index skips the palette entirely. In the 4-bit format
   the first sample in a pair occupies the high nibble. */
static uint32_t df_sample(uint32_t *source,uint32_t palette,uint32_t bits,
                          uint32_t column,unsigned glide) {
    if (bits==16) {
        uint32_t value=df_color(*source);
        *source+=2;
        return glide && value ? value^0x8000u : value;
    }
    uint32_t index=df_index(bits,column,df_byte(*source));
    if (bits!=4 || (column&1)) ++*source;
    if (!index) return 0;
    uint32_t color=df_color(palette+2*index);
    if (glide) return df_palette_color(color);
    g_edx=color;
    return color;
}

void fc_guest_textureupload(void) {
    FC_DISPLAYFRAME_SELECT();
    const uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    uint32_t glide=df_byte(PC_DISPLAY_GLIDE);
    df_save_four(sp-20);
    unsigned linear=glide || df_byte(PC_DISPLAY_THRASH);
    uint32_t page=MEM32(sp+28);
    uint32_t stride=df_stride(linear);
    MEM32(sp-4)=stride;
    uint32_t start=df_word(PC_DISPLAY_TEXELS)+df_page(page,linear);
    g_edx=MEM32(sp+32);
    uint32_t output=df_source(start,stride,g_edx,MEM32(sp+36));
    uint32_t height=MEM32(sp+16);
    MEM32(sp+28)=output;
    g_eax=height-1;
    player_test(height);
    if (!glide) MEM32(sp+16)=g_eax;
    if ((int32_t)height>0) {
        const uint32_t bits=MEM32(sp+24),palette=MEM32(sp+8);
        const uint32_t width=MEM32(sp+12),pitch=MEM32(sp+20);
        uint32_t source=MEM32(sp+4);
        for (uint32_t remaining=height;remaining;--remaining) {
            uint32_t input=source;
            if (!glide) MEM32(sp+32)=0;
            for (uint32_t x=0;(int32_t)x<(int32_t)width;x++) {
                uint32_t sample=df_sample(&input,palette,bits,x,glide);
                uint32_t color=sample;
                if (!glide && sample) {
                    unsigned phase=(x^(remaining-1))&1;
                    color=df_software_color(sample,bits,phase);
                    g_edx=bits==4 ? (color>>4)&15 : (color>>8)&15;
                    if (bits!=4) MEM32(sp+36)=color&15;
                }
                df_texel(output+2*x,color);
                if (!glide) MEM32(sp+32)=x+1;
            }
            output+=stride;
            MEM32(sp+28)=output;
            MEM32(sp+4)=source+pitch;
            if (glide) {
                g_edx=pitch;
                g_eax=bits;
                MEM32(sp+16)=remaining-1;
                player_flags(FK_DEC,remaining,1,source+pitch<source);
            } else {
                g_eax=remaining-2;
                MEM32(sp+16)=g_eax;
                player_test(remaining-1);
            }
            source+=pitch;
        }
    }
    g_edi=MEM32(sp-20);
    g_esi=MEM32(sp-16);
    g_ebp=MEM32(sp-12);
    g_ebx=MEM32(sp-8);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

static void df_cursor(uint32_t site,unsigned show) {
    const uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=df_word(PC_WIN_SHOW_CURSOR);
    MEM32(sp-8)=g_edi;
    g_edi=FC_DISPLAY_CURSOR_RETRIES;
    DF_CACHED(sp-8,site,g_esi,show);
    for (;;) {
        player_test(g_eax);
        df_put(PC_DISPLAY_CURSOR_COUNT,g_eax);
        if (fc_display_cursor_visible(g_eax)==(int)show) break;
        player_flags(FK_DEC,g_edi,1,0);
        --g_edi;
        if (fc_display_less(g_edi,0)) break;
        DF_CACHED(sp-8,site+16,g_esi,show);
    }
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}
void fc_guest_cursorshow(void) { df_cursor(0x415e0f,1); }
void fc_guest_cursorhide(void) { df_cursor(0x415e3f,0); }
void fc_guest_cursorstate(void) {
    g_ecx=df_word(PC_DISPLAY_CURSOR_COUNT);
    player_test(g_ecx);
    g_eax=fc_display_cursor_visible(g_ecx);
    g_esp+=4;
}

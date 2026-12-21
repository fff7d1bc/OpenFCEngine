/* 32-bit stream lifetime. Real FILE, descriptor and callback
   addresses refer to the guest. The caller owns OS services and locking. */
#include "rewrite_streamlife_frame.h"
#include "rewrite_file_layout.h"

enum {
    SL_CLOSE_ALL=0x4cd688, SL_TEMP_SLOTS=0x4cd720,
    SL_FLUSH=0x514500, SL_STANDARD=0x514558,
    SL_RESERVE=0x51455c, SL_STARTUP=0x51456c, SL_DELETE=0x51460c
};

/* Flush the pending span, then optionally commit the underlying file.
   The final subtraction normalizes any failure to -1 including its flags. */
void fc_guest_streamcommit(void) {
    const uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    SL_CALL(sp-4,0x4793e6,FC_ENTRY(fc_guest_fileflush),g_esi);
    if (g_eax) {
        g_eax=UINT32_MAX;
        player_test(g_eax);
    } else {
        g_eax=sl_word(g_esi+PC_STREAM_FLAGS);
        if (g_eax&FC_IO_COMMIT) {
            sl_byte_flags(g_eax>>8,FC_IO_COMMIT>>8);
            g_eax=sl_word(g_esi+PC_STREAM_FD);
            SL_CALL(sp-4,0x479403,FC_ENTRY(fc_guest_fdcommit),g_eax);
            uint32_t failed=g_eax!=0,neg=0u-g_eax;
            player_flags(FK_EFLAGS,recomp_flags_sbb(neg,neg,failed),0,failed);
            g_eax=0u-failed;
        } else {
            g_eax=0;
            player_test(0);
        }
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_streamflushall(void) {
    SL_CALL(g_esp,0x479492,FC_ENTRY(fc_guest_streamflushlist),1);
    g_esp+=4;
}

static void sl_flush_locked(uint32_t frame) {
    /* The lock can change both the table base and the slot. The unlock
       argument below also comes from a fresh lookup. */
    g_ecx=sl_word(PC_STREAM_TABLE);
    g_eax=sl_word(g_ecx+4*g_esi);
    g_ecx=sl_word(g_eax+PC_STREAM_FLAGS);
    sl_byte_flags(FC_IO_MODES,g_ecx);
    SlFlush action=sl_flush_action(g_edi,g_ecx);
    if (action==SL_INACTIVE) return;
    if (action==SL_COUNT_SUCCESS) {
        player_sub(g_edi,1);
        SL_CALL(frame,0x4794f7,FC_ENTRY(fc_guest_streamcommit),g_eax);
        player_sub(g_eax,UINT32_MAX);
        if (g_eax!=UINT32_MAX) {
            uint32_t count=MEM32(frame+16);
            player_flags(FK_INC,count,1,g_flag_cf);
            MEM32(frame+16)=count+1;
        }
    } else {
        player_test(g_edi);
        if (action==SL_BAD_MODE) return;
        sl_byte_flags(g_ecx,FC_IO_WRITE);
        if (action==SL_SKIP_READER) return;
        SL_CALL(frame,0x479514,FC_ENTRY(fc_guest_streamcommit),g_eax);
        player_sub(g_eax,UINT32_MAX);
        if (g_eax==UINT32_MAX) {
            g_ebp=UINT32_MAX;
            player_test(g_ebp);
        }
    }
}

void fc_guest_streamflushlist(void) {
    const uint32_t sp=g_esp,frame=sp-20;
    MEM32(sp-4)=0; /* Success count. The pop leaves this value in ECX. */
    MEM32(sp-8)=g_ebx; MEM32(sp-12)=g_ebp;
    MEM32(sp-16)=g_esi; MEM32(sp-20)=g_edi;
    g_esi=g_ebp=0;
    player_test(0);
    SL_CALL(frame,0x4794af,FC_ENTRY(fc_guest_crtlock),2);
    g_eax=sl_word(PC_STREAM_COUNT);
    g_edi=MEM32(sp+4);
    player_sub(g_eax,g_esi);
    while ((int32_t)g_esi<(int32_t)g_eax) {
        g_ebx=sl_low(g_ebx,FC_IO_MODES);
        g_eax=sl_word(PC_STREAM_TABLE);
        g_eax=sl_word(g_eax+4*g_esi);
        if (g_eax) {
            uint32_t flags=sl_byte(g_eax+PC_STREAM_FLAGS);
            if (flags&FC_IO_MODES) {
                sl_byte_flags(flags,FC_IO_MODES);
                SL_CALL(frame,0x4794d9,FC_ENTRY(fc_guest_streamlockat),g_esi,g_eax);
                sl_flush_locked(frame);
                g_edx=sl_word(PC_STREAM_TABLE);
                g_eax=sl_word(g_edx+4*g_esi);
                SL_CALL(frame,0x47952e,FC_ENTRY(fc_guest_streamunlockat),g_esi,g_eax);
            }
        }
        g_eax=sl_word(PC_STREAM_COUNT);
        ++g_esi;
        player_sub(g_esi,g_eax);
    }
    SL_CALL(frame,0x479542,FC_ENTRY(fc_guest_crtunlock),2);
    player_sub(g_edi,1);
    g_eax=g_edi==1?MEM32(sp-4):g_ebp;
    g_edi=MEM32(sp-20); g_esi=MEM32(sp-16);
    g_ebp=MEM32(sp-12); g_ebx=MEM32(sp-8);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_streamtable(void) {
    const uint32_t sp=g_esp;
    g_eax=sl_word(PC_STREAM_COUNT);
    MEM32(sp-4)=g_esi;
    if (g_eax) player_sub(g_eax,FC_STATIC_STREAMS);
    else player_test(0);
    uint32_t wanted=sl_stream_count(g_eax);
    if (wanted!=g_eax) {
        g_eax=wanted;
        sl_put(PC_STREAM_COUNT,g_eax);
    }
    SL_CALL(sp-4,0x479583,FC_ENTRY(fc_guest_heapzero),g_eax,4);
    sl_put(PC_STREAM_TABLE,g_eax);
    if (!g_eax) {
        /* Retry with only the built-in records. The reload after the
           fatal handler also defines its synthetic return continuation. */
        player_test(0);
        sl_put(PC_STREAM_COUNT,FC_STATIC_STREAMS);
        SL_CALL(sp-4,0x4795a2,FC_ENTRY(fc_guest_heapzero),FC_STATIC_STREAMS,4);
        sl_put(PC_STREAM_TABLE,g_eax);
        if (!g_eax) {
            player_test(0);
            SL_CALL(sp-4,0x4795b5,FC_ENTRY(fc_guest_fatalruntime),26);
            g_eax=sl_word(PC_STREAM_TABLE);
        }
    }
    for (unsigned i=0;i<FC_STATIC_STREAMS;i++) {
        if (i) g_eax=sl_word(PC_STREAM_TABLE);
        sl_put(g_eax+4*i,PC_STREAM_STATIC+i*FC_STREAM_BYTES);
    }
    g_edx=PC_STREAM_STATIC+PC_STREAM_FD;
    for (g_ecx=0;g_ecx<3;g_ecx++) {
        g_esi=sl_word(PC_FD_PAGES);
        g_eax=sl_word(g_esi+fc_fd_slot_bytes(g_ecx)+PC_FD_HANDLE);
        if (!g_eax || g_eax==UINT32_MAX) sl_put(g_edx,UINT32_MAX);
        g_edx+=FC_STREAM_BYTES;
    }
    player_sub(g_edx,PC_STREAM_STATIC+PC_STREAM_FD+3*FC_STREAM_BYTES);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

static void sl_release_stream(uint32_t frame) {
    /* Only dynamically allocated streams have a trailing critical
       section. Both service boundaries permit mutation of the slot. */
    g_ecx=sl_word(PC_STREAM_TABLE);
    g_edx=sl_word(g_ecx+4*g_esi);
    player_add(g_edx,PC_STREAM_LOCK);
    g_edx+=PC_STREAM_LOCK;
    SL_SERVICE(frame,0x47e798,0,g_edi,g_edx);
    g_eax=sl_word(PC_STREAM_TABLE);
    g_ecx=sl_word(g_eax+4*g_esi);
    SL_CALL(frame,0x47e7a3,FC_ENTRY(fc_guest_heaprelease),g_ecx);
    g_edx=sl_word(PC_STREAM_TABLE);
    sl_put(g_edx+4*g_esi,0);
}

static void sl_close_loop(void) {
    const uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    MEM32(sp-8)=g_esi;
    g_ebp=0;
    player_test(0);
    SL_CALL(sp-8,0x47e746,FC_ENTRY(fc_guest_crtlock),2);
    g_eax=sl_word(PC_STREAM_COUNT);
    g_esi=3;
    player_sub(g_eax,g_esi);
    if ((int32_t)g_eax>3) {
        MEM32(sp-12)=g_edi;
        g_edi=sl_word(SL_DELETE);
        MEM32(sp-16)=g_ebx;
        g_ebx=sl_low(g_ebx,FC_IO_MODES);
        do {
            g_eax=sl_word(PC_STREAM_TABLE);
            g_eax=sl_word(g_eax+4*g_esi);
            if (g_eax) {
                uint32_t flags=sl_byte(g_eax+PC_STREAM_FLAGS);
                if (flags&FC_IO_MODES) {
                    sl_byte_flags(flags,FC_IO_MODES);
                    SL_CALL(sp-16,0x47e778,FC_ENTRY(fc_guest_streamclose),g_eax);
                    if (g_eax!=UINT32_MAX) ++g_ebp;
                }
                if (!fc_stream_static_index(g_esi)) sl_release_stream(sp-16);
            }
            g_eax=sl_word(PC_STREAM_COUNT);
            ++g_esi;
            player_sub(g_esi,g_eax);
        } while ((int32_t)g_esi<(int32_t)g_eax);
        g_ebx=MEM32(sp-16);
        g_edi=MEM32(sp-12);
    }
    SL_CALL(sp-8,0x47e7c6,FC_ENTRY(fc_guest_crtunlock),2);
    g_eax=g_ebp;
    g_esi=MEM32(sp-8);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}
void fc_guest_streamshutdown(void) {
    sl_direct(g_esp,0x479620,FC_ENTRY(fc_guest_streamflushall));
    g_eax=sl_low(g_eax,sl_byte(SL_CLOSE_ALL));
    sl_byte_flags(g_eax,g_eax);
    if ((uint8_t)g_eax) sl_close_loop();
    else g_esp+=4;
}
void fc_guest_resume_streamshutdown_0(void) { sl_close_loop(); }

static int sl_open_fd(uint32_t page) {
    const uint32_t flags=sl_byte(page+g_esi+PC_FD_FLAGS);
    sl_byte_flags(flags,FC_FD_OPEN);
    return (flags&FC_FD_OPEN)!=0;
}
static void sl_commit_error(uint32_t frame) {
    sl_direct(frame,0x47e70f,FC_ENTRY(fc_guest_fileerrno));
    sl_put(g_eax,FC_EBADF);
    g_esi=UINT32_MAX;
    player_test(g_esi);
}
static void sl_commit_locked(uint32_t frame) {
    g_edx=sl_word(g_ebp);
    if (!sl_open_fd(g_edx)) {
        sl_commit_error(frame);
        return;
    }
    SL_CALL(frame,0x47e6e5,FC_ENTRY(fc_guest_filehandle),g_edi);
    SL_SERVICE(frame,0x47e6ee,SL_FLUSH,0,g_eax);
    player_test(g_eax);
    if (!g_eax) {
        sl_query(frame,0x47e6f8,PC_FILE_LAST_ERROR);
        g_esi=g_eax;
    } else g_esi=0;
    /* A failed OS call followed by last-error zero returns success. */
    player_test(g_esi);
    if (g_esi) {
        sl_direct(frame,0x47e708,FC_ENTRY(fc_guest_filedoserror));
        sl_put(g_eax,g_esi);
        sl_commit_error(frame);
    }
}
void fc_guest_fdcommit(void) {
    const uint32_t sp=g_esp,frame=sp-12;
    g_eax=sl_word(PC_FD_LIMIT);
    MEM32(sp-4)=g_ebp; MEM32(sp-8)=g_esi; MEM32(sp-12)=g_edi;
    g_edi=MEM32(sp+4);
    player_sub(g_edi,g_eax);
    int valid=g_edi<g_eax;
    if (valid) {
        g_ebp=PC_FD_PAGES+4*fc_fd_page(g_edi);
        g_eax=fc_fd_slot(g_edi);
        g_ecx=sl_word(g_ebp);
        g_esi=fc_fd_slot_bytes(g_edi);
        valid=sl_open_fd(g_ecx);
    }
    if (!valid) {
        sl_direct(frame,0x47e72c,FC_ENTRY(fc_guest_fileerrno));
        sl_put(g_eax,FC_EBADF);
        g_eax=UINT32_MAX;
        player_test(g_eax);
    } else {
        SL_CALL(frame,0x47e6d2,FC_ENTRY(fc_guest_fdlock),g_edi);
        sl_commit_locked(frame);
        SL_CALL(frame,0x47e71e,FC_ENTRY(fc_guest_fdunlock),g_edi);
        g_eax=g_esi;
    }
    g_edi=MEM32(sp-12); g_esi=MEM32(sp-8); g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

/* Leave record padding and lock storage untouched. The first page
   advances ESI. Additional pages advance EAX. Each reload is observable. */
static void sl_initialize_page(uint32_t slot,uint32_t *cursor,uint32_t *end) {
    *end=*cursor+FC_FD_PAGE_BYTES;
    player_sub(*cursor,*end);
    while (*cursor<*end) {
        sl_put_byte(*cursor+PC_FD_FLAGS,0);
        sl_put(*cursor+PC_FD_HANDLE,UINT32_MAX);
        sl_put_byte(*cursor+PC_FD_LOOKAHEAD,FC_FD_LOOKAHEAD_EMPTY);
        sl_put(*cursor+PC_FD_LOCK_GENERATION,0);
        *end=sl_word(slot)+FC_FD_PAGE_BYTES;
        *cursor+=FC_FD_BYTES;
        player_sub(*cursor,*end);
    }
}

static void sl_grow_descriptors(uint32_t frame) {
    /* Limit the inherited count to available storage upon partial failure. */
    g_esi=PC_FD_PAGES+4;
    do {
        SL_CALL(frame,0x47accb,FC_ENTRY(fc_guest_heaprequest),FC_FD_PAGE_BYTES);
        g_ecx=0;
        if (!g_eax) {
            g_edx=sl_word(PC_FD_LIMIT);
            MEM32(frame+16)=g_edx;
            break;
        }
        g_edx=sl_word(PC_FD_LIMIT);
        sl_put(g_esi,g_eax);
        g_edx+=FC_FD_SLOTS;
        sl_put(PC_FD_LIMIT,g_edx);
        sl_initialize_page(g_esi,&g_eax,&g_edx);
        g_eax=sl_word(PC_FD_LIMIT);
        g_edx=MEM32(frame+16);
        g_esi+=4;
        player_sub(g_eax,g_edx);
    } while ((int32_t)g_eax<(int32_t)g_edx);
}

static int sl_inherited_open(uint32_t frame) {
    g_ecx=sl_inherited_word(g_ebp);
    if (g_ecx==UINT32_MAX) return 0;
    g_eax=sl_low(g_eax,sl_byte(g_edi));
    SlHandle action=sl_inherit_action(g_eax);
    if (action==SL_SKIP_HANDLE) return 0;
    if (action==SL_COPY_HANDLE) return 1;
    sl_byte_flags(g_eax,FC_FD_PIPE);
    SL_SERVICE(frame,0x47ad50,PC_FILE_GET_TYPE,0,g_ecx);
    return g_eax!=0;
}

static void sl_inherit_descriptors(uint32_t frame) {
    /* EDI points at one flag byte per handle. EBP starts after *all*
       incoming flags, including any beyond the accepted capacity. */
    g_ecx=sl_inherited_word(g_eax);
    g_edi=g_eax+4;
    MEM32(frame+16)=g_ecx;
    g_ebp=g_edi+g_ecx;
    if ((int32_t)g_ecx>=FC_FD_MAX) MEM32(frame+16)=sl_inherit_count(g_ecx);
    g_eax=MEM32(frame+16);
    g_ecx=sl_word(PC_FD_LIMIT);
    player_sub(g_ecx,g_eax);
    if ((int32_t)g_ecx<(int32_t)g_eax) sl_grow_descriptors(frame);
    else g_ecx=0;
    g_eax=MEM32(frame+16);
    g_esi=0;
    while ((int32_t)g_esi<(int32_t)g_eax) {
        if (sl_inherited_open(frame)) {
            g_ecx=fc_fd_page(g_esi);
            g_edx=fc_fd_slot_words(g_esi);
            g_eax=sl_word(PC_FD_PAGES+4*g_ecx)+4*g_edx;
            g_ecx=sl_inherited_word(g_ebp);
            sl_put(g_eax+PC_FD_HANDLE,g_ecx);
            g_edx=sl_low(g_edx,sl_byte(g_edi));
            sl_put_byte(g_eax+PC_FD_FLAGS,g_edx);
        }
        g_eax=MEM32(frame+16);
        ++g_esi;
        ++g_edi;
        g_ebp+=4;
    }
}

static uint32_t sl_standard_kind(uint32_t frame) {
    player_test(g_ebp);
    sl_put_byte(g_esi+PC_FD_FLAGS,FC_FD_OPEN|FC_FD_TEXT);
    if (g_ebp) player_add(g_ebp==1?0u:UINT32_MAX,(uint32_t)-11);
    g_eax=sl_std_handle_id(g_ebp);
    SL_SERVICE(frame,0x47adbf,0,g_ebx,g_eax);
    g_edi=g_eax;
    player_sub(g_edi,UINT32_MAX);
    if (g_edi==UINT32_MAX) return FC_FD_DEVICE;
    SL_SERVICE(frame,0x47adc9,PC_FILE_GET_TYPE,0,g_edi);
    if (!g_eax) return FC_FD_DEVICE;
    g_eax&=255;
    sl_put(g_esi+PC_FD_HANDLE,g_edi);
    return sl_kind(g_eax);
}

static void sl_standard_descriptors(uint32_t frame) {
    g_ebx=sl_word(SL_STANDARD);
    for (g_ebp=0;g_ebp<3;g_ebp++) {
        g_ecx=sl_word(PC_FD_PAGES);
        g_esi=g_ecx+fc_fd_slot_bytes(g_ebp);
        g_eax=sl_word(g_esi+PC_FD_HANDLE);
        uint32_t flags=g_eax==UINT32_MAX?sl_standard_kind(frame):FC_FD_TEXT;
        if (flags) {
            g_eax=sl_low(g_eax,sl_byte(g_esi+PC_FD_FLAGS)|flags);
            sl_put_byte(g_esi+PC_FD_FLAGS,g_eax);
        }
    }
    player_sub(g_ebp,3);
}

void fc_guest_fdstartup(void) {
    const uint32_t sp=g_esp,frame=sp-88,info=sp-68;
    player_sub(sp,72);
    MEM32(sp-76)=g_ebx; MEM32(sp-80)=g_ebp;
    MEM32(sp-84)=g_esi; MEM32(sp-88)=g_edi;
    SL_CALL(frame,0x47ac1c,FC_ENTRY(fc_guest_heaprequest),FC_FD_PAGE_BYTES);
    g_esi=g_eax;
    g_edi=0;
    player_sub(g_esi,0);
    if (!g_esi) SL_CALL(frame,0x47ac2e,FC_ENTRY(fc_guest_fatalruntime),27);
    sl_put(PC_FD_PAGES,g_esi);
    sl_put(PC_FD_LIMIT,FC_FD_SLOTS);
    g_ebx=sl_low(g_ebx,FC_FD_LOOKAHEAD_EMPTY);
    g_eax=g_esi+FC_FD_PAGE_BYTES;
    if (g_esi<g_eax) sl_initialize_page(PC_FD_PAGES,&g_esi,&g_ecx);
    else player_sub(g_esi,g_eax);
    g_edx=info;
    SL_SERVICE(frame,0x47ac7a,SL_STARTUP,0,info);
    if (MEM16(info+50)) {
        g_eax=MEM32(info+52);
        if (g_eax) sl_inherit_descriptors(frame);
    }
    sl_standard_descriptors(frame);
    g_edx=sl_word(PC_FD_LIMIT);
    SL_SERVICE(frame,0x47ae0e,SL_RESERVE,0,g_edx);
    g_edi=MEM32(sp-88); g_esi=MEM32(sp-84);
    g_ebp=MEM32(sp-80); g_ebx=MEM32(sp-76);
    player_add(sp-72,72);
    g_esp=sp+4;
}

/* Only stdout and stderr attach one of the two persistent temporary
   buffers. The attempt counter increments even when a buffer is active. */
static int sl_attach_console(uint32_t frame) {
    g_eax=sl_word(g_esi+PC_STREAM_FD);
    SL_CALL(frame,0x47d25a,FC_ENTRY(fc_guest_fdterminal),g_eax);
    if (!g_eax || (g_esi!=PC_STREAM_OUT && g_esi!=PC_STREAM_ERR)) return 0;
    g_edi=g_esi==PC_STREAM_ERR;
    g_ecx=sl_word(PC_STREAM_ATTEMPTS)+1;
    sl_put(PC_STREAM_ATTEMPTS,g_ecx);
    g_eax=sl_word(g_esi+PC_STREAM_FLAGS);
    if (g_eax&FC_IO_STORAGE) return 0;
    uint32_t slot=SL_TEMP_SLOTS+4*g_edi;
    g_eax=sl_word(slot);
    if (!g_eax) {
        player_test(0);
        SL_CALL(frame,0x47d2aa,FC_ENTRY(fc_guest_heaprequest),FC_IO_DEFAULT);
        sl_put(slot,g_eax);
        if (!g_eax) return 0;
    }
    g_eax=sl_word(slot);
    sl_put(g_esi+PC_STREAM_CAPACITY,FC_IO_DEFAULT);
    sl_put(g_esi+PC_STREAM_BUFFER,g_eax);
    sl_put(g_esi+PC_STREAM_CURSOR,g_eax);
    g_eax=sl_word(g_esi+PC_STREAM_FLAGS);
    sl_put(g_esi+PC_STREAM_LEFT,FC_IO_DEFAULT);
    g_eax=sl_attach_flags(g_eax);
    sl_put(g_esi+PC_STREAM_FLAGS,g_eax);
    player_test(g_eax);
    return 1;
}
void fc_guest_streamtemp(void) {
    const uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_esi=MEM32(sp+4);
    g_eax=sl_attach_console(sp-8);
    if (!g_eax) player_test(0);
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_streamrestore(void) {
    const uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    player_test(g_eax);
    if (g_eax) {
        g_esi=MEM32(sp+8);
        g_eax=sl_word(g_esi+PC_STREAM_FLAGS);
        sl_byte_flags(g_eax>>8,FC_IO_TEMP>>8);
        if (g_eax&FC_IO_TEMP) {
            SL_CALL(sp-4,0x47d306,FC_ENTRY(fc_guest_fileflush),g_esi);
            g_eax=sl_word(g_esi+PC_STREAM_FLAGS);
            sl_byte_flags(g_eax>>8,0xee);
            g_eax=sl_detach_flags(g_eax);
            sl_put(g_esi+PC_STREAM_CAPACITY,0);
            sl_put(g_esi+PC_STREAM_FLAGS,g_eax);
            sl_put(g_esi+PC_STREAM_CURSOR,0);
            sl_put(g_esi+PC_STREAM_BUFFER,0);
        }
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

extern int fc_native_format_allowed(uint32_t address,int console);
extern void fc_native_crt_format(void);
static void sl_console_parser(void) {
    /* The preview's static parser enters directly. Record the logical
       CRT entry only after the guest return word is visible. */
    fc_native_crt_format();
}
void fc_guest_consoleformat(void) {
    const uint32_t sp=g_esp,frame=sp-8;
    if (!fc_native_format_allowed(MEM32(sp+4),1)) {
        g_eax=UINT32_MAX;
        g_esp=sp+4;
        return;
    }
    MEM32(sp-4)=g_esi; MEM32(sp-8)=g_edi;
    SL_CALL(frame,0x4788a9,FC_ENTRY(fc_guest_streamlockat),1,PC_STREAM_OUT);
    SL_CALL(frame,0x4788b6,FC_ENTRY(fc_guest_streamtemp),PC_STREAM_OUT);
    g_ecx=MEM32(sp+4);
    g_esi=g_eax;
    g_eax=sp+8;
    SL_CALL(frame,0x4788cf,sl_console_parser,PC_STREAM_OUT,g_ecx,g_eax);
    g_edi=g_eax;
    SL_CALL(frame,0x4788df,FC_ENTRY(fc_guest_streamrestore),g_esi,PC_STREAM_OUT);
    SL_CALL(frame,0x4788ee,FC_ENTRY(fc_guest_streamunlockat),1,PC_STREAM_OUT);
    g_eax=g_edi;
    g_edi=MEM32(sp-8); g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* CRT error reporting. The guest owns the service pointers,
   the destination buffer and the call stack. No host CRT substitutions. */
#include "rewrite_fatalmsg_frame.h"
#include "core/abi/rewrite_transfer.h"

enum {
    FM_ERROR_MODE=0x4cd6a4, FM_APP_TYPE=0x495404, FM_EXIT=0x495400,
    FM_BANNER=0x4cd958, FM_STREAMS=0x512ec0, FM_MESSAGES=0x497bc0,
    FM_DIALOG=0x4cd97c, FM_ACTIVE=0x4cd980, FM_POPUP=0x4cd984,
    FM_PROGRAM=0x5144b4, FM_STD_HANDLE=0x514558, FM_WRITE=0x51454c,
    FM_LIBRARY=0x5144a4, FM_LOOKUP=0x5144b8
};

/* A byte tail exits on the final decrement. Carry is normally clear,
   except when a leading NUL left two or three bytes to zero after the
   destination reached a dword boundary. */
static void fm_finish_bytes(uint32_t carry) {
    player_flags(FK_DEC,1,1,carry);
}
static void fm_fill(uint32_t dst,uint32_t count) {
    while ((dst&3) && count) {
        fm_put_byte(dst++,0);
        --count;
    }
    if (!count) {
        fm_finish_bytes(0);
        return;
    }
    for (uint32_t i=0;i<count/4;i++,dst+=4) fm_put_word(dst,0);
    if (count&3) {
        for (unsigned i=0;i<(count&3);i++) fm_put_byte(dst++,0);
        fm_finish_bytes(count<4 && count>=2);
    } else player_flags(FK_TEST,count,3,0);
}

static void fm_copy_padded(uint32_t dst,uint32_t src,uint32_t count) {
    while (src&3) {
        uint8_t c=(uint8_t)fm_byte(src++);
        fm_put_byte(dst++,c);
        if (!--count) {
            fm_finish_bytes(0);
            return;
        }
        if (!c) {
            fm_fill(dst,count);
            return;
        }
    }

    /* The aligned loop loads each source word twice. Even a failed
       zero-byte prediction leaves the second value in EDX. */
    unsigned pad=0;
    for (uint32_t i=0;i<count/4;i++,src+=4,dst+=4) {
        uint32_t value=0;
        if (!pad) {
            uint32_t candidate=fm_word(src);
            value=fm_word(src);
            if (fm_zero_candidate(candidate)) {
                unsigned n=fm_nonzero_prefix(value);
                pad=n<4;
                value=fm_keep_prefix(value,n);
            }
            g_edx=value;
        }
        fm_put_word(dst,value);
    }
    if (!(count&3)) {
        player_flags(FK_TEST,count,3,0);
        return;
    }
    for (unsigned i=0;i<(count&3);i++) {
        uint8_t c=pad?0:(uint8_t)fm_byte(src++);
        fm_put_byte(dst++,c);
        if (!c) pad=1;
    }
    fm_finish_bytes(0);
}

void fc_guest_paddedcopy(void) {
    uint32_t top=g_esp;
    uint32_t count=MEM32(top+12);
    MEM32(top-4)=g_edi;
    if (count) {
        MEM32(top-8)=g_esi;
        MEM32(top-12)=g_ebx;
        uint32_t src=MEM32(top+8);
        fm_copy_padded(MEM32(top+4),src,count);
        g_ebx=MEM32(top-12);
        g_esi=MEM32(top-8);
    } else player_test(0);
    g_ecx=0;
    g_eax=MEM32(top+4);
    g_edi=MEM32(top-4);
    g_esp=top+4;
}

static int fm_bind_dialog(void) {
    g_eax=fm_word(FM_DIALOG);
    g_ebx=0;
    player_test(g_eax);
    if (g_eax) return 1;
    fc_frame_push(0x484c18);
    fm_slot(0x47fdf3,FM_LIBRARY);
    g_esi=g_eax;
    player_test(g_esi);
    if (!g_esi) return 0;

    /* Only the first symbol is mandatory. Cache the resolver once. */
    g_edi=fm_word(FM_LOOKUP);
    fc_frame_push(0x484c0c);
    fc_frame_push(g_esi);
    fm_cached(0x47fe0b,g_edi);
    player_test(g_eax);
    fm_put_word(FM_DIALOG,g_eax);
    if (!g_eax) return 0;
    fc_frame_push(0x484bfc);
    fc_frame_push(g_esi);
    fm_cached(0x47fe1c,g_edi);
    fc_frame_push(0x484be8);
    fc_frame_push(g_esi);
    fm_put_word(FM_ACTIVE,g_eax);
    fm_cached(0x47fe29,g_edi);
    fm_put_word(FM_POPUP,g_eax);
    return 1;
}
static void fm_dialog_owner(void) {
    g_eax=fm_word(FM_ACTIVE);
    if (g_eax) {
        player_test(g_eax);
        fm_cached(0x47fe39,g_eax);
        g_ebx=g_eax;
    }
    player_test(g_ebx);
    if (g_ebx) {
        g_eax=fm_word(FM_POPUP);
        player_test(g_eax);
        if (g_eax) {
            fc_frame_push(g_ebx);
            fm_cached(0x47fe4b,g_eax);
            g_ebx=g_eax;
        }
    }
}
void fc_guest_fataldialog(void) {
    fc_frame_push(g_ebx);
    fc_frame_push(g_esi);
    fc_frame_push(g_edi);
    if (fm_bind_dialog()) {
        fm_dialog_owner();
        g_eax=MEM32(g_esp+24);
        g_ecx=MEM32(g_esp+20);
        g_edx=MEM32(g_esp+16);
        fc_frame_push(g_eax);
        fc_frame_push(g_ecx);
        fc_frame_push(g_edx);
        fc_frame_push(g_ebx);
        fm_slot(0x47fe5f,FM_DIALOG);
    } else {
        player_test(0);
        g_eax=0;
    }
    g_edi=MEM32(g_esp);
    g_esi=MEM32(g_esp+4);
    g_ebx=MEM32(g_esp+8);
    g_esp+=16;
}

static int fm_to_stderr(void) {
    g_eax=fm_word(FM_ERROR_MODE);
    player_sub(g_eax,1);
    if (g_eax==1) return 1;
    player_test(g_eax);
    if (g_eax) return 0;
    uint32_t app=fm_word(FM_APP_TYPE);
    player_sub(app,1);
    return app==1;
}

/* REPNE SCASB starts with ECX at UINT32_MAX and consumes the NUL. */
static uint32_t fm_extent(uint32_t start) {
    uint32_t n=0;
    do {
        if (!fm_byte(start+n++)) break;
    } while (n!=UINT32_MAX);
    return n;
}
static void fm_print_error(void) {
    g_eax=fm_word(FM_STREAMS);
    player_test(g_eax);
    if (g_eax) {
        g_esi=fm_word(g_eax+72);
        player_sub(g_esi,UINT32_MAX);
    }
    if (!g_eax || g_esi==UINT32_MAX) {
        fc_frame_push(0xfffffff4u);
        fm_slot(0x47dfa0,FM_STD_HANDLE);
        g_esi=g_eax;
    }
    g_edx=fm_word(FM_MESSAGES+4+FM_ROW_SIZE*g_ebp);
    fc_frame_push(0);
    fc_frame_push(g_esp+20);
    g_eax=0;
    uint32_t n=fm_extent(g_edx);
    g_edi=g_edx+n;
    player_flags(FK_DEC,n,1,0);
    g_ecx=n-1;
    fc_frame_push(g_ecx);
    fc_frame_push(g_edx);
    fc_frame_push(g_esi);
    fm_slot(0x47dfc5,FM_WRITE);
}
static void fm_literal(uint32_t dest,uint32_t src,unsigned n) {
    g_edi=dest;
    g_esi=src;
    fm_copy(n/4,4);
    if (n&2) fm_copy(1,2);
    if (n&1) fm_copy(1,1);
}
static void fm_program_name(uint32_t path) {
    g_eax=path;
    fc_frame_push(FM_PATH_CAPACITY);
    fc_frame_push(path);
    fc_frame_push(0);
    fm_slot(0x47de6b,FM_PROGRAM);
    if (!g_eax) fm_literal(path,0x484bd0,FM_PROGRAM_FALLBACK);
    g_ebx=path;
    g_eax=0;
    if (fm_extent(path)>FM_PATH_DISPLAY+1) {
        /* Long paths are scanned twice. Modify the retained suffix in
           place, including the first three characters still in view. */
        uint32_t length=fm_extent(path)-1;
        g_edi=path+length+1;
        g_ecx=path-FM_PATH_DISPLAY;
        g_ebx=path+fm_path_skip(length);
        player_add(length,g_ecx);
        fc_frame_push(3);
        fc_frame_push(0x484bcc);
        fc_frame_push(g_ebx);
        fm_call(0x47decc,FC_ENTRY(fc_guest_paddedcopy));
        fc_frame_drop_bytes(12);
    }
}

enum FmPart { FM_PATH,FM_BREAK,FM_REASON };
static void fm_append(uint32_t text,uint32_t src,enum FmPart part) {
    uint32_t n=fm_extent(src);
    g_esi=src;
    g_ebx=n;
    if (part==FM_BREAK) fc_frame_push(0x484b84);
    g_edi=text+fm_extent(text)-1;
    fm_copy(n/4,4);
    if (part==FM_REASON) g_eax=text;
    else g_edx=text;
    player_flags(FK_TEST,n,3,0);
    if (part==FM_PATH) fc_frame_push(0x12010);
    if (part==FM_REASON) fc_frame_push(text);
    fm_copy(n&3,1);
    g_ecx=0;
}
static void fm_show_error(void) {
    uint32_t text=g_esp+20;
    fm_program_name(text+FM_MESSAGE_AREA);
    g_eax=0;
    fm_literal(text,0x484bb0,FM_TEXT_PREFIX);
    fm_append(text,g_ebx,FM_PATH);
    fm_append(text,0x484bac,FM_BREAK);
    fm_append(text,fm_word(FM_MESSAGES+4+FM_ROW_SIZE*g_ebp),FM_REASON);
    fm_call(0x47df7a,FC_ENTRY(fc_guest_fataldialog));
    fc_frame_drop_bytes(12);
}
void fc_guest_runtimeerror(void) {
    g_ecx=MEM32(g_esp+4);
    g_esp-=424;
    fc_frame_push(g_ebx);
    fc_frame_push(g_ebp);
    fc_frame_push(g_esi);
    fc_frame_push(g_edi);

    /* A miss still probes the first word after the 18-entry table.
       Even a hit repeats the key read before choosing its sink. */
    g_eax=FM_MESSAGES;
    for (g_ebp=0;g_ebp<FM_TABLE_ROWS;g_ebp++) {
        if (fm_word(g_eax)==g_ecx) break;
        g_eax+=FM_ROW_SIZE;
    }
    if (g_ecx==fm_word(FM_MESSAGES+FM_ROW_SIZE*g_ebp)) {
        if (fm_to_stderr()) fm_print_error();
        else if (g_ecx!=252) {
            player_sub(g_ecx,252);
            fm_show_error();
        }
    }
    g_edi=MEM32(g_esp);
    g_esi=MEM32(g_esp+4);
    g_ebp=MEM32(g_esp+8);
    g_ebx=MEM32(g_esp+12);
    g_esp+=16;
    fc_frame_drop_bytes(424);
    g_esp+=4;
}

void fc_guest_fatalbanner(void) {
    if (fm_to_stderr()) {
        fc_frame_push(252);
        fm_call(0x47dddc,FC_ENTRY(fc_guest_runtimeerror));
        g_eax=fm_word(FM_BANNER);
        g_esp+=4;
        player_test(g_eax);
        if (g_eax) fm_cached(0x47dded,g_eax);
        fc_frame_push(255);
        fm_call(0x47ddf4,FC_ENTRY(fc_guest_runtimeerror));
        fc_frame_drop_bytes(4);
    }
    g_esp+=4;
}

void fc_guest_fatalruntime(void) {
    uint32_t mode=fm_word(FM_ERROR_MODE);
    player_sub(mode,1);
    if (mode==1) fm_call(0x478da9,FC_ENTRY(fc_guest_fatalbanner));
    g_eax=MEM32(g_esp+4);
    fc_frame_push(g_eax);
    fm_call(0x478db3,FC_ENTRY(fc_guest_runtimeerror));
    fc_frame_drop_bytes(4);
    fc_frame_push(255);
    fm_slot(0x478dc0,FM_EXIT);
    /* A controlled replacement for the exit target can return. */
    fc_frame_drop_bytes(4);
    g_esp+=4;
}

void fc_guest_formatfailure(void) {
    fc_frame_push(2);
    fm_call(0x47fc72,FC_ENTRY(fc_guest_fatalruntime));
    fc_frame_drop_bytes(4);
    g_esp+=4;
}

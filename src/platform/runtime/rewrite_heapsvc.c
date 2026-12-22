/* PC process heap and exit callback registration. All pointers and
   mutable state are guest values. The native CRT never owns a block. */
#include "rewrite_heapsvc_frame.h"
#include "core/abi/rewrite_transfer.h"

enum {
    HEAP_NEW_MODE=0x4cd710, HEAP_HANDLER=0x4cd714, HEAP_CUTOFF=0x497904,
    HEAP_OS_SIZE=0x51452c, HEAP_OS_REALLOC=0x514530,
    HEAP_EXIT_BASE=0x513fec, HEAP_EXIT_CURSOR=0x513fe8
};

void fc_guest_heaprequest(void) {
    g_eax=heap_word(HEAP_NEW_MODE);
    g_ecx=MEM32(g_esp+4);
    HEAP_CALL(g_esp,0x477c8b,FC_ENTRY(fc_guest_heapretry),g_ecx,g_eax);
    g_esp+=4;
}

/* Capture the retry preference once. A failure callback can change
   process defaults, but this request keeps the mode supplied by its caller. */
void fc_guest_heapretry(void) {
    uint32_t sp=g_esp,f=sp-8;
    MEM32(sp-4)=g_esi;
    MEM32(f)=g_edi;
    g_esi=MEM32(sp+4);
    if (g_esi>HEAP_MAX_REQUEST) {
        g_eax=0;
        player_test(0);
    } else {
        if (!g_esi) g_esi=1;
        g_edi=MEM32(sp+8);
        for (;;) {
            player_sub(g_esi,HEAP_MAX_REQUEST);
            HEAP_CALL(f,0x477cbe,FC_ENTRY(fc_guest_heapblock),g_esi);
            player_test(g_eax);
            if (g_eax) break;
            player_test(g_edi);
            if (!g_edi) break;
            HEAP_CALL(f,0x477cd3,FC_ENTRY(fc_guest_heapnotify),g_esi);
            player_test(g_eax);
            if (!g_eax) break;
        }
    }
    g_edi=MEM32(f);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_heapblock(void) {
    uint32_t sp=g_esp,f=sp-8;
    MEM32(sp-4)=g_esi;
    MEM32(f)=g_edi;
    g_esi=heap_round_bytes(MEM32(sp+4));
    g_eax=heap_word(HEAP_CUTOFF);
    player_sub(g_esi,g_eax);
    if (heap_use_small(g_esi,g_eax,0)) {
        heap_lock(f,0x477d07);
        g_ecx=g_esi/SMALL_BLOCK_SIZE;
        player_shift(g_ecx,0);
        HEAP_CALL(f,0x477d15,FC_ENTRY(fc_guest_smallalloc),g_ecx);
        g_edi=g_eax;
        heap_unlock(f,0x477d21);
        player_test(g_edi);
        if (g_edi) {
            g_eax=g_edi;
            goto done;
        }
    }
    g_edx=heap_word(SMALL_HEAP);
    HEAP_SERVICE(f,0x477d3c,SMALL_HEAP_ALLOC,0,g_edx,0,g_esi);
done:
    g_edi=MEM32(f);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* The small-block lookup writes the region over the saved ECX word and
   the page over the pointer argument. Keep both slots observable. */
void fc_guest_heaprelease(void) {
    uint32_t sp=g_esp,f=sp-8;
    MEM32(sp-4)=g_ecx;
    MEM32(f)=g_esi;
    g_esi=MEM32(sp+4);
    player_test(g_esi);
    if (g_esi) {
        heap_lock(f,0x477d5c);
        g_eax=sp+4;
        g_ecx=sp-4;
        HEAP_CALL(f,0x477d6f,FC_ENTRY(fc_guest_smallfind),g_esi,g_ecx,g_eax);
        player_test(g_eax);
        if (g_eax) {
            uint32_t stamp=g_eax;
            g_edx=MEM32(sp+4);
            g_eax=MEM32(sp-4);
            HEAP_CALL(f,0x477d86,FC_ENTRY(fc_guest_smallfree),g_eax,g_edx,stamp);
            heap_unlock(f,0x477d90);
        } else {
            heap_unlock(f,0x477d9d);
            g_ecx=heap_word(SMALL_HEAP);
            HEAP_SERVICE(f,0x477daf,SMALL_HEAP_FREE,0,g_ecx,0,g_esi);
        }
    }
    g_esi=MEM32(f);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_heapnotify(void) {
    g_eax=heap_word(HEAP_HANDLER);
    player_test(g_eax);
    if (g_eax) {
        g_ecx=MEM32(g_esp+4);
        HEAP_SERVICE(g_esp,0x47b1be,0,g_eax,g_ecx);
        fc_frame_drop_words(1);
        player_test(g_eax);
        g_eax=g_eax!=0;
    }
    g_esp+=4;
}

void fc_guest_exitlock(void) {
    HEAP_CALL(g_esp,0x477ef2,FC_ENTRY(fc_guest_crtlock),13);
    g_esp+=4;
}
void fc_guest_exitunlock(void) {
    HEAP_CALL(g_esp,0x477f02,FC_ENTRY(fc_guest_crtunlock),13);
    g_esp+=4;
}

void fc_guest_exitarray(void) {
    HEAP_CALL(g_esp,0x4789b5,FC_ENTRY(fc_guest_heaprequest),128);
    heap_put(HEAP_EXIT_BASE,g_eax);
    player_test(g_eax);
    if (!g_eax) {
        HEAP_CALL(g_esp,0x4789c8,FC_ENTRY(fc_guest_fatalruntime),24);
        g_eax=heap_word(HEAP_EXIT_BASE);
    }
    heap_put(g_eax,0);
    g_eax=heap_word(HEAP_EXIT_BASE);
    heap_put(HEAP_EXIT_CURSOR,g_eax);
    g_esp+=4;
}

/* Probe capacity again before growing. A relocation leaves the insertion
   point at the same slot index, even when the new address differs. */
void fc_guest_exitappend(void) {
    uint32_t sp=g_esp,f=sp-4;
    MEM32(f)=g_esi;
    heap_direct(f,0x478901,FC_ENTRY(fc_guest_exitlock));
    g_eax=heap_word(HEAP_EXIT_BASE);
    HEAP_CALL(f,0x47890c,FC_ENTRY(fc_guest_heapbytes),g_eax);
    g_ecx=heap_word(HEAP_EXIT_CURSOR);
    g_edx=heap_word(HEAP_EXIT_BASE);
    g_esi=g_ecx-g_edx+4;
    player_sub(g_eax,g_esi);
    if (g_eax<g_esi) {
        HEAP_CALL(f,0x47892c,FC_ENTRY(fc_guest_heapbytes),g_edx);
        g_ecx=heap_word(HEAP_EXIT_BASE);
        player_add(g_eax,16);
        g_eax+=16;
        HEAP_CALL(f,0x47893f,FC_ENTRY(fc_guest_heapresize),g_ecx,g_eax);
        player_test(g_eax);
        if (!g_eax) {
            heap_direct(f,0x47894b,FC_ENTRY(fc_guest_exitunlock));
            player_test(g_eax=0);
            goto done;
        }
        g_edx=heap_word(HEAP_EXIT_CURSOR);
        g_esi=heap_word(HEAP_EXIT_BASE);
        heap_put(HEAP_EXIT_BASE,g_eax);
        g_ecx=g_eax+exit_offset(g_esi,g_edx);
        g_edx=(uint32_t)((int32_t)(g_edx-g_esi)>>2);
        heap_put(HEAP_EXIT_CURSOR,g_ecx);
    }
    g_esi=MEM32(sp+4);
    heap_put(g_ecx,g_esi);
    g_eax=heap_word(HEAP_EXIT_CURSOR);
    player_add(g_eax,4);
    g_eax+=4;
    heap_put(HEAP_EXIT_CURSOR,g_eax);
    heap_direct(f,0x478986,FC_ENTRY(fc_guest_exitunlock));
    g_eax=g_esi;
done:
    g_esi=MEM32(f);
    g_esp=sp+4;
}

void fc_guest_registerexit(void) {
    g_eax=MEM32(g_esp+4);
    HEAP_CALL(g_esp,0x478995,FC_ENTRY(fc_guest_exitappend),g_eax);
    uint32_t success=g_eax!=0;
    player_flags(FK_DEC,success,1,success);
    g_eax=success-1;
    g_esp+=4;
}

void fc_guest_heapzero(void) {
    uint32_t sp=g_esp,f=heap_save(sp);
    g_ebx=heap_array_bytes(MEM32(sp+4),MEM32(sp+8));
    g_ebp=heap_word(SMALL_HEAP_ALLOC);
    for (;;) {
        g_esi=0;
        if (g_ebx<=HEAP_MAX_REQUEST) {
            uint32_t cutoff=heap_word(HEAP_CUTOFF);
            if (heap_use_small(g_ebx,cutoff,0)) {
                player_sub(g_ebx,cutoff);
                heap_lock(f,0x478e0a);
                g_eax=g_ebx/SMALL_BLOCK_SIZE;
                player_shift(g_eax,0);
                HEAP_CALL(f,0x478e18,FC_ENTRY(fc_guest_smallalloc),g_eax);
                g_esi=g_eax;
                heap_unlock(f,0x478e24);
                if (g_esi) {
                    /* All sizes are multiples of sixteen. The PC byte
                       remainder is zero on every small-block success. */
                    g_edx=g_ebx;
                    g_edi=g_esi;
                    for (g_ecx=g_ebx/4;g_ecx;--g_ecx,g_edi+=4) heap_put(g_edi,0);
                }
            }
            player_test(g_esi);
            if (!g_esi) {
                g_eax=heap_word(SMALL_HEAP);
                HEAP_SERVICE(f,0x478e51,0,g_ebp,g_eax,8,g_ebx);
                g_esi=g_eax;
            }
        }
        player_test(g_esi);
        if (g_esi) break;
        g_eax=heap_word(HEAP_NEW_MODE);
        player_test(g_eax);
        if (!g_eax) break;
        HEAP_CALL(f,0x478e63,FC_ENTRY(fc_guest_heapnotify),g_ebx);
        player_test(g_eax);
        if (!g_eax) break;
    }
    g_eax=g_esi;
    heap_restore(f);
    g_esp=sp+4;
}

void fc_guest_heapbytes(void) {
    uint32_t sp=g_esp,f=sp-12;
    player_sub(sp,8);
    MEM32(f)=g_esi;
    heap_lock(f,0x47d4e6);
    g_esi=MEM32(sp+4);
    g_eax=sp-8;
    g_ecx=sp-4;
    HEAP_CALL(f,0x47d4fd,FC_ENTRY(fc_guest_smallfind),g_esi,g_ecx,g_eax);
    player_test(g_eax);
    if (g_eax) {
        g_edx=heap_mark(g_eax);
        g_esi=g_edx*SMALL_BLOCK_SIZE;
        player_shift(g_esi,0);
        heap_unlock(f,0x47d514);
        g_eax=g_esi;
    } else {
        heap_unlock(f,0x47d525);
        g_eax=heap_word(SMALL_HEAP);
        HEAP_SERVICE(f,0x47d536,HEAP_OS_SIZE,0,g_eax,0,g_esi);
    }
    g_esi=MEM32(f);
    player_add(sp-8,8);
    g_esp=sp+4;
}

/* The small heap tracks the next candidate run separately from its
   size map. Repair that cursor only when a growing block crosses it. */
static void heap_repair_cursor(uint32_t page,uint32_t first,uint32_t end) {
    uint32_t cursor=heap_word(page);
    if (cursor<first || cursor>=end) return;
    if (end>=page+SMALL_MARKS+SMALL_SLOTS) {
        heap_put(page+4,0);
        heap_put(page,page+SMALL_MARKS);
    } else {
        heap_put(page,end);
        uint32_t run=0;
        while (1) {
            g_edx=small_lo(g_edx,heap_mark(end+run));
            if ((uint8_t)g_edx) break;
            ++run;
        }
        heap_put(page+4,run);
    }
}

void fc_guest_smallresize(void) {
    uint32_t sp=g_esp,f=heap_save(sp);
    uint32_t region=MEM32(sp+4),page=MEM32(sp+8),mark=MEM32(sp+12),units=MEM32(sp+16);
    uint32_t base=heap_word(region+16);
    uint32_t record=small_record(region,(uint32_t)((int32_t)(page-base)>>12));
    uint32_t old=heap_mark(mark);
    MEM32(sp+8)=record;
    g_eax=0;
    g_ecx=record;
    g_edx=old;
    player_sub(old,units);
    if (old>units) {
        heap_set_mark(mark,units);
        uint32_t free_slots=heap_word(record);
        heap_put(record+4,SMALL_HINT);
        player_add(free_slots,old-units);
        heap_put(record,free_slots+old-units);
        g_eax=1;
    } else if (old<units) {
        g_ecx=mark+units;
        g_edx=page+SMALL_MARKS+SMALL_SLOTS;
        player_sub(g_ecx,g_edx);
        if (g_ecx>g_edx) goto done;
        g_edx=mark+old;
        while (g_edx<g_ecx && !heap_mark(g_edx)) ++g_edx;
        player_sub(g_edx,g_ecx);
        if (g_edx!=g_ecx) goto done;
        heap_set_mark(mark,units);
        heap_repair_cursor(page,mark,g_ecx);
        uint32_t free_slots=heap_word(record);
        player_add(free_slots,old-units);
        g_ecx=free_slots+old-units;
        heap_put(record,g_ecx);
        g_eax=1;
    }
done:
    heap_restore(f);
    g_esp=sp+4;
}

/* On a successful move, the old payload is copied before freeing
   the source. Its length is measured in 16-byte slots. Both guest
   endpoints are aligned, leaving no REP MOVSB remainder. */
static void heap_move_payload(uint32_t f,int local) {
    uint32_t bytes=heap_copy_bytes(heap_mark(g_ebp),g_edi);
    g_eax=bytes;
    g_edi=g_ebx;
    for (uint32_t i=0;i<bytes;i+=4)
        heap_put(g_edi+i,heap_word(g_esi+i));
    g_esi+=bytes;
    g_edi+=bytes;
    player_flags(FK_TEST,bytes,3,0);
    if (local) {
        g_edx=bytes;
        g_eax=MEM32(f+16);
        g_ecx=MEM32(f+20);
        HEAP_CALL(f,0x47d425,FC_ENTRY(fc_guest_smallfree),g_ecx,g_eax,g_ebp);
    } else {
        g_ecx=MEM32(f+16);
        g_edx=MEM32(f+20);
        HEAP_CALL(f,0x47d478,FC_ENTRY(fc_guest_smallfree),g_edx,g_ecx,g_ebp);
    }
    g_edi=MEM32(f+32);
    g_esi=MEM32(f+28);
}

static void heap_resize_run(uint32_t f) {
    uint32_t cutoff=heap_word(HEAP_CUTOFF);
    if (heap_use_small(g_edi,cutoff,1)) {
        g_eax=MEM32(f+16);
        g_ecx=MEM32(f+20);
        g_ebx=g_edi/SMALL_BLOCK_SIZE;
        player_shift(g_ebx,0);
        HEAP_CALL(f,0x47d3db,FC_ENTRY(fc_guest_smallresize),g_ecx,g_eax,g_ebp,g_ebx);
        player_test(g_eax);
        if (g_eax) {
            g_ebx=g_esi;
        } else {
            HEAP_CALL(f,0x47d3ec,FC_ENTRY(fc_guest_smallalloc),g_ebx);
            g_ebx=g_eax;
            if (g_ebx) heap_move_payload(f,1);
        }
    }
    player_test(g_ebx);
    if (!g_ebx) {
        g_edx=heap_word(SMALL_HEAP);
        HEAP_SERVICE(f,0x47d443,SMALL_HEAP_ALLOC,0,g_edx,0,g_edi);
        g_ebx=g_eax;
        player_test(g_ebx);
        if (g_ebx) heap_move_payload(f,0);
    }
    heap_unlock(f,0x47d48a);
}

static void heap_resize_attempt(uint32_t f) {
    heap_lock(f,0x47d39d);
    g_ecx=f+16;
    g_edx=f+20;
    HEAP_CALL(f,0x47d3b0,FC_ENTRY(fc_guest_smallfind),g_esi,g_edx,g_ecx);
    g_ebp=g_eax;
    player_test(g_ebp);
    if (g_ebp) {
        heap_resize_run(f);
    } else {
        heap_unlock(f,0x47d496);
        g_eax=heap_word(SMALL_HEAP);
        HEAP_SERVICE(f,0x47d4a8,HEAP_OS_REALLOC,0,g_eax,0,g_esi,g_edi);
        g_ebx=g_eax;
    }
}

void fc_guest_heapresize(void) {
    uint32_t sp=g_esp,f=heap_save(sp-8);
    g_esi=MEM32(sp+4);
    player_test(g_esi);
    if (!g_esi) {
        g_eax=MEM32(sp+8);
        HEAP_CALL(f,0x47d344,FC_ENTRY(fc_guest_heaprequest),g_eax);
        goto done;
    }
    g_edi=MEM32(sp+8);
    player_test(g_edi);
    if (!g_edi) {
        HEAP_CALL(f,0x47d35d,FC_ENTRY(fc_guest_heaprelease),g_esi);
        g_eax=0;
        goto done;
    }
    if (g_edi<=HEAP_MAX_REQUEST) {
        g_edi=heap_round_bytes(g_edi);
        MEM32(sp+8)=g_edi;
    }
    for (;;) {
        g_ebx=0;
        player_sub(g_edi,HEAP_MAX_REQUEST);
        if (g_edi<=HEAP_MAX_REQUEST) heap_resize_attempt(f);
        if (g_ebx) break;
        g_eax=heap_word(HEAP_NEW_MODE);
        player_test(g_eax);
        if (!g_eax) break;
        HEAP_CALL(f,0x47d4be,FC_ENTRY(fc_guest_heapnotify),g_edi);
        if (!g_eax) break;
    }
    g_eax=g_ebx;
done:
    heap_restore(f);
    player_add(sp-8,8);
    g_esp=sp+4;
}

/* Small allocations use 4 MiB reservations with a per-page free count
   and a byte per 16-byte unit. All pointers refer to guest memory. */
#include "rewrite_smallsvc_frame.h"
#include "core/abi/rewrite_transfer.h"

void fc_guest_smallopen(void) {
    fc_frame_push(0);
    fc_frame_push(SMALL_PAGE_SIZE);
    fc_frame_push(0);
    small_import(0x47b1d9,SMALL_CREATE);
    player_test(g_eax);
    small_put(SMALL_HEAP,g_eax);
    if (g_eax) {
        small_guest(0x47b1e9,FC_ENTRY(fc_guest_smallgrow),0);
        player_test(g_eax);
        if (g_eax) g_eax=1;
        else {
            g_eax=small_get(SMALL_HEAP);
            fc_frame_push(g_eax);
            small_import(0x47b1f8,SMALL_DESTROY);
            small_zero();
        }
    }
    small_return();
}

static void small_link_region(void) {
    if (g_ebp==SMALL_HEAD) {
        if (!small_get(SMALL_HEAD)) small_put(SMALL_HEAD,SMALL_HEAD);
        if (!small_get(SMALL_HEAD+4)) small_put(SMALL_HEAD+4,SMALL_HEAD);
    } else {
        small_put(g_ebp,SMALL_HEAD);
        g_ecx=small_get(SMALL_HEAD+4);
        small_put(g_ebp+4,g_ecx);
        small_put(SMALL_HEAD+4,g_ebp);
        g_edx=small_get(g_ebp+4);
        small_put(g_edx,g_ebp);
    }

    /* Reserve the whole region. Only the initial sixteen pages exist.
       The descriptor tracks a search cursor and the first spare record. */
    small_put(g_ebp+20,g_esi+SMALL_BYTES);
    small_put(g_ebp+16,g_esi);
    g_ecx=small_record(g_ebp,0);
    small_put(g_ebp+8,g_ecx);
    small_put(g_ebp+12,small_record(g_ebp,SMALL_BURST));
    for (uint32_t page=0;page<SMALL_PAGES;++page,g_ecx+=8) {
        g_edx=small_reserved(page);
        small_put(g_ecx,g_edx);
        small_put(g_ecx+4,SMALL_HINT);
    }
    for (uint32_t delta=0;delta<SMALL_COMMIT;delta+=4)
        small_put(g_esi+delta,0);
    g_ecx=0;
    g_eax=small_get(g_ebp+16)+SMALL_COMMIT;
    player_sub(g_esi,g_eax);
    if (g_esi<g_eax) {
        g_ecx=SMALL_SLOTS;
        do {
            g_eax=small_lo(g_eax,255);
            g_edx=g_esi+SMALL_MARKS;
            small_put(g_esi+4,g_ecx);
            small_put(g_esi,g_edx);
            small_set(g_esi+SMALL_MARKS+SMALL_SLOTS,g_eax);
            g_edx=small_get(g_ebp+16)+SMALL_COMMIT;
            g_esi+=SMALL_PAGE_SIZE;
            player_sub(g_esi,g_edx);
        } while (g_esi<g_edx);
    }
    g_eax=g_ebp;
}

void fc_guest_smallgrow(void) {
    g_eax=small_get(SMALL_HEAD+16);
    fc_frame_push(g_ebp);
    fc_frame_push(g_esi);
    player_sub(g_eax,UINT32_MAX);
    fc_frame_push(g_edi);
    if (g_eax==UINT32_MAX) g_ebp=SMALL_HEAD;
    else {
        g_eax=small_get(SMALL_HEAP);
        fc_frame_push(SMALL_TABLE_SIZE);
        fc_frame_push(0);
        fc_frame_push(g_eax);
        small_import(0x47b231,SMALL_HEAP_ALLOC);
        g_ebp=g_eax;
        player_test(g_ebp);
        if (!g_ebp) goto failed;
    }
    g_edi=small_get(SMALL_RESERVE);
    fc_frame_push(4);
    fc_frame_push(0x2000);
    fc_frame_push(SMALL_BYTES);
    fc_frame_push(0);
    small_import(0x47b255,0);
    g_esi=g_eax;
    player_test(g_esi);
    if (g_esi) {
        fc_frame_push(4);
        fc_frame_push(0x1000);
        fc_frame_push(SMALL_COMMIT);
        fc_frame_push(g_esi);
        small_import(0x47b26e,0);
        player_test(g_eax);
        if (g_eax) {
            small_link_region();
            goto leave;
        }
        fc_frame_push(0x8000);
        fc_frame_push(0);
        fc_frame_push(g_esi);
        small_import(0x47b34f,SMALL_RELEASE);
    }
    player_sub(g_ebp,SMALL_HEAD);
    if (g_ebp!=SMALL_HEAD) {
        g_eax=small_get(SMALL_HEAP);
        fc_frame_push(g_ebp);
        fc_frame_push(0);
        fc_frame_push(g_eax);
        small_import(0x47b366,SMALL_HEAP_FREE);
    }
failed:
    small_zero();
leave:
    g_edi=small_pop();
    g_esi=small_pop();
    g_ebp=small_pop();
    small_return();
}

void fc_guest_smallrelease(void) {
    fc_frame_push(g_esi);
    g_esi=MEM32(g_esp+8);
    fc_frame_push(0x8000);
    fc_frame_push(0);
    g_eax=small_get(g_esi+16);
    fc_frame_push(g_eax);
    small_import(0x47b390,SMALL_RELEASE);
    if (small_get(SMALL_ACTIVE)==g_esi) {
        g_ecx=small_get(g_esi+4);
        small_put(SMALL_ACTIVE,g_ecx);
    }
    player_sub(g_esi,SMALL_HEAD);
    if (g_esi==SMALL_HEAD) small_put(SMALL_HEAD+16,UINT32_MAX);
    else {
        g_edx=small_get(g_esi+4);
        g_eax=small_get(g_esi);
        fc_frame_push(g_esi);
        fc_frame_push(0);
        small_put(g_edx,g_eax);
        g_ecx=small_get(g_esi);
        g_edx=small_get(g_esi+4);
        small_put(g_ecx+4,g_edx);
        g_eax=small_get(SMALL_HEAP);
        fc_frame_push(g_eax);
        small_import(0x47b3c7,SMALL_HEAP_FREE);
    }
    g_esi=small_pop();
    small_return();
}

/* Walk backward, releasing empty committed pages until the requested
   quota is exhausted. An empty region still needs a complete scan. */
static void small_trim_region(void) {
    g_ebp=0;
    g_esi=small_record(g_edi,SMALL_PAGES-1);
    g_ebx=SMALL_BYTES-SMALL_PAGE_SIZE;
    do {
        if (small_get(g_esi)==SMALL_SLOTS) {
            g_eax=small_get(g_edi+16);
            fc_frame_push(0x4000);
            player_add(g_eax,g_ebx);
            g_eax+=g_ebx;
            fc_frame_push(SMALL_PAGE_SIZE);
            fc_frame_push(g_eax);
            small_import(0x47b419,SMALL_RELEASE);
            if (g_eax) {
                small_put(g_esi,UINT32_MAX);
                g_edx=small_get(SMALL_SPARES)-1;
                small_put(SMALL_SPARES,g_edx);
                g_eax=small_get(g_edi+12);
                if (!g_eax || g_eax>g_esi) small_put(g_edi+12,g_esi);
                g_eax=MEM32(g_esp+20)-1;
                ++g_ebp;
                MEM32(g_esp+20)=g_eax;
                if (!g_eax) break;
            }
        }
        g_ebx-=SMALL_PAGE_SIZE;
        g_esi-=8;
    } while ((int32_t)g_ebx>=0);
    g_edx=g_edi;
    g_edi=small_get(g_edi+4);
    if (!g_ebp || small_get(g_edx+24)!=UINT32_MAX) return;
    g_eax=1;
    g_ecx=g_edx+32;
    while (small_get(g_ecx)==UINT32_MAX) {
        ++g_eax;
        g_ecx+=8;
        if (g_eax==SMALL_PAGES) break;
    }
    player_sub(g_eax,SMALL_PAGES);
    if (g_eax==SMALL_PAGES) {
        fc_frame_push(g_edx);
        small_guest(0x47b48c,FC_ENTRY(fc_guest_smallrelease),4);
    }
}
void fc_guest_smalltrim(void) {
    small_save();
    g_edi=small_get(SMALL_HEAD+4);
    for (;;) {
        if (small_get(g_edi+16)!=UINT32_MAX) small_trim_region();
        uint32_t last=small_get(SMALL_HEAD+4);
        player_sub(g_edi,last);
        if (g_edi==last) break;
        g_eax=MEM32(g_esp+20);
        player_test(g_eax);
        if ((int32_t)g_eax<=0) break;
    }
    small_restore();
}

/* Return the one-byte allocation tag plus the owning region and page.
   The tag array occupies offsets 8 through 247 of each 4 KiB page. */
void fc_guest_smallfind(void) {
    g_ecx=MEM32(g_esp+4);
    g_eax=SMALL_HEAD;
    while (g_ecx<=small_get(g_eax+16) || g_ecx>=small_get(g_eax+20)) {
        g_eax=small_get(g_eax);
        if (g_eax==SMALL_HEAD) goto missed;
    }
    if (g_ecx&(SMALL_BLOCK_SIZE-1)) goto missed;
    g_edx=g_ecx&(SMALL_PAGE_SIZE-1);
    if (g_edx<SMALL_DATA) goto missed;
    g_edx=MEM32(g_esp+8);
    small_put(g_edx,g_eax);
    g_edx=MEM32(g_esp+12);
    g_eax=g_ecx&~(SMALL_PAGE_SIZE-1u);
    g_ecx-=g_eax;
    small_put(g_edx,g_eax);
    g_ecx-=SMALL_DATA;
    player_shift(g_ecx>>4,(g_ecx>>3)&1);
    g_ecx>>=4;
    g_eax+=g_ecx+SMALL_MARKS;
    small_return();
    return;
missed:
    small_zero();
    small_return();
}

void fc_guest_smallfree(void) {
    g_eax=MEM32(g_esp+4);
    g_ecx=MEM32(g_esp+8);
    fc_frame_push(g_esi);
    g_ecx-=small_get(g_eax+16);
    g_ecx=(uint32_t)((int32_t)g_ecx>>12);
    g_eax=small_record(g_eax,g_ecx);
    g_esi=small_get(g_eax);
    g_ecx=MEM32(g_esp+16);
    g_edx=small_byte(g_ecx);
    g_esi+=g_edx;
    small_put(g_eax,g_esi);
    small_set(g_ecx,0);
    g_ecx=small_get(g_eax);
    small_put(g_eax+4,SMALL_HINT);
    player_sub(g_ecx,SMALL_SLOTS);
    if (g_ecx==SMALL_SLOTS) {
        g_eax=small_get(SMALL_SPARES)+1;
        player_sub(g_eax,32);
        small_put(SMALL_SPARES,g_eax);
        if (g_eax==32) {
            fc_frame_push(SMALL_BURST);
            small_guest(0x47b559,FC_ENTRY(fc_guest_smalltrim),4);
        }
    }
    g_esi=small_pop();
    small_return();
}

/* Find a contiguous run of tags. A nonzero byte at the start of a
   live allocation is its size in blocks. The trailing 0xff sentinel
   closes a free run without a separate end test. */
static uint32_t small_gap(uint32_t first) {
    uint32_t next=first+1;
    while (!small_byte(next)) ++next;
    return next;
}

static void small_to_data(uint32_t mark) {
    g_edx=g_edi*(SMALL_BLOCK_SIZE-1);
    g_eax=(mark+SMALL_MARKS)*SMALL_BLOCK_SIZE;
    player_sub(g_eax,g_edx);
    g_eax-=g_edx;
}

void fc_guest_smalltake(void) {
    g_edx=MEM32(g_esp+12);
    small_save();
    g_edi=MEM32(g_esp+20);
    g_eax=small_get(g_edi+4);
    g_ecx=small_get(g_edi);
    MEM32(g_esp+20)=g_ecx;
    uint32_t end=g_edi+SMALL_MARKS+SMALL_SLOTS;
    if (g_eax>=g_edx) {
        small_set(g_ecx,g_edx);
        if (g_ecx+g_edx<end) {
            g_esi=small_get(g_edi);
            g_eax=small_get(g_edi+4);
            small_put(g_edi,g_esi+g_edx);
            small_put(g_edi+4,g_eax-g_edx);
        } else {
            small_put(g_edi+4,0);
            small_put(g_edi,g_edi+SMALL_MARKS);
        }
        small_to_data(g_ecx);
        goto leave;
    }
    uint32_t cursor=g_ecx;
    g_esi=small_byte(g_eax+cursor)?g_eax+cursor:cursor;
    g_ebx=MEM32(g_esp+24);
    /* Scan after the cursor, then wrap to the beginning. A run
       immediately at the cursor also updates its cached length. */
    for (unsigned pass=0;pass<2;++pass) {
        if (pass) g_esi=g_edi+SMALL_MARKS;
        while (!pass || g_esi<cursor) {
            if (pass) g_ecx=g_esi+g_edx;
            if (g_esi+g_edx>=end) break;
            uint32_t size=small_byte(g_esi);
            if (size) {
                g_esi+=size;
                continue;
            }
            uint32_t next=small_gap(g_esi);
            g_ecx=next-g_esi;
            if (g_ecx>=g_edx) {
                g_ecx-=g_edx;
                small_put(g_edi,g_esi+g_edx);
                small_put(g_edi+4,g_ecx);
                small_set(g_esi,g_edx);
                small_to_data(g_esi);
                goto leave;
            }
            if (!pass && g_esi==cursor) small_put(g_edi+4,g_ecx);
            else {
                g_ebx-=g_ecx;
                if (g_ebx<g_edx) goto failed;
            }
            if (!pass) g_ecx=cursor;
            g_esi=next;
        }
    }
failed:
    small_zero();
leave:
    small_restore();
}

static void small_alloc_done(void) {
    g_edi=small_pop();
    g_esi=small_pop();
    g_ebp=small_pop();
    g_ebx=small_pop();
    g_ecx=small_pop();
    small_return();
}

static uint32_t small_page_ptr(uint32_t base,uint32_t region,uint32_t record) {
    uint32_t n=(uint32_t)((int32_t)(record-region-SMALL_LINKS)>>3);
    return base+n*SMALL_PAGE_SIZE;
}

static void small_first_block(void) {
    /* The guest preserves the original 32-bit request in the page
       cursor calculation, but stores a one-byte run length. */
    g_ecx=small_get(g_eax+16);
    small_set(g_ecx+SMALL_MARKS,g_ebx);
    g_edx=g_ecx+g_ebx+SMALL_MARKS;
    small_put(SMALL_ACTIVE,g_eax);
    small_put(g_ecx,g_edx);
    g_edx=SMALL_SLOTS-g_ebx;
    g_ebx&=255;
    small_put(g_ecx+4,g_edx);
    g_edx=small_get(g_eax+SMALL_LINKS);
    player_sub(g_edx,g_ebx);
    g_edx-=g_ebx;
    small_put(g_eax+SMALL_LINKS,g_edx);
    g_eax=g_ecx+SMALL_DATA;
}

/* The descriptor at +12 identifies the first uncommitted record.
   Commit up to one burst and leave the cursor on the first new page. */
static int small_commit_pages(void) {
    g_eax=small_get(g_ebp+12);
    g_esi=small_get(g_ebp+16);
    MEM32(g_esp+24)=g_eax;
    g_edx=small_get(g_eax);
    g_edi=small_page_ptr(g_esi,g_ebp,g_eax);
    g_esi=0;
    while (g_edx==g_ecx && g_esi<SMALL_BURST) {
        g_edx=small_get(g_eax+8);
        g_eax+=8;
        ++g_esi;
    }
    g_eax=g_esi*SMALL_PAGE_SIZE;
    fc_frame_push(4);
    player_shift(g_eax,(g_esi>>20)&1);
    fc_frame_push(0x1000);
    fc_frame_push(g_eax);
    fc_frame_push(g_edi);
    MEM32(g_esp+32)=g_eax;
    small_import(0x47b6c2,SMALL_RESERVE);
    if (g_eax!=g_edi) return 0;
    g_edx=MEM32(g_esp+24);
    g_ecx=g_edx;
    if ((int32_t)g_esi>0) {
        g_eax=g_edi+4;
        do {
            g_edx=g_eax+4;
            small_put(g_eax,SMALL_SLOTS);
            small_put(g_eax-4,g_edx);
            small_set(g_eax+244,255);
            small_put(g_ecx,SMALL_SLOTS);
            small_put(g_ecx+4,SMALL_HINT);
            g_eax+=SMALL_PAGE_SIZE;
            g_ecx+=8;
        } while (--g_esi);
        g_edx=MEM32(g_esp+24);
    }
    g_eax=small_record(g_ebp,SMALL_PAGES);
    small_put(SMALL_ACTIVE,g_ebp);
    while (g_ecx<g_eax && small_get(g_ecx)!=UINT32_MAX) g_ecx+=8;
    small_put(g_ebp+12,g_ecx<g_eax?g_ecx:0);
    small_set(g_edi+SMALL_MARKS,g_ebx);
    small_put(g_ebp+8,g_edx);
    g_ecx=small_get(g_edx)-g_ebx;
    small_put(g_edx,g_ecx);
    g_eax=small_get(g_edi+4);
    player_sub(g_eax,g_ebx);
    g_eax-=g_ebx;
    g_ecx=g_edi+g_ebx+SMALL_MARKS;
    small_put(g_edi+4,g_eax);
    small_put(g_edi,g_ecx);
    g_eax=g_edi+SMALL_DATA;
    return 1;
}

static void small_more(void) {
    for (;;) {
        if (small_get(g_ebp+16)!=g_ecx) {
            g_eax=small_get(g_ebp+12);
            if (g_eax) {
                if (!small_commit_pages()) small_zero();
                return;
            }
        }
        g_ebp=small_get(g_ebp);
        player_sub(g_ebp,SMALL_HEAD);
        if (g_ebp==SMALL_HEAD) break;
    }
    small_guest(0x47b75d,FC_ENTRY(fc_guest_smallgrow),0);
    if (g_eax) small_first_block();
    else small_zero();
}

static int small_may_fit(uint32_t record) {
    g_eax=small_get(record);
    if ((int32_t)g_eax<(int32_t)g_ebx) return 0;
    uint32_t bound=small_get(record+4);
    player_sub(bound,g_ebx);
    return bound>g_ebx;
}
static void small_try(uint32_t pc,uint32_t page) {
    fc_frame_push(g_ebx);
    fc_frame_push(g_eax);
    fc_frame_push(page);
    small_guest(pc,FC_ENTRY(fc_guest_smalltake),12);
    player_test(g_eax);
}
static void small_account(uint32_t record) {
    g_ecx=MEM32(g_esp+16);
    small_put(SMALL_ACTIVE,g_ecx);
    g_edx=small_get(record);
    player_sub(g_edx,g_ebx);
    g_edx-=g_ebx;
    small_put(record,g_edx);
    small_put(g_ecx+8,record);
}

/* Both halves of the search also have direct guest continuations. */
typedef enum { SMALL_REGION, SMALL_BEFORE, SMALL_CHECK, SMALL_NEXT, SMALL_MORE } SmallStep;
static void small_search(SmallStep start) {
    switch (start) {
    case SMALL_REGION: break;
    case SMALL_BEFORE: goto before;
    case SMALL_CHECK: goto check;
    case SMALL_NEXT: goto next;
    case SMALL_MORE: goto more;
    }
    for (;;) {
        g_eax=small_get(g_ecx+16);
        if (g_eax!=UINT32_MAX) {
            g_edi=small_get(g_ecx+8);
            g_ebp=small_record(g_ecx,SMALL_PAGES);
            g_esi=small_page_ptr(g_eax,g_ecx,g_edi);
            while (g_edi<g_ebp) {
                if (small_may_fit(g_edi)) {
                    small_try(0x47b5b9,g_esi);
                    if (g_eax) {
                        small_account(g_edi);
                        goto done;
                    }
                    g_ecx=MEM32(g_esp+16);
                    small_put(g_edi+4,g_ebx);
                }
                g_edi+=8;
                g_esi+=SMALL_PAGE_SIZE;
            }
            g_ebp=small_get(g_ecx+8);
            g_edi=small_get(g_ecx+16);
            g_esi=small_record(g_ecx,0);
            while (g_esi<g_ebp) {
before:
                if (small_may_fit(g_esi)) {
                    small_try(0x47b5f4,g_edi);
check:
                    if (recomp_cond_cf(g_flag_k,g_flag_a,g_flag_b,CC_NE,g_flag_cf)) {
                        small_account(g_esi);
                        goto done;
                    }
                    g_ecx=MEM32(g_esp+16);
                    small_put(g_esi+4,g_ebx);
                }
next:
                g_esi+=8;
                g_edi+=SMALL_PAGE_SIZE;
            }
        }
        g_ecx=small_get(g_ecx);
        g_eax=small_get(SMALL_ACTIVE);
        MEM32(g_esp+16)=g_ecx;
        if (g_ecx==g_eax) break;
    }
    g_ebp=SMALL_HEAD;
    g_ecx=UINT32_MAX;
more:
    small_more();
done:
    small_alloc_done();
}

void fc_guest_smallalloc(void) {
    fc_frame_push(g_ecx);
    g_ecx=small_get(SMALL_ACTIVE);
    fc_frame_push(g_ebx);
    g_ebx=MEM32(g_esp+12);
    fc_frame_push(g_ebp);
    fc_frame_push(g_esi);
    fc_frame_push(g_edi);
    MEM32(g_esp+16)=g_ecx;
    small_search(SMALL_REGION);
}
void fc_guest_resume_smallalloc_0(void) { small_search(SMALL_REGION); }
void fc_guest_resume_smallalloc_1(void) { small_search(SMALL_BEFORE); }
void fc_guest_resume_smallalloc_2(void) { small_search(SMALL_CHECK); }
void fc_guest_resume_smallalloc_3(void) { small_search(SMALL_NEXT); }
void fc_guest_resume_smallalloc_4(void) { small_search(SMALL_MORE); }

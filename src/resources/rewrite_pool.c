/* Transport for the allocator and the central resource list.
   Preserve address reuse, allocation order and the original frame slots. */
#include "native_pool.h"
#include "rewrite_resources_frame.h"

enum {
    POOL_ARENA=0x4c9888,POOL_CAPACITY=0x50e8e4,
    POOL_LAST=0x4a28c4,POOL_LIMIT=0x4a28c8,POOL_TABLE=0x4a28cc,
    POOL_PRESSURE=0x4a28d0,POOL_CURSOR=0x4a28d4,
    POOL_SMALL=0x50e8e8,POOL_MEDIUM=0x50e8dc,POOL_LARGE=0x50e8e0,
    DESCRIPTOR_HEAD=0x4a2c4c,DESCRIPTOR_TAIL=0x4a2c48
};

void fc_guest_poolpressure(void) {
    g_ecx=resources_word(POOL_LAST);
    g_edx=resources_word(POOL_PRESSURE);
    player_sub(g_ecx,g_edx);
    g_eax=fc_pool_pressure(g_ecx,g_edx);
    g_esp+=4;
}

void fc_guest_arenarelease(void) {
    uint32_t sp=g_esp;
    g_eax=resources_word(POOL_ARENA);
    player_test(g_eax);
    if (g_eax) RESOURCES_INVOKE(sp,0x4363fa,FC_ENTRY(fc_guest_readerfree),g_eax);
    g_eax=resources_word(POOL_TABLE);
    player_test(g_eax);
    if (g_eax) RESOURCES_INVOKE(sp,0x43640c,FC_ENTRY(fc_guest_readerfree),g_eax);
    resources_store(POOL_ARENA,0);
    resources_store(POOL_TABLE,0);
    g_esp=sp+4;
}

void fc_guest_arenainit(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=3;
    MEM32(sp-8)=0x810;
    resources_store(POOL_ARENA,0);
    resources_store(POOL_TABLE,0);
    resources_store(POOL_LIMIT,515);
    resources_store(POOL_PRESSURE,386);
    resources_call(0x43645f,FC_ENTRY(fc_guest_readeralloc),sp-12,2);
    resources_store(POOL_TABLE,g_eax);
    resources_store(POOL_CAPACITY,0x2d0000);
    RESOURCES_INVOKE(sp,0x43647d,FC_ENTRY(fc_guest_readeralloc),0x2d0000,3);
    resources_store(POOL_ARENA,g_eax);
    player_test(g_eax);
    /* Preserve the original page-at-a-time fallback. Allocating the
       roots and populating the interval table are separate operations. */
    while (!g_eax) {
        uint32_t old=resources_word(POOL_CAPACITY);
        player_sub(old,4096);
        MEM32(sp-4)=3;
        MEM32(sp-8)=g_eax=old-4096;
        resources_store(POOL_CAPACITY,g_eax);
        resources_call(0x4364a0,FC_ENTRY(fc_guest_readeralloc),sp-12,2);
        resources_store(POOL_ARENA,g_eax);
        player_test(g_eax);
    }
    g_esp=sp+4;
}

static void pool_search_result(uint32_t sp,FcArenaFit fit,uint32_t bytes) {
    g_eax=fit.index;
    g_ecx=fit.slot;
    if (fit.index==UINT32_MAX) player_test(fit.index);
    else player_sub(fit.available,bytes);
    fc_frame_return(sp);
}

void fc_guest_arenalow(void) {
    uint32_t sp=g_esp;
    g_edx=resources_word(POOL_CURSOR);
    fc_frame_save(sp);
    uint32_t bytes=MEM32(sp+4);
    uint32_t last=resources_word(POOL_LAST);
    uint32_t table=resources_word(POOL_TABLE);
    FcArenaFit fit=fc_arena_fit(resources_word,table,g_edx,last,bytes,0);
    if (fit.index==UINT32_MAX) fit=fc_arena_fit(resources_word,table,1,g_edx,bytes,0);
    pool_search_result(sp,fit,bytes);
}

void fc_guest_arenahigh(void) {
    uint32_t sp=g_esp;
    g_edx=resources_word(POOL_CURSOR);
    fc_frame_save(sp);
    uint32_t table=resources_word(POOL_TABLE);
    uint32_t bytes=MEM32(sp+4);
    FcArenaFit fit=fc_arena_fit(resources_word,table,g_edx-2,1,bytes,1);
    if (fit.index==UINT32_MAX) {
        uint32_t last=resources_word(POOL_LAST);
        fit=fc_arena_fit(resources_word,table,last-2,g_edx,bytes,1);
    }
    pool_search_result(sp,fit,bytes);
}

void fc_guest_arenasearch(void) {
    uint32_t sp=g_esp;
    uint32_t last=resources_word(POOL_LAST);
    MEM32(sp-4)=g_ebx;
    uint32_t table=resources_word(POOL_TABLE);
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    uint32_t address=MEM32(sp+4);
    FcArenaBoundary pair=fc_arena_boundary(resources_word,table,last,address);
    g_eax=pair.index;
    g_ecx=pair.upper;
    if ((int32_t)(last-1)>1) g_edx=1;
    player_sub(pair.bound,address);
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* Deleting a pair shifts later boundaries toward the front. The final
   end marker moves too. This forward copy may overlap. */
static uint32_t pool_remove_pair(uint32_t slot,uint32_t index,uint32_t last) {
    uint32_t bytes=4*(last-index-1);
    resources_copy(slot,slot+8,bytes/4);
    return bytes;
}

enum PoolRoute {
    POOL_CRT,POOL_FROM_HIGH,POOL_FROM_LOW,POOL_FIXED,POOL_DISPATCH,POOL_RETRY
};

static int pool_take_fixed(uint32_t f) {
    /* The largest pool is a last resort. Only its free count is read. */
    static const uint32_t preference[]={POOL_SMALL,POOL_MEDIUM,POOL_LARGE};
    for (unsigned i=0;i<3;i++) {
        g_eax=resources_word(preference[i]);
        if (i<2 && (int32_t)g_esi>(int32_t)resources_word(g_eax)) continue;
        g_ecx=resources_word(g_eax+12);
        if ((int32_t)g_ecx<=0) continue;
        player_test(g_ecx);
        RESOURCES_INVOKE(f,0x436780,FC_ENTRY(fc_guest_pooltake),g_eax);
        g_ebx=g_eax;
        return 1;
    }
    return 0;
}

/* Place the prefix first on a low allocation. A high allocation moves
   the end of the free span before writing the prefix. Keep the final
   zero-length free pair in a minimum table. */
static void pool_take_low(uint32_t index,uint32_t bytes) {
    uint32_t table=resources_word(POOL_TABLE);
    resources_store(POOL_CURSOR,index);
    uint32_t prefix=resources_word(table+4*index);
    resources_store(prefix,bytes);
    table=resources_word(POOL_TABLE);
    g_ebx=prefix+4;
    resources_store(table+4*index,resources_word(table+4*index)+bytes);
    g_edx=resources_word(POOL_TABLE);
    uint32_t slot=g_edx+4*index;
    g_ecx=resources_word(slot);
    uint32_t end=resources_word(slot+4);
    player_sub(g_ecx,end);
    if (g_ecx!=end) return;
    g_ecx=resources_word(POOL_LAST);
    player_sub(g_ecx,3);
    if ((int32_t)g_ecx<=3) return;
    g_edx=pool_remove_pair(slot,index,g_ecx);
    g_ecx=0;
    uint32_t last=resources_word(POOL_LAST);
    player_sub(last,2);
    resources_store(POOL_LAST,last-2);
}

static void pool_take_high(uint32_t index,uint32_t bytes) {
    uint32_t limit=resources_word(POOL_TABLE)+4*index+4;
    resources_store(limit,resources_word(limit)-bytes);
    uint32_t table=resources_word(POOL_TABLE);
    uint32_t prefix=resources_word(table+4*index+4);
    resources_store(prefix,bytes);
    uint32_t slot=resources_word(POOL_TABLE)+4*index;
    g_ebx=prefix+4;
    g_edx=resources_word(slot);
    g_ecx=resources_word(slot+4);
    player_sub(g_edx,g_ecx);
    if (g_edx!=g_ecx) return;
    g_ecx=resources_word(POOL_LAST);
    player_sub(g_ecx,3);
    if ((int32_t)g_ecx<=3) return;
    g_edx=index+2;
    pool_remove_pair(slot,index,g_ecx);
    g_ecx=resources_word(POOL_LAST)-2;
    uint32_t cursor=resources_word(POOL_CURSOR);
    player_sub(cursor,g_edx);
    resources_store(POOL_LAST,g_ecx);
    if ((int32_t)cursor>=(int32_t)g_edx) {
        player_sub(cursor,2);
        resources_store(POOL_CURSOR,cursor-2);
    }
}

static int pool_take_arena(uint32_t f,int high) {
    player_flags(FK_TEST,g_esi+7,~3u,0);
    g_esi=fc_arena_extent(g_esi);
    if (high) RESOURCES_INVOKE(f,0x436623,FC_ENTRY(fc_guest_arenahigh),g_esi);
    else RESOURCES_INVOKE(f,0x436607,FC_ENTRY(fc_guest_arenalow),g_esi);
    if ((int32_t)g_eax<0) return 0;
    if (high) pool_take_high(g_eax,g_esi);
    else pool_take_low(g_eax,g_esi);
    return 1;
}

/* CRT failure may try the low arena once. Both ends of the arena fall
   back to CRT with the aligned payload size and further retries disabled.
   A fixed-pool miss takes the high path. */
static void pool_allocate(uint32_t f,enum PoolRoute route) {
    for (;;) {
        if (route==POOL_RETRY) {
            player_sub(g_eax,3);
            if (g_eax>3) break;
            route=POOL_DISPATCH;
        }
        if (route==POOL_DISPATCH) {
            FC_SWITCH(0x436790+4*g_eax);
            route=(enum PoolRoute)g_eax;
        }
        if (route==POOL_CRT) {
            RESOURCES_INVOKE(f,0x4365dd,FC_ENTRY(fc_guest_readeralloc),g_esi,0);
            g_ebx=g_eax;
            player_test(g_ebx);
            if (g_ebx || !g_edi) break;
            g_eax=POOL_FROM_LOW;
            g_edi=0;
        } else if (route==POOL_FIXED) {
            if (pool_take_fixed(f)) break;
            g_eax=POOL_FROM_HIGH;
        } else {
            if (pool_take_arena(f,route==POOL_FROM_HIGH)) break;
            g_esi-=4;
            g_eax=POOL_CRT;
            g_edi=0;
        }
        route=POOL_RETRY;
    }
    g_eax=g_ebx;
    g_ebx=MEM32(f);
    g_edi=MEM32(f+4);
    g_esi=MEM32(f+8);
    g_esp=f+16;
}

void fc_guest_poolalloc(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    if (!g_esi) {
        player_test(g_eax=0);
        g_esi=MEM32(sp-4);
        g_esp=sp+4;
        return;
    }
    g_eax=MEM32(sp+8);
    MEM32(sp-8)=g_edi;
    MEM32(sp-12)=g_ebx;
    g_ebx=0;
    g_edi=1;
    pool_allocate(sp-12,POOL_RETRY);
}
void fc_guest_resume_poolalloc_0(void) { pool_allocate(g_esp,POOL_DISPATCH); }
void fc_guest_resume_poolalloc_1(void) { pool_allocate(g_esp,POOL_CRT); }
void fc_guest_resume_poolalloc_2(void) { pool_allocate(g_esp,POOL_FROM_LOW); }
void fc_guest_resume_poolalloc_3(void) { pool_allocate(g_esp,POOL_FROM_HIGH); }
void fc_guest_resume_poolalloc_4(void) { pool_allocate(g_esp,POOL_FIXED); }
void fc_guest_resume_poolalloc_5(void) { pool_allocate(g_esp,POOL_RETRY); }

static int pool_return_fixed(uint32_t f) {
    /* Inclusive of the header itself. The free order differs from
       allocation order and must permit the terminal header calls. */
    static const uint32_t roots[]={POOL_SMALL,POOL_LARGE,POOL_MEDIUM};
    static const uint32_t sites[]={0x436878,0x436895,0x4368b2};
    for (unsigned i=0;i<3;i++) {
        g_eax=resources_word(roots[i]);
        if ((int32_t)g_esi<(int32_t)g_eax) continue;
        uint32_t end=resources_word(g_eax+4);
        if ((int32_t)g_esi>=(int32_t)end) continue;
        player_sub(g_esi,end);
        RESOURCES_INVOKE(f,sites[i],FC_ENTRY(fc_guest_coordbase),g_eax,g_esi);
        return 1;
    }
    return 0;
}

/* Release an entire occupied span. At an outer edge leave both end
   markers in place. Otherwise merge the neighboring free pairs. */
static void pool_join_free(uint32_t index,uint32_t slot) {
    if (!index) {
        player_test(0);
        resources_store(slot+4,g_esi);
        return;
    }
    g_ecx=resources_word(POOL_LAST);
    g_edx=g_ecx-1;
    if (index==g_edx) {
        player_test(index);
        resources_store(slot,g_ebp);
        return;
    }
    pool_remove_pair(slot,index,g_ecx);
    g_eax=2;
    g_edx=resources_word(POOL_LAST)-2;
    g_ecx=resources_word(POOL_CURSOR);
    player_sub(g_ecx,index);
    resources_store(POOL_LAST,g_edx);
    if ((int32_t)g_ecx>=(int32_t)index) {
        player_sub(g_ecx,2);
        g_ecx-=2;
        resources_store(POOL_CURSOR,g_ecx);
    }
}

/* A new first hole shifts every boundary except the arena base.
   Use the same overlapping move as the original owner. */
static void pool_first_hole(uint32_t f) {
    g_edx=resources_word(POOL_LAST)*4;
    g_ecx=g_eax+4;
    player_add(g_eax,12);
    g_eax+=12;
    RESOURCES_INVOKE(f,0x43698d,FC_ENTRY(fc_guest_blockmove),g_eax,g_ecx,g_edx);
    g_edx=resources_word(POOL_TABLE);
    resources_store(g_edx+4,g_esi);
    g_eax=resources_word(POOL_TABLE);
    resources_store(g_eax+8,g_ebp);
    g_edx=resources_word(POOL_LAST)+2;
    g_ecx=resources_word(POOL_CURSOR);
    g_eax=2;
    player_add(g_ecx,2);
    g_ecx+=2;
    resources_store(POOL_LAST,g_edx);
    resources_store(POOL_CURSOR,g_ecx);
}

/* At the upper edge the previous end marker becomes the new last
   boundary. The last occupied region can be empty. */
static void pool_last_hole(uint32_t last) {
    uint32_t slot=g_eax+4*last;
    g_ecx=resources_word(slot);
    resources_store(slot+8,g_ecx);
    g_edx=resources_word(POOL_TABLE);
    g_eax=resources_word(POOL_LAST);
    resources_store(g_edx+4*g_eax,g_esi);
    g_ecx=resources_word(POOL_LAST);
    g_edx=resources_word(POOL_TABLE);
    resources_store(g_edx+4*g_ecx+4,g_ebp);
    g_eax=resources_word(POOL_LAST);
    player_add(g_eax,2);
    g_eax+=2;
    resources_store(POOL_LAST,g_eax);
}

static void pool_split_occupied(uint32_t f,uint32_t index) {
    g_eax=g_ecx+8;
    /* The shift generating the byte count drops the high bits used
       to compute the carry at the move boundary. */
    uint32_t count=resources_word(POOL_LAST)-index+(index<<30);
    g_edx=count*4;
    player_shift(g_edx,(count>>30)&1);
    RESOURCES_INVOKE(f,0x436a3d,FC_ENTRY(fc_guest_blockmove),g_eax,g_ecx,g_edx);
    g_edx=resources_word(POOL_LAST)+2;
    g_ecx=resources_word(POOL_CURSOR);
    g_eax=2;
    player_sub(g_ecx,index);
    resources_store(POOL_LAST,g_edx);
    if ((int32_t)g_ecx>(int32_t)index) {
        player_add(g_ecx,2);
        resources_store(POOL_CURSOR,g_ecx+2);
    }
    g_ecx=resources_word(POOL_TABLE);
    resources_store(g_ecx+g_edi,g_esi);
    g_edx=resources_word(POOL_TABLE);
    resources_store(g_edx+4*index+8,g_ebp);
}

/* Search by the prefix address. The returned index owns the occupied
   span. A partial release at either end can usually extend an existing
   hole with just one store. */
static void pool_return_arena(uint32_t f) {
    player_sub(g_esi,4);
    g_esi-=4;
    RESOURCES_INVOKE(f,0x4368df,FC_ENTRY(fc_guest_arenasearch),g_esi);
    g_ebp=resources_word(g_esi)+g_esi;
    uint32_t index=g_ebx=g_eax;
    g_eax=resources_word(POOL_TABLE);
    g_edi=g_eax+4*index;
    g_ecx=resources_word(g_edi);
    if (g_esi==g_ecx) {
        if (g_ebp==resources_word(g_edi+4)) pool_join_free(index,g_edi);
        else if ((int32_t)index>0) {
            player_test(index);
            resources_store(g_edi,g_ebp);
        } else pool_first_hole(f);
        return;
    }
    g_edx=index+1;
    g_edi=4*g_edx;
    g_ecx=g_eax+g_edi;
    if (g_ebp!=resources_word(g_ecx)) {
        pool_split_occupied(f,index);
        return;
    }
    g_edi=resources_word(POOL_LAST);
    player_sub(g_edx,g_edi);
    if ((int32_t)g_edx<(int32_t)g_edi) resources_store(g_ecx,g_esi);
    else pool_last_hole(g_edi);
}

static int pool_contains_block(void) {
    g_eax=resources_word(POOL_TABLE);
    uint32_t begin=resources_word(g_eax);
    player_sub(g_esi,begin);
    if ((int32_t)g_esi<(int32_t)begin) return 0;
    g_ecx=resources_word(POOL_LAST);
    uint32_t end=resources_word(g_eax+4*g_ecx);
    player_sub(g_esi,end);
    return (int32_t)g_esi<(int32_t)end;
}

void fc_guest_poolfree(void) {
    uint32_t sp=g_esp;
    fc_frame_save(sp);
    g_esi=MEM32(sp+4);
    if (!pool_return_fixed(sp-16)) {
        if (pool_contains_block()) pool_return_arena(sp-16);
        else RESOURCES_INVOKE(sp-16,0x436a83,FC_ENTRY(fc_guest_readerfree),g_esi);
    }
    fc_frame_return(sp);
}

void fc_guest_poolcreate(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+8);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    g_ebx=MEM32(sp+4);
    g_ecx=MEM32(sp+12);
    FcPoolLayout layout=fc_pool_layout(g_ebx,g_eax);
    g_esi=layout.stride;
    g_edi=layout.bytes;
    player_add(layout.bytes-20,20);
    RESOURCES_INVOKE(sp-12,0x43fd0f,FC_ENTRY(fc_guest_poolalloc),g_edi,g_ecx);
    player_test(g_eax);
    if (g_eax) {
        resources_store(g_eax+8,g_ebx);
        resources_store(g_eax+4,g_eax+g_edi);
        resources_store(g_eax+12,g_ebx);
        resources_store(g_eax,g_esi);
        /* Push records in increasing address order. The first
           allocation therefore takes the highest numbered record. */
        g_edx=0;
        g_ecx=g_eax+20;
        player_test(g_ebx);
        if ((int32_t)g_ebx>0) {
            for (uint32_t i=0;i<g_ebx;i++) {
                resources_store(g_ecx,g_edx);
                g_edx=g_ecx;
                g_ecx+=g_esi;
            }
            player_flags(FK_DEC,1,1,g_ecx<g_edx);
        }
        resources_store(g_eax+16,g_edx);
    }
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_poolrelease(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    RESOURCES_INVOKE(sp,0x43fd55,FC_ENTRY(fc_guest_poolfree),g_eax);
    g_esp=sp+4;
}

void fc_guest_descriptoradd(void) {
    uint32_t entry=g_eax=MEM32(g_esp+4);
    g_edx=0;
    resources_store(entry+12,0);
    resources_store(entry+16,0);
    g_ecx=resources_word(DESCRIPTOR_TAIL);
    player_sub(g_ecx,0);
    if (g_ecx) {
        resources_store(entry+16,g_ecx);
        g_ecx=resources_word(DESCRIPTOR_TAIL);
        resources_store(g_ecx+12,entry);
        resources_store(DESCRIPTOR_TAIL,entry);
    } else {
        resources_store(DESCRIPTOR_TAIL,entry);
        resources_store(DESCRIPTOR_HEAD,entry);
    }
    g_esp+=4;
}

/* Only AL is a boolean. Keep the high bytes of the matching address. */
void fc_guest_descriptorhas(void) {
    uint32_t sp=g_esp;
    g_eax=resources_word(DESCRIPTOR_HEAD);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    if (g_eax) {
        uint32_t entry=MEM32(sp+4);
        g_edx=resources_word(entry+24);
        while (g_eax) {
            if (resources_word(g_eax+24)==g_edx) {
                uint32_t id=resources_word(g_eax+28);
                if (id==resources_word(entry+28)) break;
            }
            g_eax=resources_word(g_eax+12);
        }
    }
    player_test(g_eax);
    g_ecx=g_eax!=0;
    g_eax=fc_frame_low8(g_eax,g_ecx);
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_descriptorfind(void) {
    g_eax=resources_word(DESCRIPTOR_HEAD);
    if (g_eax) {
        g_ecx=MEM32(g_esp+8);
        g_edx=MEM32(g_esp+4);
        while (g_eax) {
            if (resources_word(g_eax+24)==g_edx && resources_word(g_eax+28)==g_ecx)
                break;
            g_eax=resources_word(g_eax+12);
        }
    }
    if (g_eax) player_sub(g_ecx,g_ecx);
    else player_test(0);
    g_esp+=4;
}

void fc_guest_chunkbody(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    uint32_t id=MEM32(sp+16);
    if (!id) {
        player_test(g_eax=0);
    } else {
        g_edx=MEM32(sp+4);
        MEM32(sp-8)=g_edi;
        MEM32(sp-12)=g_esi;
        MEM32(sp-16)=g_ebp;
        FcChunkSearch hit=fc_pool_chunk(resources_word,g_edx,MEM32(sp+8),MEM32(sp+12),id);
        g_ecx=hit.cursor-g_edx;
        if (hit.matched) g_ecx=fc_frame_low8(g_ecx,1);
        g_ebp=MEM32(sp-16);
        g_esi=MEM32(sp-12);
        g_edi=MEM32(sp-8);
        /* For a missing nonzero ID the PC still skips a header at
           the final cursor. It does not return the last valid body. */
        player_add(hit.cursor,12);
        g_eax=hit.cursor+12;
    }
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_chunkheader(void) {
    uint32_t sp=g_esp;
    fc_frame_save(sp);
    uint32_t base=MEM32(sp+4),length=MEM32(sp+8),id=MEM32(sp+16);
    FcChunkSearch hit=fc_pool_chunk(resources_word,base,length,MEM32(sp+12),id);
    g_eax=hit.header;
    g_ecx=hit.cursor;
    if (hit.matched) {
        g_edx=fc_frame_low8(id,1);
        player_flags(FK_NARROW(FK_TEST,24),1u<<24,1u<<24,0);
    } else {
        g_edx=hit.cursor-base;
        player_sub(g_edx,length);
    }
    fc_frame_return(sp);
}

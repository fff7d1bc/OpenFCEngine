/* PC bitmap loading. Keep the stream position, actual surface
   pitch, presentation choice and failure cleanup of the supplied engine.
   Guest addresses are 32-bit, including locals shared with child calls. */
#include "rewrite_bitmapio_frame.h"

enum {
    BIO_DEVICE=0x4a0028, BIO_BACK=0x4a002c, BIO_FRONT=0x4a0030,
    BIO_ACTIVE=0x4a0038, BIO_SUSPENDED=0x4a0044, BIO_565=0x511ee0,
    BIO_LEFT=0x49fea0, BIO_TOP=0x49fea4,
    BIO_EXTENSION=0x48af34, BIO_OPEN_MODE=0x4867d4, BIO_RECT=0x5146e0,
    BIO_CREATE=0x18, BIO_DESCRIBE=0x58, BIO_LOCK=0x64, BIO_UNLOCK=0x80,
    BIO_RELEASE=8, BIO_BLT=0x14, BIO_RESTORE=0x6c
};

/* CreateSurface writes its output pointer over the selector argument.
   The fourth caller slot is reserved. */
void fc_guest_bitmapsurface(void) {
    const uint32_t sp=g_esp,desc=sp-BIO_DESC_SIZE;
    MEM32(desc-4)=g_edi;
    g_esp=desc-4;
    bio_clear(0x413e2f,desc,BIO_DESC_SIZE/4);
    uint32_t selector=MEM8(sp+12);
    MEM32(desc)=BIO_DESC_SIZE;
    MEM32(desc+4)=7;
    MEM32(desc+104)=bio_surface_caps(selector);
    MEM32(desc+12)=MEM32(sp+4);
    MEM32(desc+8)=MEM32(sp+8);
    player_flags(FK_NARROW(FK_CMP,24),selector<<24,1u<<24,selector<1);
    g_eax=bio_word(BIO_DEVICE);
    g_edx=bio_word(g_eax);
    g_ecx=desc;
    BIO_SERVICE(desc-4,0x413e7d,g_edx+BIO_CREATE,g_eax,desc,sp+12,0);
    g_eax=g_eax?0:MEM32(sp+12);
    g_edi=MEM32(desc-4);
    player_add(desc,BIO_DESC_SIZE);
    g_esp=sp+4;
}

/* The first dot wins. This comparison is case-sensitive and includes
   the terminating byte. Leave the compared bytes in the low registers. */
static int bio_extension_matches(uint32_t suffix) {
    g_esi=BIO_EXTENSION;
    for (;;) {
        uint32_t input=bio_byte(suffix++);
        uint32_t expected=bio_byte(g_esi++);
        g_edx=fc_frame_low8(g_edx,input);
        g_ecx=fc_frame_low8(g_ecx,input);
        g_ebx=fc_frame_low8(g_ebx,expected);
        if (input!=expected) return 0;
        if (!input) {
            /* The paired comparison advances ESI only after the second
               byte. The original literal's NUL ends a complete pair. */
            if ((g_esi-BIO_EXTENSION)&1u) --g_esi;
            return 1;
        }
    }
}
void fc_guest_bitmapload(void) {
    const uint32_t sp=g_esp,frame=sp-12;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    uint32_t enabled=bio_byte(BIO_ACTIVE);
    if (!enabled) {
        g_eax=0;
        player_test(0);
    } else {
        g_eax=fc_frame_low8(g_eax,enabled);
        fc_frame_test8(enabled,enabled);
        g_edi=MEM32(sp+4);
        BIO_CALL(frame,0x413f39,FC_ENTRY(fc_guest_findbyte),g_edi,'.');
        int accepted=g_eax && bio_extension_matches(g_eax+1);
        g_eax=0;
        player_test(0);
        if (accepted) {
            BIO_CALL(frame,0x413f8c,FC_ENTRY(fc_guest_streamopen),g_edi,BIO_OPEN_MODE);
            g_esi=g_eax;
            player_test(g_esi);
            if (g_esi) {
                BIO_CALL(frame,0x413f9f,FC_ENTRY(fc_guest_bitmapdecode),g_esi);
                g_edi=g_eax;
                BIO_CALL(frame,0x413faa,FC_ENTRY(fc_guest_streamclose),g_esi);
                g_eax=g_edi;
            }
        }
    }
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* The single-row helper returns a byte. High register residues differ
   between the two 24-bit packing paths, including the upper half of EDX. */
static void bio_bgr_row(uint32_t dest,uint32_t src,uint32_t count) {
    for (uint32_t left=count;left;--left) {
        uint32_t blue=bio_byte(src);
        uint32_t green=bio_byte(src+1);
        uint32_t red=bio_byte(src+2);
        int mode=bio_byte(BIO_565)!=0;
        uint32_t packed=bio_bgr(blue,green,red,mode);
        g_edx=(g_edx&0xffff0000u)|(blue>>3);
        if (mode) {
            g_eax=(g_edx&0xffff0000u)|packed;
            g_ecx=green&252u;
        } else {
            g_eax=(red&248u)<<5;
            g_ecx=(g_edx&0xffff0000u)|packed;
        }
        bio_set_pixel(dest,packed);
        src+=3;
        dest+=2;
    }
    player_flags(FK_DEC,1,1,dest<2);
}
static void bio_16_row(uint32_t dest,uint32_t src,uint32_t count) {
    g_ecx=src;
    g_edx=dest;
    for (uint32_t left=count;left;--left) {
        uint32_t pixel=bio_pixel(g_ecx);
        g_eax=pixel&31u;
        bio_set_pixel(g_edx,bio_promote(pixel));
        g_ecx+=2;
        g_edx+=2;
    }
    player_flags(FK_DEC,1,1,0);
}
void fc_guest_bitmaprow(void) {
    const uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    uint32_t input=MEM32(sp+16);
    g_eax=input;
    if ((input==24 || input==16) && MEM32(sp+8)==16) {
        uint32_t count=MEM32(sp+20);
        if (input==24) g_eax=count;
        player_test(count);
        if ((int32_t)count>0) {
            uint32_t src=MEM32(sp+12),dest=MEM32(sp+4);
            if (input==24) bio_bgr_row(dest,src,count);
            else bio_16_row(dest,src,count);
        }
        g_eax=fc_frame_low8(g_eax,1);
    } else {
        g_eax=fc_frame_low8(g_eax,0);
        fc_frame_test8(0,0);
    }
    g_esp=sp+4;
}

void fc_guest_bitmaprelease(void) {
    const uint32_t sp=g_esp;
    uint32_t enabled=bio_byte(BIO_ACTIVE);
    g_eax=fc_frame_low8(g_eax,enabled);
    fc_frame_test8(enabled,enabled);
    if (enabled) {
        MEM32(sp-4)=g_esi;
        g_esi=MEM32(sp+4);
        g_eax=bio_word(g_esi+BIO_SURFACE);
        player_test(g_eax);
        if (g_eax) {
            g_ecx=bio_word(g_eax);
            BIO_SERVICE(sp-4,0x414438,g_ecx+BIO_RELEASE,g_eax);
        }
        BIO_CALL(sp-4,0x41443c,FC_ENTRY(fc_guest_heaprelease),g_esi);
        g_esi=MEM32(sp-4);
    }
    g_esp=sp+4;
}

void fc_guest_bitmapfreelist(void) {
    const uint32_t sp=g_esp,frame=sp-8;
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_edi=MEM32(sp+4);
    g_esi=0;
    uint32_t count=bio_word(g_edi);
    player_sub(count,0);
    while ((int32_t)g_esi<(int32_t)count) {
        uint32_t table=bio_word(g_edi+4);
        g_eax=bio_word(table+4*g_esi);
        if (g_eax) {
            player_test(g_eax);
            BIO_CALL(frame,0x4144c8,FC_ENTRY(fc_guest_bitmaprelease),g_eax);
        }
        /* The passed record and its release callback may alias this list. */
        count=g_eax=bio_word(g_edi);
        ++g_esi;
        player_sub(g_esi,count);
    }
    g_ecx=bio_word(g_edi+4);
    BIO_CALL(frame,0x4144db,FC_ENTRY(fc_guest_heaprelease),g_ecx);
    BIO_CALL(frame,0x4144e4,FC_ENTRY(fc_guest_heaprelease),g_edi);
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* Free only successfully decoded predecessors, in increasing order. */
static void bio_discard_list(uint32_t frame) {
    g_ebx=0;
    player_test(g_edi);
    while ((int32_t)g_ebx<(int32_t)g_edi) {
        g_ecx=bio_word(g_esi+4);
        g_edx=bio_word(g_ecx+4*g_ebx);
        BIO_CALL(frame,0x4145af,FC_ENTRY(fc_guest_bitmaprelease),g_edx);
        ++g_ebx;
        player_sub(g_ebx,g_edi);
    }
    g_eax=bio_word(g_esi+4);
    BIO_CALL(frame,0x4145c0,FC_ENTRY(fc_guest_heaprelease),g_eax);
    BIO_CALL(frame,0x4145c9,FC_ENTRY(fc_guest_heaprelease),g_esi);
}
static int bio_read_list(uint32_t frame,uint32_t count_slot) {
    g_ecx=count_slot;
    BIO_CALL(frame,0x414536,FC_ENTRY(fc_guest_readitems),g_ecx,4,1,g_ebp);
    player_sub(g_eax,1);
    if (g_eax!=1) return 0;
    /* The original assumes both list allocations succeed. A null result
       has no normal return contract. See the two bounded stop controls. */
    BIO_CALL(frame,0x414549,FC_ENTRY(fc_guest_heaprequest),8);
    g_edx=MEM32(count_slot);
    g_esi=g_eax;
    bio_put(g_esi,g_edx);
    g_eax=MEM32(count_slot);
    g_ecx=4*g_eax;
    BIO_CALL(frame,0x414565,FC_ENTRY(fc_guest_heaprequest),g_ecx);
    bio_put(g_esi+4,g_eax);
    g_eax=MEM32(count_slot);
    g_edi=0;
    player_test(g_eax);
    while ((int32_t)g_edi<(int32_t)g_eax) {
        BIO_CALL(frame,0x41457b,FC_ENTRY(fc_guest_bitmapdecode),g_ebp);
        g_edx=bio_word(g_esi+4);
        bio_put(g_edx+4*g_edi,g_eax);
        g_eax=bio_word(g_esi+4);
        if (!bio_word(g_eax+4*g_edi)) {
            bio_discard_list(frame);
            return 0;
        }
        g_eax=MEM32(count_slot);
        ++g_edi;
        player_sub(g_edi,g_eax);
    }
    return 1;
}
void fc_guest_bitmaploadlist(void) {
    const uint32_t sp=g_esp,frame=sp-16;
    g_eax=MEM32(sp+4);
    MEM32(sp-4)=g_ebx; MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi; MEM32(sp-16)=g_edi;
    BIO_CALL(frame,0x4144fb,FC_ENTRY(fc_guest_datapath),0,g_eax);
    uint32_t enabled=bio_byte(BIO_ACTIVE);
    g_ecx=fc_frame_low8(g_ecx,enabled);
    if (enabled) {
        fc_frame_test8(enabled,enabled);
        BIO_CALL(frame,0x41451a,FC_ENTRY(fc_guest_streamopen),g_eax,BIO_OPEN_MODE);
        g_ebp=g_eax;
        player_test(g_ebp);
        if (g_ebp) {
            if (bio_read_list(frame,sp+4)) {
                /* Unlike bitmapload, this success path skips fclose. */
                g_eax=g_esi;
                goto done;
            }
            player_test(g_ebp);
            if (g_ebp) BIO_CALL(frame,0x4145d6,FC_ENTRY(fc_guest_streamclose),g_ebp);
        }
    }
    g_eax=0;
    player_test(0);
done:
    g_edi=MEM32(sp-16); g_esi=MEM32(sp-12);
    g_ebp=MEM32(sp-8); g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* Guest frame offsets, relative to the bottom of the four saved registers.
   The 1 KiB tail is reserved even though the packed headers are small. */
enum {
    BIO_LOCALS=0x4cc, BIO_SAVED=16, BIO_SPACE=BIO_LOCALS+BIO_SAVED,
    B_LINES=0x10, B_PAD=0x14, B_COLUMNS=0x18, B_STRIDE=0x1c,
    B_OBJECT=0x20, B_ROW=0x24, B_POSITION=0x28, B_SCRATCH=0x30,
    B_TRAILER=0x34, B_HEADER=0x38, B_DESC=0x48, B_INFO=0xb4,
    B_BITS=B_INFO+14, B_COMPRESSION=B_INFO+16, B_PIXELS=B_DESC+36
};
static int bio_read_headers(uint32_t frame) {
    const uint32_t pos=frame+B_POSITION;
    g_eax=pos;
    g_ebp=0;
    player_test(0);
    BIO_CALL(frame,0x413fd9,FC_ENTRY(fc_guest_filegetpos),g_ebx,pos);
    player_test(g_eax);
    if (g_eax) return 0;
    g_ecx=frame+B_HEADER;
    BIO_CALL(frame,0x413ff3,FC_ENTRY(fc_guest_readitems),g_ecx,BIO_FILE_HEADER,1,g_ebx);
    player_sub(g_eax,1);
    if (g_eax!=1) return 0;
    g_edx=frame+B_INFO;
    BIO_CALL(frame,0x414010,FC_ENTRY(fc_guest_readitems),g_edx,BIO_INFO_HEADER,1,g_ebx);
    player_sub(g_eax,1);
    if (g_eax!=1) return 0;

    /* The test rejects offsets below 54 too. Embedded list members start
       at the position returned by the stream, not necessarily byte zero. */
    g_eax=bio_file_word(frame+B_HEADER+10);
    g_ecx=g_eax-BIO_ORIGIN;
    if (g_ecx) return 0;
    uint32_t low=MEM32(pos),high=MEM32(pos+4);
    g_esi=MEM32(frame+B_INFO+4);
    g_edi=MEM32(frame+B_INFO+8);
    g_ecx=low+g_eax;
    uint32_t carry=g_ecx<low;
    uint32_t flags=recomp_flags_adc(high,0,carry);
    g_edx=high+carry;
    g_eax=pos;
    MEM32(frame+B_COLUMNS)=g_esi;
    MEM32(frame+B_LINES)=g_edi;
    MEM32(pos)=g_ecx;
    MEM32(pos+4)=g_edx;
    player_flags(FK_EFLAGS,flags,0,flags&1u);
    BIO_CALL(frame,0x414060,FC_ENTRY(fc_guest_filesetpos),g_ebx,pos);
    player_test(g_eax);
    return !g_eax;
}

static int bio_describe_image(uint32_t frame) {
    BIO_CALL(frame,0x414075,FC_ENTRY(fc_guest_bitmapsurface),g_esi,g_edi,1,0);
    MEM32(frame+B_OBJECT)=g_eax;
    player_test(g_eax);
    if (!g_eax) return 0;
    g_edx=frame+B_DESC;
    MEM32(g_edx)=BIO_DESC_SIZE;
    MEM32(g_edx+4)=0x1000;
    g_ecx=bio_word(g_eax);
    BIO_SERVICE(frame,0x4140a1,g_ecx+BIO_DESCRIBE,g_eax,g_edx);
    if (g_eax) return 0;
    /* Capture this pitch before Lock replaces the descriptor. */
    MEM32(frame+B_STRIDE)=MEM32(frame+B_DESC+16);
    return MEM32(frame+B_DESC+84)==16;
}

static int bio_lock_image(uint32_t frame) {
    const uint32_t desc=frame+B_DESC;
    g_esi=bio_source_bytes(MEM32(frame+B_COLUMNS),bio_file_word(frame+B_BITS));
    uint32_t pad=bio_padding(g_esi);
    MEM32(frame+B_PAD)=pad;
    g_edx=(g_esi+pad)*g_edi;
    uint32_t total=bio_file_word(frame+B_HEADER+2);
    uint32_t offset=bio_file_word(frame+B_HEADER+10);
    MEM32(frame+B_TRAILER)=bio_trailing(total,offset,g_esi,pad,g_edi);
    g_esp=frame-4;
    MEM32(g_esp)=0;
    bio_clear(0x41411d,desc,BIO_DESC_SIZE/4);
    g_edi=MEM32(frame+B_OBJECT);
    g_ecx=desc;
    MEM32(desc)=BIO_DESC_SIZE;
    g_eax=bio_word(g_edi);
    BIO_SERVICE(frame,0x41413b,g_eax+BIO_LOCK,g_edi,0,desc,0x21,0);
    player_test(g_eax);
    return !g_eax;
}

/* Source 16-bit pixels can be read directly into the surface. The PC
   selects this path again for each row and checks each short count. */
static int bio_direct_row(uint32_t bits) {
    player_flags(FK_NARROW(FK_CMP,16),bits<<16,16u<<16,bits<16);
    if (bits!=16) return 0;
    uint32_t format=bio_byte(BIO_565);
    g_eax=fc_frame_low8(g_eax,format);
    fc_frame_test8(format,format);
    return !format;
}
static int bio_read_row(uint32_t frame) {
    uint32_t encoding=MEM16(frame+B_BITS);
    int direct=bio_direct_row(encoding);
    int input16=encoding==16;
    uint32_t site=direct?0x4141dd:input16?0x4141b7:0x4141f4;
    BIO_CALL(frame,site,FC_ENTRY(fc_guest_readitems),direct?g_edi:g_ebp,1,g_esi,g_ebx);
    player_sub(g_eax,g_esi);
    if (g_eax!=g_esi) return 0;
    if (!direct) {
        uint32_t source=bio_file_word(frame+B_BITS);
        uint32_t bits=source&65535u,width=MEM32(frame+B_COLUMNS);
        player_flags(FK_TEST,source,65535u,0);
        if (input16) {
            g_edx=bits;
            g_ecx=width;
        } else {
            g_ecx=bits;
            g_eax=width;
        }
        BIO_CALL(frame,0x41421b,FC_ENTRY(fc_guest_bitmaprow),g_edi,16,g_ebp,bits,width);
        /* Unsupported formats leave the destination untouched. The PC
           continues to padding rather than testing the converter's AL. */
    }
    g_eax=MEM32(frame+B_PAD);
    player_test(g_eax);
    if (!g_eax) return 1;
    g_edx=frame+B_SCRATCH;
    BIO_CALL(frame,0x414234,FC_ENTRY(fc_guest_readitems),g_edx,1,g_eax,g_ebx);
    g_ecx=MEM32(frame+B_PAD);
    player_sub(g_eax,g_ecx);
    return g_eax==g_ecx;
}
static int bio_read_rows(uint32_t frame) {
    g_ecx=MEM32(frame+B_PIXELS);
    g_edi=bio_bottom(g_ecx,MEM32(frame+B_STRIDE),MEM32(frame+B_LINES));
    g_eax=MEM32(frame+B_COMPRESSION);
    player_test(g_eax);
    if (g_eax) return 0;
    if (!bio_direct_row(MEM16(frame+B_BITS))) {
        BIO_CALL(frame,0x414180,FC_ENTRY(fc_guest_heaprequest),g_esi);
        g_ebp=g_eax;
    }
    g_eax=MEM32(frame+B_LINES);
    MEM32(frame+B_ROW)=0;
    player_test(g_eax);
    if ((int32_t)g_eax<=0) return 1;
    do {
        if (!bio_read_row(frame)) return 0;
        g_edi-=MEM32(frame+B_STRIDE);
        g_ecx=MEM32(frame+B_LINES);
        g_eax=MEM32(frame+B_ROW)+1;
        MEM32(frame+B_ROW)=g_eax;
        player_sub(g_eax,g_ecx);
    } while ((int32_t)g_eax<(int32_t)g_ecx);
    return 1;
}

static int bio_finish_image(uint32_t frame) {
    g_esi=MEM32(frame+B_TRAILER);
    player_test(g_esi);
    if (g_esi) {
        /* PC files can include a trailer within an embedded member.
           This is a guest read with the original 32-bit count. */
        g_eax=frame+B_SCRATCH;
        BIO_CALL(frame,0x414292,FC_ENTRY(fc_guest_readitems),g_eax,1,g_esi,g_ebx);
        player_sub(g_eax,g_esi);
        if (g_eax!=g_esi) return 0;
    }
    BIO_CALL(frame,0x4142a4,FC_ENTRY(fc_guest_heaprequest),BIO_RECORD_SIZE);
    g_esi=g_eax;
    if (!g_esi) return 0;
    g_edx=MEM32(frame+B_COLUMNS);
    g_eax=0;
    /* +18 and +19 retain their allocation bytes. */
    bio_set_pixel(g_esi+16,0);
    bio_put(g_esi+4,0);
    bio_put(g_esi+8,0);
    bio_put(g_esi+20,0);
    g_ecx=bio_word(BIO_DEVICE);
    bio_put(g_esi+BIO_WIDTH,g_edx);
    g_edx=MEM32(frame+B_STRIDE);
    bio_put(g_esi,g_ecx);
    g_ecx=MEM32(frame+B_LINES);
    bio_put(g_esi+BIO_SURFACE,g_edi);
    bio_put(g_esi+BIO_HEIGHT,g_ecx);
    bio_put(g_esi+BIO_PITCH,g_edx);
    bio_put(g_esi+BIO_BPP,16);
    bio_set_pixel(g_esi+BIO_KEY,0);
    bio_set_pixel(g_esi+BIO_KEY_SOURCE,0);
    player_sub(g_ebp,0);
    if (g_ebp) BIO_CALL(frame,0x4142f5,FC_ENTRY(fc_guest_heaprelease),g_ebp);
    return 1;
}
static void bio_leave_decoder(uint32_t frame,uint32_t record) {
    g_eax=record;
    g_edi=MEM32(frame); g_esi=MEM32(frame+4);
    g_ebp=MEM32(frame+8); g_ebx=MEM32(frame+12);
    player_add(frame+BIO_SAVED,BIO_LOCALS);
    g_esp=frame+BIO_SPACE+4;
}
static void bio_abandon(uint32_t frame) {
    player_test(g_ebp);
    if (g_ebp) BIO_CALL(frame,0x41432b,FC_ENTRY(fc_guest_heaprelease),g_ebp);
    bio_leave_decoder(frame,0);
}
/* All three predecessors push a surface and supply its vtable in EDX.
   Do not look either up again on direct dispatch into this suffix. */
void fc_guest_resume_bitmapdecode_0(void) {
    const uint32_t frame=g_esp+4;
    bio_transfer(0x414323,g_edx+BIO_RELEASE);
    bio_abandon(frame);
}
static void bio_release_failed(uint32_t frame,uint32_t surface) {
    g_edx=bio_word(surface);
    g_esp=frame-4;
    MEM32(g_esp)=surface;
    fc_guest_resume_bitmapdecode_0();
}
void fc_guest_bitmapdecode(void) {
    const uint32_t sp=g_esp,frame=sp-BIO_SPACE;
    MEM32(frame+12)=g_ebx; MEM32(frame+8)=g_ebp;
    MEM32(frame+4)=g_esi; MEM32(frame)=g_edi;
    g_ebx=MEM32(sp+4);
    if (!bio_read_headers(frame) || !bio_describe_image(frame)) {
        bio_abandon(frame);
        return;
    }
    if (!bio_lock_image(frame)) {
        bio_release_failed(frame,g_edi);
        return;
    }
    int success=bio_read_rows(frame);
    uint32_t surface=MEM32(frame+B_OBJECT);
    if (success) g_edi=surface;
    else g_esi=surface;
    g_ecx=MEM32(frame+B_PIXELS);
    g_eax=bio_word(surface);
    BIO_SERVICE(frame,success?0x41426f:0x414316,g_eax+BIO_UNLOCK,surface,g_ecx);
    player_test(g_eax);
    if (g_eax) bio_release_failed(frame,surface);
    else if (success && bio_finish_image(frame)) bio_leave_decoder(frame,g_esi);
    else bio_abandon(frame);
}

/* Build both rectangles in guest memory. A lost surface always restores
   destination then source. The blit itself gets one additional attempt. */
static void bio_rectangles(uint32_t frame,uint32_t x,uint32_t y) {
    g_ecx=bio_word(BIO_LEFT);
    g_edx=bio_word(BIO_TOP);
    uint32_t left=x+g_ecx;
    uint32_t top=y+g_edx;
    player_add(y,g_edx);
    g_edx=left+g_ebp;
    g_ecx=top;
    g_eax=frame+0x24;
    BIO_SERVICE(frame,0x4147e9,BIO_RECT,g_eax,left,top,g_edx,top+g_ebx);
    g_ecx=frame+0x14;
    BIO_SERVICE(frame,0x4147fa,BIO_RECT,g_ecx,0,0,g_ebp,g_ebx);
}
static int bio_blit_attempts(uint32_t frame) {
    uint32_t key=bio_byte(g_edi+BIO_KEY);
    if (key&1) {
        g_edx=bio_blt_flags(key,bio_byte(g_edi+BIO_KEY_SOURCE));
        player_test(g_edx);
        g_ebp=g_edx;
    } else {
        fc_frame_test8(key,1);
        g_ebp=MEM32(frame+16);
    }
    g_ebx=1;
    do {
        g_eax=bio_word(g_esi);
        g_ecx=bio_word(g_edi+BIO_SURFACE);
        g_edx=frame+0x24;
        BIO_SERVICE(frame,0x414846,g_eax+BIO_BLT,g_esi,g_edx,g_ecx,frame+0x14,g_ebp,frame+0x34);
        if (!g_eax) return 1;
        if (g_eax!=0x887601c2u) return 0;
        player_sub(g_eax,0x887601c2u);
        g_eax=bio_word(g_esi);
        BIO_SERVICE(frame,0x414857,g_eax+BIO_RESTORE,g_esi);
        g_eax=bio_word(g_edi+BIO_SURFACE);
        g_ecx=bio_word(g_eax);
        BIO_SERVICE(frame,0x414860,g_ecx+BIO_RESTORE,g_eax);
        if (!g_ebx) return 0;
        player_flags(FK_DEC,g_ebx,1,0);
        --g_ebx;
    } while ((int32_t)g_ebx>=0);
    return 1;
}
void fc_guest_bitmapblit(void) {
    const uint32_t sp=g_esp,frame=sp-0x98;
    MEM32(frame+12)=g_ebx; MEM32(frame+8)=g_ebp;
    MEM32(frame+4)=g_esi; MEM32(frame)=g_edi;
    MEM32(frame+16)=BIO_WAIT;
    int success=0;
    if (!bio_byte(BIO_SUSPENDED) && bio_byte(BIO_ACTIVE)) {
        g_esi=bio_word(BIO_FRONT);
        if (!MEM8(sp+8)) g_esi=bio_word(BIO_BACK);
        g_ebp=MEM32(sp+20);
        g_esp=frame;
        bio_clear(0x414795,frame+0x34,BIO_EFFECT_SIZE/4);
        g_edi=MEM32(sp+4);
        MEM32(frame+0x34)=BIO_EFFECT_SIZE;
        if (!g_ebp) g_ebp=bio_word(g_edi+BIO_WIDTH);
        g_ebx=MEM32(sp+24);
        if (!g_ebx) g_ebx=bio_word(g_edi+BIO_HEIGHT);
        bio_rectangles(frame,MEM32(sp+12),MEM32(sp+16));
        success=bio_blit_attempts(frame);
    }
    g_eax=fc_frame_low8(g_eax,(uint32_t)success);
    g_edi=MEM32(frame); g_esi=MEM32(frame+4);
    g_ebp=MEM32(frame+8); g_ebx=MEM32(frame+12);
    player_add(frame+16,0x88);
    g_esp=sp+4;
}

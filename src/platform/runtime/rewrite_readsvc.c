/* Synchronous descriptor reads and the game runtime's buffered input. */
#include "rewrite_filesvc_frame.h"
#include "core/abi/rewrite_transfer.h"

void fc_guest_readbytes(void) {
    file_locked_fd((FileFdAction){0x47a63b,0x47a64e,0x47a659,0x47a666,0x47a671,FC_ENTRY(fc_guest_readbytesunlocked)},0);
}

enum FileTextEntry {
    FILE_NEW_BLOCK, FILE_NEXT_BYTE, FILE_NEXT_OUTPUT, FILE_TEST_END, FILE_CTRL_Z
};

static inline void file_read_end(uint32_t sp,uint32_t count) {
    g_eax=count;
    g_edi=MEM32(sp-28);
    g_esi=MEM32(sp-24);
    g_ebp=MEM32(sp-20);
    g_ebx=MEM32(sp-16);
    player_add(sp-12,12);
    file_end(sp);
}

/* Last byte was CR. Read a single byte into the guest scratch frame,
   sharing the count pointer with the main request. */
static inline void file_read_after_cr(uint32_t sp) {
    uint32_t top=sp-28;
    g_ecx=MEM32(sp-4);
    g_ebp=0;
    MEM32(top-4)=0;
    MEM32(top-8)=sp-8;
    g_edx=file_word(g_ecx);
    MEM32(top-12)=1;
    MEM32(top-16)=sp-9;
    g_eax=file_word(g_ebx+g_edx+PC_FD_HANDLE);
    MEM32(top-20)=g_eax;
    player_flags(FK_INC,g_edi,1,0);
    ++g_edi;
    file_service(top-20,0x47a7f7,FILE_READ_IAT);
    player_test(g_eax);
    if (!g_eax) {
        file_service(top,0x47a801,PC_FILE_LAST_ERROR);
        g_ebp=g_eax;
    }
    if (g_ebp || !(g_eax=MEM32(sp-8))) {
        file_store8(g_esi++,'\r');
        return;
    }
    g_ecx=MEM32(sp-4);
    g_edx=file_word(g_ecx);
    uint32_t mode=file_byte(g_ebx+g_edx+PC_FD_FLAGS);
    uint32_t next=MEM8(sp-9);
    uint32_t dest=MEM32(sp+8);
    switch (fc_file_lookahead(mode,next,g_esi==dest)) {
    case FC_FILE_LF:
        file_store8(g_esi++,'\n');
        break;
    case FC_FILE_SAVE_BYTE:
        file_store8(g_esi++,'\r');
        g_ecx=file_word(g_ecx);
        file_store8(g_ebx+g_ecx+PC_FD_LOOKAHEAD,next);
        break;
    case FC_FILE_REWIND_LF:
    case FC_FILE_REWIND_OTHER:
        if (g_esi!=dest) player_sub(g_esi,dest);
        else fc_frame_cmp8(next,'\n');
        g_edx=MEM32(sp+4);
        FILE_CALL(top,0x47a855,FC_ENTRY(fc_guest_fileseekunlocked),g_edx,UINT32_MAX,1);
        if (MEM8(sp-9)!='\n') file_store8(g_esi++,'\r');
        break;
    }
}

static void file_read_block(enum FileTextEntry entry) {
    uint32_t sp=g_esp+(entry==FILE_NEW_BLOCK?0:28),top=sp-28;
    /* The four continuations already own the live scratch frame. */
    switch (entry) {
    case FILE_NEXT_BYTE: goto next_byte;
    case FILE_NEXT_OUTPUT: goto advance_output;
    case FILE_TEST_END: goto test_end;
    case FILE_CTRL_Z: goto ctrl_z;
    default: break;
    }
    g_eax=MEM32(sp+12);
    MEM32(sp-16)=g_ebx;
    MEM32(sp-20)=g_ebp;
    MEM32(sp-24)=g_esi;
    MEM32(sp-28)=g_edi;
    g_edi=MEM32(sp+8);
    g_ebp=0;
    g_edx=g_edi;
    if (!g_eax) goto empty;
    g_eax=MEM32(sp+4);
    g_ebx=fc_fd_slot_bytes(g_eax);
    g_esi=file_page_addr(g_eax);
    g_eax=file_word(g_esi);
    MEM32(sp-4)=g_esi;
    g_ecx=g_ebx+g_eax;
    g_eax=fc_file_byte(g_eax,file_byte(g_ecx+PC_FD_FLAGS));
    if (g_eax&FC_FD_EOF) goto empty;
    fc_frame_test8(g_eax,FC_FD_PIPE|FC_FD_DEVICE);
    if (g_eax&(FC_FD_PIPE|FC_FD_DEVICE)) {
        uint32_t saved=file_byte(g_ecx+PC_FD_LOOKAHEAD);
        fc_frame_cmp8(saved,FC_FD_LOOKAHEAD_EMPTY);
        if (saved!=FC_FD_LOOKAHEAD_EMPTY) {
            file_store8(g_edi,saved);
            uint32_t count=MEM32(sp+12);
            g_ecx=file_word(g_esi);
            player_flags(FK_DEC,count,1,g_flag_cf);
            g_edx=g_edi+1;
            g_ebp=1;
            MEM32(sp+12)=count-1;
            file_store8(g_ebx+g_ecx+PC_FD_LOOKAHEAD,FC_FD_LOOKAHEAD_EMPTY);
        }
    }

    /* Even a pending byte that fills the request is followed by the
       zero-length OS read. The guest observes the service result. */
    g_ecx=MEM32(sp+12);
    MEM32(top-4)=0;
    MEM32(top-8)=sp-8;
    MEM32(top-12)=g_ecx;
    MEM32(top-16)=g_edx;
    g_edx=file_word(g_esi);
    g_eax=file_word(g_ebx+g_edx+PC_FD_HANDLE);
    MEM32(top-20)=g_eax;
    file_service(top-20,0x47a716,FILE_READ_IAT);
    player_test(g_eax);
    if (!g_eax) {
        file_service(top,0x47a720,PC_FILE_LAST_ERROR);
        player_sub(g_eax,5);
        if (g_eax==5) {
            file_call(top,0x47a72b,FC_ENTRY(fc_guest_fileerrno),0);
            file_store(g_eax,FC_EBADF);
            file_call(top,0x47a736,FC_ENTRY(fc_guest_filedoserror),0);
            file_store(g_eax,5);
        } else {
            player_sub(g_eax,109);
            if (g_eax==109) goto empty;
            FILE_CALL(top,0x47a756,FC_ENTRY(fc_guest_filemaperror),g_eax);
        }
        file_read_end(sp,UINT32_MAX);
        return;
    }
    g_ecx=file_word(g_esi);
    g_edx=MEM32(sp-8);
    g_ebp+=g_edx;
    g_ecx+=g_ebx+PC_FD_FLAGS;
    g_eax=fc_file_byte(g_eax,file_byte(g_ecx));
    if (!(g_eax&FC_FD_TEXT)) {
        file_read_end(sp,g_ebp);
        return;
    }
    if (g_edx && file_byte(g_edi)=='\n') g_eax|=FC_FD_CRLF;
    else g_eax&=~(unsigned)FC_FD_CRLF;
    file_store8(g_ecx,g_eax);

    /* Compact in place. EDI follows physical bytes, ESI follows logical
       bytes. Argument three becomes the exclusive physical end address. */
    g_eax=MEM32(sp+8);
    g_ebp+=g_eax;
    g_esi=g_edi;
    MEM32(sp+12)=g_ebp;
    if (g_eax>=g_ebp) goto done;
next_byte:
    g_eax=fc_file_byte(g_eax,file_byte(g_edi));
    switch (fc_file_text_input((uint8_t)g_eax,g_edi<g_ebp-1)) {
    case FC_TEXT_END:
        goto ctrl_z;
    case FC_TEXT_BYTE:
        file_store8(g_esi,g_eax);
        ++g_edi;
        break;
    case FC_TEXT_CR:
        if (file_byte(g_edi+1)=='\n') {
            g_edi+=2;
            file_store8(g_esi,'\n');
        } else {
            ++g_edi;
            file_store8(g_esi,'\r');
        }
        break;
    case FC_TEXT_BOUNDARY:
        file_read_after_cr(sp);
        goto test_end;
    }
advance_output:
    ++g_esi;
test_end:
    g_ebp=MEM32(sp+12);
    if (g_edi<g_ebp) goto next_byte;
    goto done;
ctrl_z:
    g_eax=MEM32(sp-4);
    g_ecx=file_word(g_eax);
    g_ebx+=g_ecx+PC_FD_FLAGS;
    g_eax=fc_file_byte(g_eax,file_byte(g_ebx));
    if (!(g_eax&FC_FD_DEVICE)) file_store8(g_ebx,g_eax|FC_FD_EOF);
done:
    file_read_end(sp,g_esi-MEM32(sp+8));
    return;
empty:
    file_read_end(sp,0);
}

void fc_guest_readbytesunlocked(void) { file_read_block(FILE_NEW_BLOCK); }
void fc_guest_resume_readbytesunlocked_0(void) { file_read_block(FILE_NEXT_BYTE); }
void fc_guest_resume_readbytesunlocked_1(void) { file_read_block(FILE_NEXT_OUTPUT); }
void fc_guest_resume_readbytesunlocked_2(void) { file_read_block(FILE_TEST_END); }
void fc_guest_resume_readbytesunlocked_3(void) { file_read_block(FILE_CTRL_Z); }

void fc_guest_readbuffer(void) {
    uint32_t sp=g_esp;
    g_eax=file_word(PC_STREAM_ATTEMPTS);
    MEM32(sp-4)=FC_IO_DEFAULT;
    player_flags(FK_INC,g_eax,1,g_flag_cf);
    ++g_eax;
    file_store(PC_STREAM_ATTEMPTS,g_eax);
    file_call(sp,0x47e7f0,FC_ENTRY(fc_guest_heaprequest),1);
    g_ecx=MEM32(sp+4);
    int allocated=g_eax!=0;
    file_store(g_ecx+PC_STREAM_BUFFER,g_eax);
    g_eax=file_word(g_ecx+PC_STREAM_FLAGS);
    if (allocated) {
        g_edx=file_word(g_ecx+PC_STREAM_BUFFER);
        g_eax|=FC_IO_OWN;
        fc_frame_test8(g_eax,g_eax);
        file_store(g_ecx+PC_STREAM_FLAGS,g_eax);
        file_store(g_ecx+PC_STREAM_CAPACITY,FC_IO_DEFAULT);
    } else {
        /* Allocation failure leaves a two-byte buffer inside FILE. */
        g_eax|=FC_IO_UNBUFFERED;
        fc_frame_test8(g_eax,g_eax);
        file_store(g_ecx+PC_STREAM_CAPACITY,2);
        file_store(g_ecx+PC_STREAM_FLAGS,g_eax);
        g_eax=g_ecx+PC_STREAM_SCRATCH;
        g_edx=g_eax;
        file_store(g_ecx+PC_STREAM_BUFFER,g_eax);
    }
    file_store(g_ecx+PC_STREAM_CURSOR,g_edx);
    file_store(g_ecx+PC_STREAM_LEFT,0);
    file_end(sp);
}

void fc_guest_readfill(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-8)=g_edi;
    g_eax=file_word(g_esi+PC_STREAM_FLAGS);
    FcStreamAccess access=fc_file_begin_read(g_eax);
    if (access==FC_STREAM_DENIED) goto fail;
    if (access==FC_STREAM_WRITING) {
        file_store(g_esi+PC_STREAM_FLAGS,g_eax|FC_IO_ERROR);
        goto fail;
    }
    g_eax|=FC_IO_READ;
    fc_frame_test32(g_eax,FC_IO_STORAGE);
    file_store(g_esi+PC_STREAM_FLAGS,g_eax);
    if (g_eax&FC_IO_STORAGE) {
        g_eax=file_word(g_esi+PC_STREAM_BUFFER);
        file_store(g_esi+PC_STREAM_CURSOR,g_eax);
    } else {
        FILE_CALL(sp-8,0x47a555,FC_ENTRY(fc_guest_readbuffer),g_esi);
    }
    g_ecx=file_word(g_esi+PC_STREAM_CAPACITY);
    g_edx=file_word(g_esi+PC_STREAM_BUFFER);
    g_eax=file_word(g_esi+PC_STREAM_FD);
    FILE_CALL(sp-8,0x47a570,FC_ENTRY(fc_guest_readbytes),g_eax,g_edx,g_ecx);
    file_store(g_esi+PC_STREAM_LEFT,g_eax);
    uint32_t stop=fc_file_read_stop(g_eax);
    if (stop) {
        g_ecx=file_word(g_esi+PC_STREAM_FLAGS);
        file_store(g_esi+PC_STREAM_LEFT,0);
        g_ecx|=stop;
        file_store(g_esi+PC_STREAM_FLAGS,g_ecx);
        goto fail;
    }
    g_edx=file_word(g_esi+PC_STREAM_FLAGS);
    if (!(g_edx&(FC_IO_WRITE|FC_IO_UPDATE))) {
        g_ecx=file_word(g_esi+PC_STREAM_FD);
        if (g_ecx==UINT32_MAX) g_ecx=PC_FD_NONE;
        else {
            g_edi=file_word(file_page_addr(g_ecx));
            g_ecx=g_edi+fc_fd_slot_bytes(g_ecx);
        }
        unsigned mask=FC_FD_TEXT|FC_FD_EOF;
        g_ecx=fc_file_byte(g_ecx,file_byte(g_ecx+PC_FD_FLAGS)&mask);
        if ((uint8_t)g_ecx==mask) file_store(g_esi+PC_STREAM_FLAGS,g_edx|FC_IO_CTRLZ);
    }
    if (file_word(g_esi+PC_STREAM_CAPACITY)==FC_IO_SMALL) {
        g_ecx=file_word(g_esi+PC_STREAM_FLAGS);
        if (fc_file_default_buffer(g_ecx)) file_store(g_esi+PC_STREAM_CAPACITY,FC_IO_DEFAULT);
    }
    file_store(g_esi+PC_STREAM_LEFT,g_eax-1);
    g_eax=file_word(g_esi+PC_STREAM_CURSOR);
    g_edx=file_byte(g_eax);
    player_flags(FK_INC,g_eax,1,0);
    file_store(g_esi+PC_STREAM_CURSOR,g_eax+1);
    g_eax=g_edx;
    goto end;
fail:
    file_fail();
end:
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    file_end(sp);
}

void fc_guest_readline(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    g_ebx=MEM32(sp+8);
    MEM32(sp-8)=g_ebp;
    g_ebp=MEM32(sp+4);
    MEM32(sp-12)=g_edi;
    g_edi=g_ebp;
    MEM32(sp+4)=g_ebp;
    if ((int32_t)g_ebx<=0) {
        g_eax=0;
        player_test(0);
        goto end;
    }
    MEM32(sp-16)=g_esi;
    g_esi=MEM32(sp+12);
    player_test(g_ebx);
    FILE_CALL(sp-16,0x478471,FC_ENTRY(fc_guest_streamlock),g_esi);
    for (;;) {
        player_flags(FK_DEC,g_ebx,1,g_flag_cf);
        if (!--g_ebx) break;
        g_eax=file_word(g_esi+PC_STREAM_LEFT);
        player_flags(FK_DEC,g_eax,1,g_flag_cf);
        --g_eax;
        file_store(g_esi+PC_STREAM_LEFT,g_eax);
        if (!(g_eax>>31)) {
            g_ecx=file_word(g_esi+PC_STREAM_CURSOR);
            g_eax=file_byte(g_ecx);
            file_store(g_esi+PC_STREAM_CURSOR,++g_ecx);
        } else {
            FILE_CALL(sp-16,0x478491,FC_ENTRY(fc_guest_readfill),g_esi);
        }
        if (g_eax==UINT32_MAX) {
            player_sub(g_edi,g_ebp);
            if (g_edi!=g_ebp) break;
            /* No data: leave the destination untouched. */
            g_edi=0;
            player_test(0);
            FILE_CALL(sp-16,0x4784c6,FC_ENTRY(fc_guest_streamunlock),g_esi);
            goto unlocked;
        }
        file_store8(g_edi++,g_eax);
        fc_frame_cmp8(g_eax,'\n');
        if ((uint8_t)g_eax=='\n') break;
    }
    file_store8(g_edi,0);
    g_edi=MEM32(sp+4);
    FILE_CALL(sp-16,0x4784b0,FC_ENTRY(fc_guest_streamunlock),g_esi);
unlocked:
    g_eax=g_edi;
    g_esi=MEM32(sp-16);
end:
    g_edi=MEM32(sp-12);
    g_ebp=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    file_end(sp);
}

void fc_guest_readitems(void) {
    file_locked_stream((FileStreamAction){0x477627,0x47763f,0x47764a,FC_ENTRY(fc_guest_readitemsunlocked)},FILE_READ_ITEMS);
}

/* MOVSD then MOVSB. Neither pointer must be dword-aligned. For overlap
   with unread source bytes, retain the original forward element order. */
static inline void file_copy_elements(uint32_t dst,uint32_t src,uint32_t count,unsigned width) {
    if (!count) return;
    uint32_t length=count*width;
    if (dst-src>=length) {
        memmove((void*)ADDR(dst),(const void*)ADDR(src),length);
        return;
    }
    for (;count;--count,src+=width,dst+=width) {
        uint32_t value=0;
        memcpy(&value,(const void*)ADDR(src),width);
        memcpy((void*)ADDR(dst),&value,width);
    }
}

void fc_guest_readitemsunlocked(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    MEM32(sp-8)=g_ebx;
    MEM32(sp-12)=g_ebp;
    MEM32(sp-16)=g_esi;
    MEM32(sp-20)=g_edi;
    g_ebp=MEM32(sp+12)*MEM32(sp+8);
    g_edi=MEM32(sp+4);
    MEM32(sp+4)=g_edi;
    MEM32(sp-4)=g_ebp;
    if (!g_ebp) {
        g_eax=0;
        player_test(0);
        goto end;
    }
    g_ebx=MEM32(sp+16);
    g_esi=(file_word(g_ebx+PC_STREAM_FLAGS)&FC_IO_STORAGE)
        ?file_word(g_ebx+PC_STREAM_CAPACITY):FC_IO_DEFAULT;
    MEM32(sp+16)=g_esi;
    do {
        uint32_t storage=file_word(g_ebx+PC_STREAM_FLAGS)&FC_IO_STORAGE;
        if (storage) g_eax=file_word(g_ebx+PC_STREAM_LEFT);
        FcFileTransfer next=fc_file_transfer(g_ebp,g_esi,storage?g_eax:0);
        if (next.buffered_bytes) {
            g_eax=next.buffered_bytes;
            g_esi=file_word(g_ebx+PC_STREAM_CURSOR);
            g_ebp-=g_eax;
            uint32_t whole=g_eax&~3u;
            file_copy_elements(g_edi,g_esi,g_eax>>2,4);
            file_copy_elements(g_edi+whole,g_esi+whole,g_eax&3,1);
            g_esi=file_word(g_ebx+PC_STREAM_LEFT)-g_eax;
            g_edx=file_word(g_ebx+PC_STREAM_CURSOR)+g_eax;
            g_ecx=MEM32(sp+4)+g_eax;
            file_store(g_ebx+PC_STREAM_LEFT,g_esi);
            file_store(g_ebx+PC_STREAM_CURSOR,g_edx);
            MEM32(sp+4)=g_ecx;
            g_edi=g_ecx;
            g_esi=MEM32(sp+16);
        } else if (next.direct) {
            uint32_t count=fc_file_request(g_ebp,g_esi);
            if (g_esi) {
                g_edx=g_ebp-count;
                player_sub(g_ebp,g_edx);
            } else player_test(0);
            MEM32(sp-24)=count;
            g_eax=file_word(g_ebx+PC_STREAM_FD);
            MEM32(sp-28)=g_edi;
            MEM32(sp-32)=g_eax;
            file_call(sp-20,0x477706,FC_ENTRY(fc_guest_readbytes),3);
            uint32_t stop=fc_file_read_stop(g_eax);
            if (stop) {
                g_edx=file_word(g_ebx+PC_STREAM_FLAGS);
                g_edx|=stop;
                file_store(g_ebx+PC_STREAM_FLAGS,g_edx);
                player_test(0);
                goto partial;
            }
            g_ebp-=g_eax;
            g_edi+=g_eax;
            MEM32(sp+4)=g_edi;
        } else {
            player_sub(g_ebp,g_esi);
            FILE_CALL(sp-20,0x477722,FC_ENTRY(fc_guest_readfill),g_ebx);
            if (g_eax==UINT32_MAX) {
                player_sub(MEM32(sp-4),g_ebp);
                goto partial;
            }
            file_store8(g_edi,g_eax);
            g_ecx=file_word(g_ebx+PC_STREAM_CAPACITY);
            ++g_edi;
            --g_ebp;
            MEM32(sp+4)=g_edi;
            MEM32(sp+16)=g_ecx;
            g_esi=g_ecx;
        }
    } while (g_ebp);
    player_test(g_ebp);
    g_eax=MEM32(sp+12);
    goto end;
partial: {
        /* Zero element sizes returned above. Only complete elements
           count when the service stops short. EDX retains the remainder. */
        uint32_t delivered=MEM32(sp-4)-g_ebp;
        uint32_t size=MEM32(sp+8);
        FcFileItems count=fc_file_items(delivered,size);
        g_eax=count.whole;
        g_edx=count.partial;
    }
end:
    g_edi=MEM32(sp-20);
    g_esi=MEM32(sp-16);
    g_ebp=MEM32(sp-12);
    g_ebx=MEM32(sp-8);
    g_ecx=MEM32(sp-4);
    file_end(sp);
}

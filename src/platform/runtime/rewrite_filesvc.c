/* File descriptors, error words and stream positions on the guest stack. */
#include "rewrite_filesvc_frame.h"
#include "core/abi/rewrite_transfer.h"

static inline void file_tls_word(uint32_t site,unsigned offset) {
    uint32_t sp=g_esp;
    file_call(sp,site,FC_ENTRY(fc_guest_threadstate),0);
    player_add(g_eax,offset);
    g_eax+=offset;
    file_end(sp);
}
void fc_guest_fileerrno(void) { file_tls_word(0x47abf0,8); }
void fc_guest_filedoserror(void) { file_tls_word(0x47ac00,12); }

void fc_guest_filehandle(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    g_ecx=file_word(PC_FD_LIMIT);
    player_sub(g_eax,g_ecx);
    if (g_eax<g_ecx) {
        g_ecx=fc_fd_page(g_eax);
        g_edx=fc_fd_slot_words(g_eax);
        g_eax=file_word(PC_FD_PAGES+4*g_ecx)+4*g_edx;
        g_ecx=fc_file_byte(g_ecx,file_byte(g_eax+PC_FD_FLAGS));
        fc_frame_test8(g_ecx,FC_FD_OPEN);
        if (g_ecx&FC_FD_OPEN) {
            g_eax=file_word(g_eax+PC_FD_HANDLE);
            file_end(sp);
            return;
        }
    }
    file_bad_fd(sp,0x47ed3f,0x47ed4a);
    file_end(sp);
}

void fc_guest_filemaperror(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    file_call(sp-4,0x47ab71,FC_ENTRY(fc_guest_filedoserror),0);
    g_ecx=MEM32(sp+4);
    g_esi=0;
    file_store(g_eax,g_ecx);
    for (g_eax=FILE_ERROR_MAP;g_eax<FILE_ERROR_END;g_eax+=8) {
        uint32_t code=file_word(g_eax);
        player_sub(g_ecx,code);
        if (g_ecx==code) {
            file_call(sp-4,0x47abd3,FC_ENTRY(fc_guest_fileerrno),0);
            g_ecx=file_word(FILE_ERROR_MAP+8*g_esi+4);
            file_store(g_eax,g_ecx);
            g_esi=MEM32(sp-4);
            file_end(sp);
            return;
        }
        ++g_esi;
    }
    uint32_t mapped=fc_file_error_fallback(g_ecx);
    uint32_t site=mapped==FC_EACCES?0x47ab9c:mapped==FC_ENOMEM?0x47abb9:0x47abc6;
    player_sub(g_ecx,mapped==FC_EACCES?36:g_ecx<188?188:202);
    file_call(sp-4,site,FC_ENTRY(fc_guest_fileerrno),0);
    file_store(g_eax,mapped);
    g_esi=MEM32(sp-4);
    file_end(sp);
}

void fc_guest_fileseek(void) {
    file_locked_fd((FileFdAction){0x47ae4b,0x47ae5e,0x47ae69,0x47ae76,0x47ae81,FC_ENTRY(fc_guest_fileseekunlocked)},0);
}
void fc_guest_fileseek64(void) {
    file_locked_fd((FileFdAction){0x47fcac,0x47fcc4,0x47fcd1,0x47fce1,0x47fcec,FC_ENTRY(fc_guest_fileseek64unlocked)},1);
}

/* A successful reposition clears the descriptor EOF bit only. Re-read
   the descriptor page after the import. The flag byte can have changed. */
static inline void file_clear_eof(uint32_t fd) {
    g_ecx=fc_fd_slot_words(fd);
    g_edx=file_word(file_page_addr(fd));
    g_eax=g_edx+4*g_ecx+PC_FD_FLAGS;
    g_ecx=fc_file_byte(g_ecx,file_byte(g_eax));
    fc_frame_test8(g_ecx,0xfd);
    g_ecx&=~(unsigned)FC_FD_EOF;
    file_store8(g_eax,g_ecx);
}

static inline void file_seek_unlocked(int wide) {
    uint32_t sp=g_esp,top=sp-(wide?12:8);
    if (wide) {
        player_sub(sp,8);
        g_eax=MEM32(sp+8);
        g_ecx=MEM32(sp+12);
        MEM32(top)=g_esi;
        MEM32(sp-8)=g_eax;
        MEM32(sp-4)=g_ecx;
    } else {
        MEM32(top+4)=g_esi;
        MEM32(top)=g_edi;
    }
    g_esi=MEM32(sp+4);
    FILE_CALL(top,wide?0x47fd29:0x47aea7,FC_ENTRY(fc_guest_filehandle),g_esi);
    player_sub(g_eax,UINT32_MAX);
    if (g_eax==UINT32_MAX) {
        file_call(top,wide?0x47fd36:0x47aeb4,FC_ENTRY(fc_guest_fileerrno),0);
        file_store(g_eax,FC_EBADF);
        file_fail();
        if (wide) g_edx=UINT32_MAX;
        goto end;
    }
    if (wide) {
        MEM32(top-4)=MEM32(sp+16);
        g_ecx=sp-4;
        g_edx=MEM32(sp-8);
        MEM32(top-8)=g_ecx;
    } else {
        g_ecx=MEM32(sp+12);
        g_edx=MEM32(sp+8);
        MEM32(top-4)=g_ecx;
        MEM32(top-8)=0;
    }
    MEM32(top-12)=g_edx;
    MEM32(top-16)=g_eax;
    file_service(top-16,wide?0x47fd5c:0x47aed2,FILE_POINTER_IAT);
    if (wide) MEM32(sp-8)=g_eax;
    else g_edi=g_eax;
    player_sub(g_eax,UINT32_MAX);
    if (g_eax==UINT32_MAX) {
        /* Only the low word is the API sentinel. A zero last error
           admits that exact bit pattern as a valid position. */
        file_service(top,wide?0x47fd6b:0x47aedf,PC_FILE_LAST_ERROR);
        player_test(g_eax);
        if (g_eax) {
            FILE_CALL(top,wide?0x47fd76:0x47aeee,FC_ENTRY(fc_guest_filemaperror),g_eax);
            file_fail();
            if (wide) g_edx=UINT32_MAX;
            goto end;
        }
    }
    file_clear_eof(g_esi);
    if (wide) {
        g_eax=MEM32(sp-8);
        g_edx=MEM32(sp-4);
    } else g_eax=g_edi;
end:
    if (wide) {
        g_esi=MEM32(top);
        player_add(sp-8,8);
    } else {
        g_esi=MEM32(top+4);
        g_edi=MEM32(top);
    }
    file_end(sp);
}

void fc_guest_fileseekunlocked(void) { file_seek_unlocked(0); }
void fc_guest_fileseek64unlocked(void) { file_seek_unlocked(1); }

void fc_guest_filetell(void) {
    file_locked_stream((FileStreamAction){0x477837,0x477840,0x47784b,FC_ENTRY(fc_guest_filetellunlocked)},FILE_TELL);
}
void fc_guest_filetell64(void) {
    file_locked_stream((FileStreamAction){0x47cc48,0x47cc51,0x47cc5e,FC_ENTRY(fc_guest_filetell64unlocked)},FILE_TELL64);
}
void fc_guest_filemove(void) {
    file_locked_stream((FileStreamAction){0x477a17,0x477a2a,0x477a35,FC_ENTRY(fc_guest_filemoveunlocked)},FILE_MOVE);
}
void fc_guest_filemove64(void) {
    file_locked_stream((FileStreamAction){0x47cb57,0x47cb6f,0x47cb7a,FC_ENTRY(fc_guest_filemove64unlocked)},FILE_MOVE64);
}

void fc_guest_fileflush(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    g_esi=MEM32(sp+4);
    g_ebx=0;
    g_eax=file_word(g_esi+PC_STREAM_FLAGS);
    g_ecx=g_eax&(FC_IO_READ|FC_IO_WRITE);
    fc_frame_cmp8(g_ecx,FC_IO_WRITE);
    if (g_ecx==FC_IO_WRITE) {
        fc_frame_test32(g_eax,FC_IO_BUFFERED);
        if (g_eax&FC_IO_BUFFERED) {
            g_eax=file_word(g_esi+PC_STREAM_BUFFER);
            g_edi=file_word(g_esi+PC_STREAM_CURSOR)-g_eax;
            player_test(g_edi);
            if ((int32_t)g_edi>0) {
                g_edx=file_word(g_esi+PC_STREAM_FD);
                FILE_CALL(sp-12,0x47944e,FC_ENTRY(fc_guest_fdwrite),g_edx,g_eax,g_edi);
                player_sub(g_eax,g_edi);
                uint32_t written=g_eax;
                g_eax=file_word(g_esi+PC_STREAM_FLAGS);
                FcFileFlush result=fc_file_flush(g_edi,written,g_eax);
                if (result==FC_FLUSH_ERROR) {
                    g_ebx=UINT32_MAX;
                    player_test(g_ebx);
                    file_store(g_esi+PC_STREAM_FLAGS,g_eax|FC_IO_ERROR);
                } else {
                    fc_frame_test8(g_eax,FC_IO_UPDATE);
                    if (result==FC_FLUSH_CLEAR_WRITE) {
                        fc_frame_test8(g_eax,0xfd);
                        file_store(g_esi+PC_STREAM_LEFT,0);
                        file_store(g_esi+PC_STREAM_FLAGS,g_eax&~(unsigned)FC_IO_WRITE);
                        g_eax=file_word(g_esi+PC_STREAM_BUFFER);
                        goto reset;
                    }
                }
            }
        }
    }
    g_eax=file_word(g_esi+PC_STREAM_BUFFER);
    file_store(g_esi+PC_STREAM_LEFT,0);
reset:
    file_store(g_esi+PC_STREAM_CURSOR,g_eax);
    g_eax=g_ebx;
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    file_end(sp);
}

void fc_guest_filesetpos(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+8);
    MEM32(sp-4)=0;
    g_ecx=file_word(g_eax+4);
    g_edx=file_word(g_eax);
    g_eax=MEM32(sp+4);
    MEM32(sp-8)=g_ecx;
    MEM32(sp-12)=g_edx;
    MEM32(sp-16)=g_eax;
    file_call(sp,0x4781a2,FC_ENTRY(fc_guest_filemove64),4);
    file_end(sp);
}
void fc_guest_filegetpos(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    FILE_CALL(sp,0x4781b5,FC_ENTRY(fc_guest_filetell64),g_eax);
    g_ecx=MEM32(sp+8);
    file_store(g_ecx,g_eax);
    file_store(g_ecx+4,g_edx);
    g_edx=file_word(g_ecx);
    g_eax=file_word(g_ecx+4);
    g_edx&=g_eax;
    g_eax=g_edx==UINT32_MAX?UINT32_MAX:0;
    player_test(g_eax);
    file_end(sp);
}

/* A relative move first resolves the logical position through tell, then
   becomes an absolute move. Even a failed flush is followed by the seek. */
static inline void file_move_unlocked(int wide,void (*tell)(void),void (*seek)(void)) {
    uint32_t sp=g_esp,top=sp-8;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(top)=g_edi;
    g_eax=file_word(g_esi+PC_STREAM_FLAGS);
    fc_frame_test8(g_eax,FC_IO_MODES);
    if (!(g_eax&FC_IO_MODES)) goto bad_move;
    g_edi=MEM32(sp+(wide?16:12));
    if (g_edi>2) {
        player_sub(g_edi,2);
        goto bad_move;
    }
    g_eax&=~(unsigned)FC_IO_EOF;
    player_sub(g_edi,1);
    file_store(g_esi+PC_STREAM_FLAGS,g_eax);
    if (g_edi==1) {
        FILE_CALL(top,wide?0x47cbbe:0x477a7a,tell,g_esi);
        uint32_t low=MEM32(sp+8);
        g_ecx=low+g_eax;
        if (wide) {
            g_eax=MEM32(sp+12)+g_edx+(g_ecx<low);
            MEM32(sp+12)=g_eax;
        }
        MEM32(sp+8)=g_ecx;
        g_edi=0;
        player_test(0);
    }
    FILE_CALL(top,wide?0x47cbdd:0x477a8f,FC_ENTRY(fc_guest_fileflush),g_esi);
    g_eax=file_word(g_esi+PC_STREAM_FLAGS);
    fc_frame_test8(g_eax,FC_IO_UPDATE);
    if (g_eax&FC_IO_UPDATE) {
        fc_frame_test8(g_eax,0xfc);
        g_eax&=~3u;
        file_store(g_esi+PC_STREAM_FLAGS,g_eax);
    } else {
        fc_frame_test8(g_eax,FC_IO_READ);
        if (g_eax&FC_IO_READ) {
            fc_frame_test8(g_eax,FC_IO_OWN);
            if (g_eax&FC_IO_OWN) {
                fc_frame_test8(g_eax>>8,FC_IO_CUSTOM>>8);
                if (fc_file_default_buffer(g_eax)) file_store(g_esi+PC_STREAM_CAPACITY,FC_IO_SMALL);
            }
        }
    }
    if (wide) {
        g_eax=MEM32(sp+12);
        g_ecx=MEM32(sp+8);
        g_edx=file_word(g_esi+PC_STREAM_FD);
        FILE_CALL(top,0x47cc16,seek,g_edx,g_ecx,g_eax,g_edi);
        g_eax=(g_eax&g_edx)==UINT32_MAX?UINT32_MAX:0;
        player_test(g_eax);
    } else {
        g_eax=MEM32(sp+8);
        g_ecx=file_word(g_esi+PC_STREAM_FD);
        FILE_CALL(top,0x477ac3,seek,g_ecx,g_eax,g_edi);
        uint32_t ok=g_eax!=UINT32_MAX;
        player_flags(FK_DEC,ok,1,ok);
        g_eax=ok-1;
    }
    goto end;
bad_move:
    file_call(top,wide?0x47cc2a:0x477ad6,FC_ENTRY(fc_guest_fileerrno),0);
    file_store(g_eax,FC_EINVAL);
    file_fail();
end:
    g_edi=MEM32(top);
    g_esi=MEM32(sp-4);
    file_end(sp);
}
void fc_guest_filemoveunlocked(void) {
    file_move_unlocked(0,FC_ENTRY(fc_guest_filetellunlocked),FC_ENTRY(fc_guest_fileseek));
}
void fc_guest_filemove64unlocked(void) {
    file_move_unlocked(1,FC_ENTRY(fc_guest_filetell64unlocked),FC_ENTRY(fc_guest_fileseek64));
}

/* The position of a text stream counts CRLF as two physical bytes.
   Count one extra byte per LF actually crossed in the converted buffer. */
static inline uint32_t file_text_extra(uint32_t begin,uint32_t end) {
    uint32_t extra=0;
    for (uint32_t p=begin;p<end;++p) extra+=file_byte(p)=='\n';
    return extra;
}

static inline void file_tell_end(uint32_t sp,int wide) {
    uint32_t locals=wide?12:8,top=sp-locals-16;
    g_edi=MEM32(top);
    g_esi=MEM32(top+4);
    g_ebp=MEM32(top+8);
    g_ebx=MEM32(top+12);
    player_add(sp-locals,locals);
    file_end(sp);
}

/* The wide suffix consumes both the live stream position and the
   unsigned cursor delta from the stack. */
static inline void file_tell64_finish(uint32_t sp,uint32_t delta) {
    uint64_t position=fc_file_position(MEM32(sp-8),MEM32(sp-4));
    g_ecx=fc_file_high(position);
    position+=delta;
    g_eax=fc_file_low(position);
    g_edx=fc_file_high(position);
    file_tell_end(sp,1);
}

static inline void file_tell_unlocked(int wide,void (*seek)(void)) {
    uint32_t sp=g_esp,top=sp-(wide?28:24);
    uint32_t stream=MEM32(sp+4);
    MEM32(top+12)=g_ebx;
    MEM32(top+8)=g_ebp;
    MEM32(top+4)=g_esi;
    MEM32(top)=g_edi;
    if (wide) g_ebp=stream;
    else g_esi=stream;
    g_eax=file_word(stream+PC_STREAM_LEFT);
    g_ebx=file_word(stream+PC_STREAM_FD);
    player_test(g_eax);
    if ((int32_t)g_eax<0) file_store(stream+PC_STREAM_LEFT,0);
    if (wide) {
        FILE_CALL(top,0x47cc93,seek,g_ebx,0,0,1);
        g_ecx=g_edx;
        g_esi=g_eax;
        MEM32(sp-4)=g_ecx;
        MEM32(sp-8)=g_esi;
    } else {
        FILE_CALL(top,0x477881,seek,g_ebx,0,1);
        g_ecx=g_eax;
        MEM32(sp-4)=g_ecx;
    }
    /* Both widths test the sign of the most significant word. For
       64-bit results with high word zero the low word is unsigned. */
    if ((int32_t)g_ecx<0) goto fail;
    g_eax=file_word(stream+PC_STREAM_FLAGS);
    if (!(g_eax&FC_IO_BUFFERED)) {
        if (wide) {
            uint32_t remaining=file_word(stream+PC_STREAM_LEFT);
            uint64_t position=fc_file_position(g_esi,g_ecx)-(uint64_t)(int32_t)remaining;
            g_eax=fc_file_low(position);
            g_ecx=fc_file_high(position);
            g_edx=g_ecx;
        } else {
            g_eax=g_ecx;
            g_ecx=file_word(stream+PC_STREAM_LEFT);
            g_eax-=g_ecx;
        }
        goto end;
    }
    g_ecx=file_word(stream+PC_STREAM_CURSOR);
    g_edi=file_word(stream+PC_STREAM_BUFFER);
    uint32_t delta=g_ecx-g_edi;
    MEM32(top+16)=delta;
    if (wide) g_esi=delta;
    else g_edx=delta;
    if (g_eax&(FC_IO_READ|FC_IO_WRITE)) {
        uint32_t page=file_word(file_page_addr(g_ebx));
        if (wide) g_edx=page;
        else g_ebp=page;
        uint32_t status=file_byte(page+fc_fd_slot_bytes(g_ebx)+PC_FD_FLAGS);
        if ((status&FC_FD_TEXT) && g_edi<g_ecx) {
            delta+=file_text_extra(g_edi,g_ecx);
            MEM32(top+16)=delta;
            if (wide) g_esi=delta;
            else g_edx=delta;
        }
    } else if (!(g_eax&FC_IO_UPDATE)) {
        fc_frame_test8(g_eax,FC_IO_UPDATE);
        file_call(top,wide?0x47ce42:0x4779ee,FC_ENTRY(fc_guest_fileerrno),0);
        file_store(g_eax,FC_EINVAL);
        goto fail;
    }

    uint32_t low=MEM32(top+20),high=wide?MEM32(top+24):0;
    if (!(low|high)) {
        g_eax=delta;
        if (wide) g_edx=0;
        goto end;
    }
    if (file_byte(stream+PC_STREAM_FLAGS)&FC_IO_READ) {
        g_eax=file_word(stream+PC_STREAM_LEFT);
        if (!g_eax) {
            MEM32(top+16)=0;
            delta=0;
            if (!wide) g_edx=0;
            goto position;
        }
        /* The span includes bytes already consumed. The original probes
           EOF in text mode, seeking back if this is an interior block. */
        g_esi=g_ecx+g_eax-g_edi;
        g_ecx=fc_fd_page(g_ebx);
        g_ebp=PC_FD_PAGES+4*g_ecx;
        g_edi=fc_fd_slot_bytes(g_ebx);
        uint32_t page=file_word(g_ebp);
        if (wide) {
            g_edx=page;
            g_eax=fc_fd_slot(g_ebx);
        } else g_eax=page;
        uint32_t mode=file_byte(page+g_edi+PC_FD_FLAGS);
        fc_frame_test8(mode,FC_FD_TEXT);
        if (mode&FC_FD_TEXT) {
            if (wide) FILE_CALL(top,0x47cd8e,seek,g_ebx,0,0,2);
            else FILE_CALL(top,0x47795f,seek,g_ebx,0,2);
            g_ecx=low;
            player_sub(g_eax,low);
            if (wide && g_eax==low) player_sub(g_edx,high);
            if (g_eax==low && (!wide || g_edx==high)) {
                uint32_t base=file_word(stream+PC_STREAM_BUFFER);
                g_esi+=file_text_extra(base,base+g_esi);
                if (file_word(stream+PC_STREAM_FLAGS)&FC_IO_CTRLZ) ++g_esi;
            } else {
                if (wide) {
                    g_eax=high;
                    FILE_CALL(top,0x47cdd0,seek,g_ebx,g_ecx,g_eax,0);
                } else {
                    FILE_CALL(top,0x477996,seek,g_ebx,g_ecx,0);
                }
                if (g_esi<=FC_IO_SMALL && fc_file_default_buffer(file_word(stream+PC_STREAM_FLAGS)))
                    g_esi=FC_IO_SMALL;
                else g_esi=file_word(stream+PC_STREAM_CAPACITY);
                page=file_word(g_ebp);
                if (file_byte(page+g_edi+PC_FD_FLAGS)&FC_FD_CRLF) ++g_esi;
            }
        }
        if (wide) {
            MEM32(sp-4)=high-(low<g_esi);
            MEM32(sp-8)=low-g_esi;
        } else {
            g_edx=MEM32(sp-8);
            MEM32(sp-4)=low-g_esi;
        }
    }
position:
    if (wide) {
        file_tell64_finish(sp,delta);
        return;
    }
    g_ecx=MEM32(sp-4);
    g_eax=g_ecx+g_edx;
    goto end;
fail:
    g_eax=UINT32_MAX;
    if (wide) g_edx=UINT32_MAX;
end:
    file_tell_end(sp,wide);
}
void fc_guest_filetellunlocked(void) { file_tell_unlocked(0,FC_ENTRY(fc_guest_fileseek)); }
void fc_guest_filetell64unlocked(void) { file_tell_unlocked(1,FC_ENTRY(fc_guest_fileseek64)); }
void fc_guest_resume_filetell64unlocked_0(void) {
    uint32_t sp=g_esp+28;
    file_tell64_finish(sp,MEM32(sp-12));
}

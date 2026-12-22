/* PC file operations. The CRT's lock table, FILE objects and
   descriptor pages stay in guest memory. Every external service still goes
   through the existing guest import resolver. */
#include "rewrite_fileops_frame.h"
#include "native_fileops.h"
#include "rewrite_file_layout.h"

enum {
    FO_LOCKS=0x495690, FO_STD=0x495404,
    FO_COMMIT=0x4cd95c, FO_MODE=0x4cd99c, FO_UMASK=0x4cd650,
    FO_CREATE=0x5144f8, FO_SET_STD=0x5144fc, FO_WRITE=0x51454c,
    FO_CLOSE=0x51459c, FO_INIT=0x5145c0, FO_ENTER=0x514604, FO_LEAVE=0x514608
};

void fc_guest_crtlockinit(void) {
    uint32_t sp=g_esp;
    g_eax=fo_word(FO_LOCKS+4*17);
    MEM32(sp-4)=g_esi;
    g_esi=fo_word(FO_INIT);
    FO_IAT(sp-4,0x47a23d,0,g_eax);
    g_ecx=fo_word(FO_LOCKS+4*13);
    FO_IAT(sp-4,0x47a246,0,g_ecx);
    g_edx=fo_word(FO_LOCKS+4*9);
    FO_IAT(sp-4,0x47a24f,0,g_edx);
    g_eax=fo_word(FO_LOCKS+4);
    FO_IAT(sp-4,0x47a257,0,g_eax);
    g_esi=MEM32(sp-4);
    fo_finish(sp);
}

void fc_guest_crtlock(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    MEM32(sp-8)=g_edi;
    g_edi=fo_word(g_ebp+8);
    uint32_t slot=FO_LOCKS+4*g_edi;
    g_eax=fo_word(slot);
    player_test(g_eax);
    if (!g_eax) {
        /* Allocation occurs before taking the protecting lock. A rival
           can install the section between the first and second reads. */
        MEM32(sp-12)=g_esi;
        FO_CALL(sp-12,0x47a275,FC_ENTRY(fc_guest_heaprequest),24);
        g_esi=g_eax;
        player_test(g_esi);
        if (!g_esi) FO_CALL(sp-12,0x47a285,FC_ENTRY(fc_guest_fatalruntime),17);
        FO_CALL(sp-12,0x47a28f,FC_ENTRY(fc_guest_crtlock),17);
        g_eax=fo_word(slot);
        player_test(g_eax);
        if (!g_eax) {
            FO_IAT(sp-12,0x47a2a3,FO_INIT,g_esi);
            fo_store(slot,g_esi);
        } else {
            FO_CALL(sp-12,0x47a2b2,FC_ENTRY(fc_guest_heaprelease),g_esi);
        }
        FO_CALL(sp-12,0x47a2bc,FC_ENTRY(fc_guest_crtunlock),17);
        g_esi=MEM32(sp-12);
    }
    g_eax=fo_word(slot);
    FO_IAT(sp-8,0x47a2cd,FO_ENTER,g_eax);
    g_edi=MEM32(sp-8);
    g_ebp=MEM32(sp-4);
    fo_finish(sp);
}
void fc_guest_crtunlock(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    g_eax=fo_word(g_ebp+8);
    g_ecx=fo_word(FO_LOCKS+4*g_eax);
    FO_IAT(sp-4,0x47a2ee,FO_LEAVE,g_ecx);
    g_ebp=MEM32(sp-4);
    fo_finish(sp);
}

static void fo_stream_section(int by_index,int take) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    g_eax=fo_word(g_ebp+8);
    /* The pointer form checks both endpoints of the static table. The
       indexed form uses a signed comparison and trusts its caller. */
    uint32_t last=PC_STREAM_STATIC+(FC_STATIC_STREAMS-1)*FC_STREAM_BYTES;
    int compact=by_index?fc_stream_static_index(g_eax)
                        :g_eax>=PC_STREAM_STATIC && g_eax<=last;
    if (compact) {
        if (!by_index) g_eax=(g_eax-PC_STREAM_STATIC)/FC_STREAM_BYTES;
        player_add(g_eax,PC_STREAM_FIRST_LOCK);
        g_eax+=PC_STREAM_FIRST_LOCK;
        uint32_t site=take?(by_index?0x47a34f:0x47a320):(by_index?0x47a3bf:0x47a390);
        FO_CALL(sp-4,site,take?FC_ENTRY(fc_guest_crtlock):FC_ENTRY(fc_guest_crtunlock),g_eax);
    } else {
        if (by_index) g_eax=fo_word(g_ebp+12);
        player_add(g_eax,PC_STREAM_LOCK);
        g_eax+=PC_STREAM_LOCK;
        uint32_t site=take?(by_index?0x47a360:0x47a32e):(by_index?0x47a3d0:0x47a39e);
        FO_IAT(sp-4,site,take?FO_ENTER:FO_LEAVE,g_eax);
    }
    g_ebp=MEM32(sp-4);
    fo_finish(sp);
}
void fc_guest_streamlock(void) { fo_stream_section(0,1); }
void fc_guest_streamlockat(void) { fo_stream_section(1,1); }
void fc_guest_streamunlock(void) { fo_stream_section(0,0); }
void fc_guest_streamunlockat(void) { fo_stream_section(1,0); }

static void fo_ensure_section(uint32_t top,int reserve) {
    /* The reservation loop and standalone lock both recheck generation
       under CRT lock 17. INC preserves carry from the controlled service. */
    FO_CALL(top,reserve?0x47ea9e:0x47ed8e,FC_ENTRY(fc_guest_crtlock),17);
    g_eax=fo_word(g_esi+PC_FD_LOCK_GENERATION);
    player_test(g_eax);
    if (!g_eax) {
        if (reserve) g_ecx=g_esi+PC_FD_LOCK;
        else g_edx=g_esi+PC_FD_LOCK;
        FO_IAT(top,reserve?0x47eab1:0x47eda1,FO_INIT,g_esi+PC_FD_LOCK);
        uint32_t generation=fo_word(g_esi+PC_FD_LOCK_GENERATION);
        player_flags(FK_INC,generation,1,g_flag_cf);
        fo_store(g_esi+PC_FD_LOCK_GENERATION,generation+1);
    }
    FO_CALL(top,reserve?0x47eabc:0x47edac,FC_ENTRY(fc_guest_crtunlock),17);
}
void fc_guest_fdlock(void) {
    uint32_t sp=g_esp,fd=MEM32(sp+4);
    MEM32(sp-4)=g_ebx; MEM32(sp-8)=g_esi; MEM32(sp-12)=g_edi;
    g_ecx=fc_fd_page(fd);
    g_ebx=PC_FD_PAGES+4*g_ecx;
    g_edi=fc_fd_slot_bytes(fd);
    g_esi=fo_word(g_ebx)+g_edi;
    g_eax=fo_word(g_esi+PC_FD_LOCK_GENERATION);
    player_test(g_eax);
    if (!g_eax) fo_ensure_section(sp-12,0);
    g_eax=fo_word(g_ebx);
    g_ecx=g_eax+g_edi+PC_FD_LOCK;
    FO_IAT(sp-12,0x47edbb,FO_ENTER,g_ecx);
    g_edi=MEM32(sp-12); g_esi=MEM32(sp-8); g_ebx=MEM32(sp-4);
    fo_finish(sp);
}
void fc_guest_fdunlock(void) {
    uint32_t sp=g_esp,fd=MEM32(sp+4);
    uint32_t page=fc_fd_page(fd);
    player_shift(page,(fd>>4)&1);
    g_edx=fc_fd_slot_words(fd);
    g_eax=fo_word(PC_FD_PAGES+4*page);
    g_ecx=g_eax+4*g_edx+PC_FD_LOCK;
    FO_IAT(sp,0x47edeb,FO_LEAVE,g_ecx);
    fo_finish(sp);
}

/* The table lock protects page discovery and growth. On success the table
   lock is released but the new descriptor's own section remains held. */
static void fo_grow_descriptors(uint32_t sp) {
    FO_CALL(sp-24,0x47eb3c,FC_ENTRY(fc_guest_heaprequest),FC_FD_PAGE_BYTES);
    g_edx=0;
    player_sub(g_eax,0);
    if (!g_eax) return;
    g_ebx=fo_word(PC_FD_LIMIT)+FC_FD_SLOTS;
    g_ecx=g_eax+FC_FD_PAGE_BYTES;
    fo_store(PC_FD_PAGES+4*g_edi,g_eax);
    fo_store(PC_FD_LIMIT,g_ebx);
    if (g_eax<g_ecx) {
        g_ecx=fc_frame_low8(g_ecx,FC_FD_LOOKAHEAD_EMPTY);
        do {
            fo_store8(g_eax+PC_FD_FLAGS,0);
            fo_store(g_eax+PC_FD_HANDLE,UINT32_MAX);
            fo_store8(g_eax+PC_FD_LOOKAHEAD,g_ecx);
            fo_store(g_eax+PC_FD_LOCK_GENERATION,g_edx);
            g_esi=fo_word(PC_FD_PAGES+4*g_edi)+FC_FD_PAGE_BYTES;
            g_eax+=FC_FD_BYTES;
        } while (g_eax<g_esi);
    }
    player_shift(g_edi<<5,(g_edi>>27)&1);
    g_edi<<=5;
    g_eax=g_edi;
    MEM32(sp-8)=g_eax;
    FO_CALL(sp-24,0x47eb9a,FC_ENTRY(fc_guest_fdlock),g_eax);
}

static int fo_try_descriptor(uint32_t sp) {
    if (fo_byte(g_esi+PC_FD_FLAGS)&FC_FD_OPEN) return 0;
    g_eax=fo_word(g_esi+PC_FD_LOCK_GENERATION);
    player_test(g_eax);
    if (!g_eax) fo_ensure_section(sp-24,1);
    g_edi=g_esi+PC_FD_LOCK;
    FO_IAT(sp-24,0x47eac8,FO_ENTER,g_edi);
    uint32_t flags=fo_byte(g_esi+PC_FD_FLAGS);
    if (flags&FC_FD_OPEN) {
        fc_frame_test8(flags,FC_FD_OPEN);
        FO_IAT(sp-24,0x47ead5,FO_LEAVE,g_edi);
        return 0;
    }
    fo_store(g_esi+PC_FD_HANDLE,UINT32_MAX);
    g_esi-=fo_word(g_ebp);
    /* EAX carries the sign correction used by the original signed /36. */
    g_eax=g_esi>>31;
    g_edx=(uint32_t)((int32_t)g_esi/FC_FD_BYTES)+g_ebx;
    MEM32(sp-8)=g_edx;
    return 1;
}

void fc_guest_fdreserve(void) {
    uint32_t sp=g_esp;
    player_sub(sp,8);
    MEM32(sp-12)=g_ebx; MEM32(sp-16)=g_ebp;
    MEM32(sp-20)=g_esi; MEM32(sp-24)=g_edi;
    MEM32(sp-8)=UINT32_MAX;
    FO_CALL(sp-24,0x47ea61,FC_ENTRY(fc_guest_crtlock),18);
    g_edi=0;
    MEM32(sp-4)=0;
    g_ebx=0;
    g_ebp=PC_FD_PAGES;
    player_test(0);
    do {
        g_esi=fo_word(g_ebp);
        player_test(g_esi);
        if (!g_esi) {
            fo_grow_descriptors(sp);
            break;
        }
        g_eax=g_esi+FC_FD_PAGE_BYTES;
        if (g_esi<g_eax) {
            do {
                if (fo_try_descriptor(sp)) break;
                g_edx=fo_word(g_ebp)+FC_FD_PAGE_BYTES;
                g_esi+=FC_FD_BYTES;
            } while (g_esi<g_edx);
        }
        player_sub(MEM32(sp-8),UINT32_MAX);
        if (MEM32(sp-8)!=UINT32_MAX) break;
        g_edi=MEM32(sp-4)+1;
        g_ebp+=4;
        g_ebx+=FC_FD_SLOTS;
        player_sub(g_ebp,PC_FD_LIMIT);
        MEM32(sp-4)=g_edi;
    } while (g_ebp<PC_FD_LIMIT);
    FO_CALL(sp-24,0x47eba4,FC_ENTRY(fc_guest_crtunlock),18);
    g_eax=MEM32(sp-8);
    g_edi=MEM32(sp-24); g_esi=MEM32(sp-20);
    g_ebp=MEM32(sp-16); g_ebx=MEM32(sp-12);
    player_add(sp-8,8);
    fo_finish(sp);
}

static inline void fo_error(uint32_t top,uint32_t errno_site,uint32_t dos_site,
                            uint32_t error,uint32_t dos) {
    FO_CALL(top,errno_site,FC_ENTRY(fc_guest_fileerrno));
    fo_store(g_eax,error);
    FO_CALL(top,dos_site,FC_ENTRY(fc_guest_filedoserror));
    fo_store(g_eax,dos);
    fo_fail();
}
static void fo_std_handle(uint32_t top,int assign) {
    /* The guest publishes the local change even if SetStdHandle fails. */
    uint32_t fd=g_ecx;
    player_sub(fd,0);
    if (fd) {
        player_flags(FK_DEC,fd,1,0);
        --g_ecx;
        if (g_ecx) {
            player_flags(FK_DEC,g_ecx,1,0);
            if (--g_ecx) return;
        }
    }
    uint32_t site=assign?(fd==0?0x47ec33:fd==1?0x47ec1f:0x47ec0b):0x47ecd1;
    FO_IAT(top,site,FO_SET_STD,-10u-fd,assign?g_ebx:0);
}
static void fo_change_handle(int assign) {
    uint32_t sp=g_esp;
    g_ecx=MEM32(sp+4);
    g_eax=fo_word(PC_FD_LIMIT);
    MEM32(sp-4)=g_ebx; MEM32(sp-8)=g_esi; MEM32(sp-12)=g_edi;
    player_sub(g_ecx,g_eax);
    if (g_ecx>=g_eax) goto invalid;
    g_edi=PC_FD_PAGES+4*fc_fd_page(g_ecx);
    g_eax=fc_fd_slot(g_ecx);
    g_edx=fo_word(g_edi);
    g_esi=FC_FD_BYTES*g_eax;
    if (assign) {
        uint32_t handle=fo_word(g_edx+g_esi+PC_FD_HANDLE);
        player_sub(handle,UINT32_MAX);
        if (handle!=UINT32_MAX) goto invalid;
        g_eax=fo_word(FO_STD);
        g_ebx=MEM32(sp+8);
        if (g_eax==1) fo_std_handle(sp-12,1);
    } else {
        g_ebx=fc_frame_low8(g_ebx,fo_byte(g_edx+g_esi+PC_FD_FLAGS));
        g_eax=g_edx+g_esi;
        g_edx=1;
        fc_frame_test8(g_edx,g_ebx);
        if (!(g_ebx&FC_FD_OPEN)) goto invalid;
        uint32_t handle=fo_word(g_eax+PC_FD_HANDLE);
        player_sub(handle,UINT32_MAX);
        if (handle==UINT32_MAX) goto invalid;
        if (fo_word(FO_STD)==1) fo_std_handle(sp-12,0);
    }
    g_eax=fo_word(g_edi);
    fo_store(g_eax+g_esi+PC_FD_HANDLE,assign?g_ebx:UINT32_MAX);
    g_eax=0;
    player_test(0);
    goto finish;
invalid:
    fo_error(sp-12,assign?0x47ec44:0x47ece6,assign?0x47ec4f:0x47ecf1,9,0);
finish:
    g_edi=MEM32(sp-12); g_esi=MEM32(sp-8); g_ebx=MEM32(sp-4);
    fo_finish(sp);
}
void fc_guest_fdassign(void) { fo_change_handle(1); }
void fc_guest_fdclear(void) { fo_change_handle(0); }
void fc_guest_fdterminal(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    g_ecx=fo_word(PC_FD_LIMIT);
    if (g_eax>=g_ecx) {
        g_eax=0;
        player_test(0);
    } else {
        g_ecx=fc_fd_page(g_eax);
        g_edx=fc_fd_slot_words(g_eax);
        g_eax=fo_word(PC_FD_PAGES+4*g_ecx);
        g_eax=fc_frame_low8(g_eax,fo_byte(g_eax+4*g_edx+PC_FD_FLAGS));
        g_eax=fo_mask(g_eax,FC_FD_DEVICE);
    }
    fo_finish(sp);
}

static void fo_new_stream(uint32_t top) {
    player_shift(g_esi<<2,(g_esi>>30)&1);
    g_esi<<=2;
    FO_CALL(top,0x47aafc,FC_ENTRY(fc_guest_heaprequest),PC_STREAM_HEAP_BYTES);
    g_ecx=fo_word(PC_STREAM_TABLE);
    fo_store(g_ecx+g_esi,g_eax);
    g_edx=fo_word(PC_STREAM_TABLE);
    g_eax=fo_word(g_edx+g_esi);
    if (!g_eax) return;
    player_add(g_eax,PC_STREAM_LOCK);
    g_eax+=PC_STREAM_LOCK;
    FO_IAT(top,0x47ab1e,FO_INIT,g_eax);
    g_eax=fo_word(PC_STREAM_TABLE);
    g_ecx=fo_word(g_eax+g_esi);
    player_add(g_ecx,PC_STREAM_LOCK);
    g_ecx+=PC_STREAM_LOCK;
    FO_IAT(top,0x47ab30,FO_ENTER,g_ecx);
    g_edx=fo_word(PC_STREAM_TABLE);
    g_edi=fo_word(g_edx+g_esi);
}

void fc_guest_streamreserve(void) {
    uint32_t sp=g_esp,top=sp-16;
    MEM32(sp-4)=g_ebx; MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi; MEM32(sp-16)=g_edi;
    g_ebp=g_edi=0;
    player_test(0);
    FO_CALL(top,0x47aa9a,FC_ENTRY(fc_guest_crtlock),2);
    g_eax=fo_word(PC_STREAM_COUNT);
    g_esi=0;
    if ((int32_t)g_eax>0) {
        g_ebx=fc_frame_low8(g_ebx,FC_IO_MODES);
        do {
            g_eax=fo_word(PC_STREAM_TABLE);
            g_eax=fo_word(g_eax+4*g_esi);
            if (!g_eax) {
                fo_new_stream(top);
                break;
            }
            uint32_t flags=fo_byte(g_eax+PC_STREAM_FLAGS);
            if (!(flags&FC_IO_MODES)) {
                fc_frame_test8(flags,g_ebx);
                FO_CALL(top,0x47aac6,FC_ENTRY(fc_guest_streamlockat),g_esi,g_eax);
                g_ecx=fo_word(PC_STREAM_TABLE);
                g_eax=fo_word(g_ecx+4*g_esi);
                flags=fo_byte(g_eax+PC_STREAM_FLAGS);
                if (!(flags&FC_IO_MODES)) {
                    g_edi=fo_word(g_ecx+4*g_esi);
                    break;
                }
                fc_frame_test8(flags,g_ebx);
                FO_CALL(top,0x47aade,FC_ENTRY(fc_guest_streamunlockat),g_esi,g_eax);
            }
            g_eax=fo_word(PC_STREAM_COUNT);
            ++g_esi;
        } while ((int32_t)g_esi<(int32_t)g_eax);
    }
    player_sub(g_edi,g_ebp);
    if (g_edi) {
        fo_store(g_edi+PC_STREAM_LEFT,0);
        fo_store(g_edi+PC_STREAM_FLAGS,0);
        fo_store(g_edi+PC_STREAM_BUFFER,0);
        fo_store(g_edi+PC_STREAM_CURSOR,0);
        fo_store(g_edi+PC_STREAM_AUX,0);
        fo_store(g_edi+PC_STREAM_FD,UINT32_MAX);
    }
    FO_CALL(top,0x47ab5a,FC_ENTRY(fc_guest_crtunlock),2);
    g_eax=g_edi;
    g_edi=MEM32(sp-16); g_esi=MEM32(sp-12);
    g_ebp=MEM32(sp-8); g_ebx=MEM32(sp-4);
    fo_finish(sp);
}

/* Both public descriptor operations validate and lock the same entry.
   Validation failure stores EBADF and a zero DOS error in that order. */
static void fo_locked_descriptor(int write_op) {
    uint32_t sp=g_esp,top=sp-8;
    g_eax=fo_word(PC_FD_LIMIT);
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-8)=g_edi;
    player_sub(g_esi,g_eax);
    if (g_esi>=g_eax) goto invalid;
    g_ecx=fc_fd_page(g_esi);
    g_edx=fc_fd_slot_words(g_esi);
    g_eax=fo_word(PC_FD_PAGES+4*g_ecx);
    uint32_t status=fo_byte(g_eax+4*g_edx+PC_FD_FLAGS);
    fc_frame_test8(status,FC_FD_OPEN);
    if (!(status&FC_FD_OPEN)) goto invalid;
    FO_CALL(top,write_op?0x47af4b:0x47a40b,FC_ENTRY(fc_guest_fdlock),g_esi);
    if (write_op) {
        g_ecx=MEM32(sp+12);
        g_edx=MEM32(sp+8);
        FO_CALL(top,0x47af5e,FC_ENTRY(fc_guest_fdwriteraw),g_esi,g_edx,g_ecx);
    } else {
        FO_CALL(top,0x47a414,FC_ENTRY(fc_guest_fdcloseraw),g_esi);
    }
    g_edi=g_eax;
    FO_CALL(top,write_op?0x47af69:0x47a41f,FC_ENTRY(fc_guest_fdunlock),g_esi);
    g_eax=g_edi;
    goto finish;
invalid:
    fo_error(top,write_op?0x47af76:0x47a42c,write_op?0x47af81:0x47a437,9,0);
finish:
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    fo_finish(sp);
}
void fc_guest_fdclose(void) { fo_locked_descriptor(0); }
void fc_guest_fdwrite(void) { fo_locked_descriptor(1); }

/* stdout and stderr may point at one OS handle. Even on that path the
   selected descriptor is disassociated and its status byte is cleared. */
static uint32_t fo_close_handle(uint32_t top) {
    FO_CALL(top,0x47a457,FC_ENTRY(fc_guest_filehandle),g_esi);
    if (g_eax==UINT32_MAX) return 0;
    if (g_esi==1 || g_esi==2) {
        player_sub(g_esi,g_esi);
        FO_CALL(top,0x47a470,FC_ENTRY(fc_guest_filehandle),1);
        g_edi=g_eax;
        FO_CALL(top,0x47a47c,FC_ENTRY(fc_guest_filehandle),2);
        player_sub(g_edi,g_eax);
        if (g_edi==g_eax) return 0;
    } else {
        player_sub(g_esi,2);
    }
    FO_CALL(top,0x47a489,FC_ENTRY(fc_guest_filehandle),g_esi);
    FO_IAT(top,0x47a492,FO_CLOSE,g_eax);
    player_test(g_eax);
    if (g_eax) return 0;
    FO_IAT(top,0x47a49c,PC_FILE_LAST_ERROR);
    return 1;
}

void fc_guest_fdcloseraw(void) {
    uint32_t sp=g_esp,top=sp-8;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-8)=g_edi;
    if (fo_close_handle(top)) g_edi=g_eax;
    else {
        g_edi=0;
        player_test(0);
    }
    FO_CALL(top,0x47a4a9,FC_ENTRY(fc_guest_fdclear),g_esi);
    g_eax=fc_fd_page(g_esi);
    g_esi=fc_fd_slot(g_esi);
    g_ecx=fc_fd_slot_words(g_esi);
    g_edx=fo_word(PC_FD_PAGES+4*g_eax);
    player_test(g_edi);
    fo_store8(g_edx+g_ecx*4+PC_FD_FLAGS,0);
    if (g_edi) {
        FO_CALL(top,0x47a4cd,FC_ENTRY(fc_guest_filemaperror),g_edi);
        fo_fail();
    } else {
        g_eax=0;
        player_test(0);
    }
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    fo_finish(sp);
}

void fc_guest_streamfreebuf(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    g_eax=fo_word(g_esi+PC_STREAM_FLAGS);
    fc_frame_test8(g_eax,FC_IO_MODES);
    if (g_eax&FC_IO_MODES) {
        fc_frame_test8(g_eax,FC_IO_OWN);
        if (g_eax&FC_IO_OWN) {
            g_eax=fo_word(g_esi+PC_STREAM_BUFFER);
            FO_CALL(sp-4,0x47a4f4,FC_ENTRY(fc_guest_heaprelease),g_eax);
            g_eax=fo_word(g_esi+PC_STREAM_FLAGS)&~(uint32_t)(FC_IO_OWN|FC_IO_CUSTOM);
            fo_store(g_esi+PC_STREAM_FLAGS,g_eax);
            g_eax=0;
            player_test(0);
            fo_store(g_esi+PC_STREAM_CURSOR,0);
            fo_store(g_esi+PC_STREAM_BUFFER,0);
            fo_store(g_esi+PC_STREAM_LEFT,0);
        }
    }
    g_esi=MEM32(sp-4);
    fo_finish(sp);
}
void fc_guest_streamcloseraw(void) {
    uint32_t sp=g_esp,top=sp-8;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-8)=g_edi;
    g_edi=UINT32_MAX;
    uint32_t flags=fo_byte(g_esi+PC_STREAM_FLAGS);
    fc_frame_test8(flags,FC_IO_MODES);
    if (flags&FC_IO_MODES) {
        FO_CALL(top,0x4775c0,FC_ENTRY(fc_guest_fileflush),g_esi);
        g_edi=g_eax;
        FO_CALL(top,0x4775cb,FC_ENTRY(fc_guest_streamfreebuf),g_esi);
        g_eax=fo_word(g_esi+PC_STREAM_FD);
        FO_CALL(top,0x4775d7,FC_ENTRY(fc_guest_fdclose),g_eax);
        player_test(g_eax);
        if ((int32_t)g_eax<0) {
            g_edi=UINT32_MAX;
            player_test(g_edi);
        } else {
            g_eax=fo_word(g_esi+PC_STREAM_AUX);
            player_test(g_eax);
            if (g_eax) {
                FO_CALL(top,0x4775fa,FC_ENTRY(fc_guest_heaprelease),g_eax);
                fo_store(g_esi+PC_STREAM_AUX,0);
            }
        }
    }
    g_eax=g_edi;
    fo_store(g_esi+PC_STREAM_FLAGS,0);
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    fo_finish(sp);
}
void fc_guest_streamclose(void) {
    uint32_t sp=g_esp,top=sp-8;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-8)=g_edi;
    g_edi=UINT32_MAX;
    uint32_t flags=fo_byte(g_esi+PC_STREAM_FLAGS);
    fc_frame_test8(flags,FC_IO_STRING);
    if (flags&FC_IO_STRING) {
        fo_store(g_esi+PC_STREAM_FLAGS,0);
    } else {
        FO_CALL(top,0x47758c,FC_ENTRY(fc_guest_streamlock),g_esi);
        FO_CALL(top,0x477595,FC_ENTRY(fc_guest_streamcloseraw),g_esi);
        g_edi=g_eax;
        FO_CALL(top,0x4775a0,FC_ENTRY(fc_guest_streamunlock),g_esi);
    }
    g_eax=g_edi;
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    fo_finish(sp);
}

/* The text workspace has 1028 bytes. The stop check follows each *input*
   byte, so a final LF can grow a 1023-byte prefix to 1025 output bytes. */
enum {
    FO_WRITE_FRAME=0x42c, FO_TRANSFERRED=0x10, FO_ROW=0x14, FO_ERROR=0x18,
    FO_SUBMITTED=0x1c, FO_INSERTED=0x20, FO_TABLE=0x24, FO_STAGE=0x28
};

_Static_assert(FO_WRITE_FRAME-FO_STAGE>=FC_TEXT_MAX,"text stage extent");

static uint8_t fo_text_take(void *context) {
    (void)context;
    return (uint8_t)fo_byte(g_edi++);
}
static void fo_text_put(void *context,uint32_t offset,uint8_t byte,int inserted) {
    uint32_t top=*(const uint32_t *)context;
    uint32_t destination=top+FO_STAGE+offset;
    if (inserted) {
        uint32_t count=MEM32(top+FO_INSERTED);
        fo_store8(destination,byte);
        MEM32(top+FO_INSERTED)=count+1;
    } else fo_store8(destination,byte);
}
static void fo_text_write(uint32_t top) {
    const FcTextOutput output={&top,fo_text_take,fo_text_put};
    g_ebp=MEM32(top+FO_WRITE_FRAME+8);
    MEM32(top+FO_ERROR)=0;
    g_edi=g_ebp;
    while (g_edi-g_ebp<g_ebx) {
        uint32_t start=top+FO_STAGE;
        g_esi=fc_file_text_stage(&output,g_ebx-(g_edi-g_ebp));
        player_sub(start+g_esi,start);
        g_edx=MEM32(top+FO_TABLE);
        g_eax=fo_word(g_edx);
        g_ecx=MEM32(top+FO_ROW);
        g_edx=fo_word(g_eax+g_ecx+PC_FD_HANDLE);
        FO_IAT(top,0x47b085,FO_WRITE,g_edx,start,g_esi,top+FO_SUBMITTED,0);
        player_test(g_eax);
        if (!g_eax) {
            FO_IAT(top,0x47b15a,PC_FILE_LAST_ERROR);
            MEM32(top+FO_ERROR)=g_eax;
            break;
        }
        g_eax=MEM32(top+FO_SUBMITTED);
        g_edx=MEM32(top+FO_TRANSFERRED)+g_eax;
        MEM32(top+FO_TRANSFERRED)=g_edx;
        if ((int32_t)g_eax<(int32_t)g_esi) break;
    }
}

static void fo_binary_write(uint32_t top) {
    g_edx=fo_word(g_eax+PC_FD_HANDLE);
    g_ecx=top+FO_SUBMITTED;
    g_ebp=MEM32(top+FO_WRITE_FRAME+8);
    FO_IAT(top,0x47b17b,FO_WRITE,g_edx,g_ebp,g_ebx,g_ecx,0);
    player_test(g_eax);
    if (g_eax) {
        g_eax=MEM32(top+FO_SUBMITTED);
        MEM32(top+FO_ERROR)=0;
        MEM32(top+FO_TRANSFERRED)=g_eax;
    } else {
        FO_IAT(top,0x47b19a,PC_FILE_LAST_ERROR);
        MEM32(top+FO_ERROR)=g_eax;
    }
}

static void fo_write_status(uint32_t top) {
    g_eax=MEM32(top+FO_TRANSFERRED);
    if (g_eax) {
        g_ecx=MEM32(top+FO_INSERTED);
        g_eax=fc_file_text_written(g_eax,g_ecx);
        return;
    }
    g_eax=MEM32(top+FO_ERROR);
    if (g_eax) {
        player_sub(g_eax,5);
        if (g_eax==5) fo_error(top,0x47b0ca,0x47b0d5,9,5);
        else {
            FO_CALL(top,0x47b0ef,FC_ENTRY(fc_guest_filemaperror),g_eax);
            fo_fail();
        }
        return;
    }
    g_ecx=MEM32(top+FO_TABLE);
    g_edx=fo_word(g_ecx);
    uint32_t flags=fo_byte(g_edx+g_esi+PC_FD_FLAGS);
    fc_frame_test8(flags,FC_FD_DEVICE);
    if (flags&FC_FD_DEVICE) {
        uint32_t ch=fo_byte(g_ebp);
        fc_frame_cmp8(ch,0x1a);
        if (ch==0x1a) return;
    }
    fo_error(top,0x47b125,0x47b130,28,0);
}

static void fo_write_exit(uint32_t top) {
    g_edi=MEM32(top);
    g_esi=MEM32(top+4);
    g_ebp=MEM32(top+8);
    g_ebx=MEM32(top+12);
    player_add(top+16,0x41c);
    fo_finish(top+FO_WRITE_FRAME);
}

void fc_guest_resume_fdwriteraw_1(void) {
    uint32_t top=g_esp;
    fo_write_status(top);
    fo_write_exit(top);
}
void fc_guest_resume_fdwriteraw_0(void) {
    g_esi=MEM32(g_esp+FO_ROW);
    fc_guest_resume_fdwriteraw_1();
}
void fc_guest_fdwriteraw(void) {
    uint32_t sp=g_esp,top=sp-FO_WRITE_FRAME;
    MEM32(top+12)=g_ebx;
    g_ebx=MEM32(sp+12);
    MEM32(top+8)=g_ebp;
    g_ebp=0;
    MEM32(top+4)=g_esi;
    MEM32(top)=g_edi;
    MEM32(top+FO_TRANSFERRED)=0;
    MEM32(top+FO_INSERTED)=0;
    if (!g_ebx) {
        g_eax=0;
        fo_write_exit(top);
        return;
    }
    g_ecx=MEM32(sp+4);
    g_edi=PC_FD_PAGES+4*fc_fd_page(g_ecx);
    g_eax=fc_fd_slot(g_ecx);
    MEM32(top+FO_TABLE)=g_edi;
    g_edx=fo_word(g_edi);
    g_esi=FC_FD_BYTES*g_eax;
    MEM32(top+FO_ROW)=g_esi;
    uint32_t flags=fo_byte(g_esi+g_edx+PC_FD_FLAGS);
    if (flags&FC_FD_APPEND) {
        fc_frame_test8(flags,FC_FD_APPEND);
        FO_CALL(top,0x47afff,FC_ENTRY(fc_guest_fileseekunlocked),g_ecx,0,2);
    }
    g_eax=fo_word(g_edi)+g_esi;
    flags=fo_byte(g_eax+PC_FD_FLAGS);
    fc_frame_test8(flags,FC_FD_TEXT);
    if (flags&FC_FD_TEXT) {
        fo_text_write(top);
        g_esi=MEM32(top+FO_ROW);
    } else {
        fo_binary_write(top);
    }
    fo_write_status(top);
    fo_write_exit(top);
}

static void fo_choose_buffer(uint32_t top) {
    player_sub(g_esi,PC_STREAM_OUT);
    if (g_esi!=PC_STREAM_OUT) player_sub(g_esi,PC_STREAM_ERR);
    if (g_esi==PC_STREAM_OUT || g_esi==PC_STREAM_ERR) {
        FO_CALL(top,0x47969e,FC_ENTRY(fc_guest_fdterminal),g_ebp);
        player_test(g_eax);
        if (g_eax) return;
    }
    FO_CALL(top,0x4796ab,FC_ENTRY(fc_guest_readbuffer),g_esi);
}

/* Entering an empty append buffer can seek even before the next flush.
   The no-descriptor sentinel has a separate status byte in the CRT. */
static void fo_append_position(uint32_t top) {
    if (g_ebp==UINT32_MAX) {
        g_eax=PC_FD_NONE;
    } else {
        g_edx=fc_fd_page(g_ebp);
        g_ecx=fo_word(PC_FD_PAGES+4*g_edx);
        g_eax=g_ecx+fc_fd_slot_bytes(g_ebp);
    }
    uint32_t flags=fo_byte(g_eax+PC_FD_FLAGS);
    if (flags&FC_FD_APPEND) {
        fc_frame_test8(flags,FC_FD_APPEND);
        FO_CALL(top,0x479718,FC_ENTRY(fc_guest_fileseek),g_ebp,0,2);
    }
}

void fc_guest_streamput(void) {
    uint32_t sp=g_esp,top=sp-16;
    MEM32(sp-4)=g_ebx; MEM32(sp-8)=g_ebp; MEM32(sp-12)=g_esi;
    g_esi=MEM32(sp+8);
    MEM32(sp-16)=g_edi;
    g_eax=fo_word(g_esi+PC_STREAM_FLAGS);
    g_ebp=fo_word(g_esi+PC_STREAM_FD);
    FcStreamAccess access=fc_file_begin_write(g_eax);
    if (access==FC_STREAM_DENIED) goto failure;
    g_ebx=0;
    if (access!=FC_STREAM_READY) {
        fo_store(g_esi+PC_STREAM_LEFT,0);
        if (access==FC_STREAM_READING) goto failure;
        g_ecx=fo_word(g_esi+PC_STREAM_BUFFER);
        g_eax&=~(uint32_t)FC_IO_READ;
        fo_store(g_esi+PC_STREAM_CURSOR,g_ecx);
        fo_store(g_esi+PC_STREAM_FLAGS,g_eax);
    }
    g_eax=fo_word(g_esi+PC_STREAM_FLAGS);
    fo_store(g_esi+PC_STREAM_LEFT,0);
    g_eax=(g_eax&~(uint32_t)FC_IO_EOF)|FC_IO_WRITE;
    fo_store(g_esi+PC_STREAM_FLAGS,g_eax);
    if (!(g_eax&FC_IO_STORAGE)) fo_choose_buffer(top);
    uint32_t flags=fo_word(g_esi+PC_STREAM_FLAGS);
    if (fo_mask(flags,FC_IO_BUFFERED)) {
        g_eax=fo_word(g_esi+PC_STREAM_BUFFER);
        g_edi=fo_word(g_esi+PC_STREAM_CURSOR)-g_eax;
        g_ecx=fo_word(g_esi+PC_STREAM_CAPACITY)-1;
        g_edx=g_eax+1;
        player_sub(g_edi,g_ebx);
        fo_store(g_esi+PC_STREAM_CURSOR,g_edx);
        fo_store(g_esi+PC_STREAM_LEFT,g_ecx);
        if ((int32_t)g_edi>0) {
            FO_CALL(top,0x4796d6,FC_ENTRY(fc_guest_fdwrite),g_ebp,g_eax,g_edi);
            g_ebx=g_eax;
        } else {
            fo_append_position(top);
        }
        /* The first byte of the new buffer changes even on a short flush. */
        g_edx=fo_word(g_esi+PC_STREAM_BUFFER);
        fo_store8(g_edx,MEM8(sp+4));
    } else {
        g_edi=1;
        g_ecx=sp+4;
        FO_CALL(top,0x479737,FC_ENTRY(fc_guest_fdwrite),g_ebp,g_ecx,1);
        g_ebx=g_eax;
    }
    if (g_ebx==g_edi) {
        g_eax=fo_mask(MEM32(sp+4),255);
        goto finish;
    }
    g_eax=fo_word(g_esi+PC_STREAM_FLAGS);
failure:
    fo_store(g_esi+PC_STREAM_FLAGS,g_eax|FC_IO_ERROR);
    fo_fail();
finish:
    g_edi=MEM32(sp-16); g_esi=MEM32(sp-12);
    g_ebp=MEM32(sp-8); g_ebx=MEM32(sp-4);
    fo_finish(sp);
}

static void fo_copy(uint32_t dst,uint32_t src,uint32_t count,unsigned width) {
    recomp_rep_movs(dst,src,count,width,1);
}
static void fo_fill_buffer(uint32_t sp,uint32_t bytes) {
    g_eax=bytes;
    g_edi=fo_word(g_ebx+PC_STREAM_CURSOR);
    g_edx=g_eax;
    g_ebp-=g_eax;
    uint32_t bulk=g_eax&~3u;
    fo_copy(g_edi,g_esi,bulk/4,4);
    fo_copy(g_edi+bulk,g_esi+bulk,g_edx&3,1);
    g_edi+=g_edx;
    g_esi=fo_word(g_ebx+PC_STREAM_LEFT)-g_eax;
    g_edx=fo_word(g_ebx+PC_STREAM_CURSOR)+g_eax;
    g_ecx=MEM32(sp+4)+g_eax;
    fo_store(g_ebx+PC_STREAM_LEFT,g_esi);
    fo_store(g_ebx+PC_STREAM_CURSOR,g_edx);
    MEM32(sp+4)=g_ecx;
    g_esi=g_ecx;
}
static void fo_completed_items(uint32_t sp,int descriptor_error) {
    /* DIV leaves flags undefined. The preview retains the preceding
       arithmetic operands for its deferred flag representation. */
    if (descriptor_error) {
        g_edx=fo_word(g_ebx+PC_STREAM_FLAGS);
        g_eax=MEM32(sp-4);
        g_edx|=FC_IO_ERROR;
        g_eax-=g_ebp;
        fo_store(g_ebx+PC_STREAM_FLAGS,g_edx);
        player_test(0);
    } else {
        g_eax=MEM32(sp-4);
        player_sub(g_eax,g_ebp);
        g_eax-=g_ebp;
    }
    uint32_t size=MEM32(sp+8);
    FcFileItems count=size?fc_file_items(g_eax,size):(FcFileItems){0};
    g_edx=count.partial;
    g_eax=count.whole;
}
static int fo_direct_output(uint32_t sp) {
    uint32_t top=sp-20;
    player_test(g_ecx);
    if (g_ecx) {
        FO_CALL(top,0x477bc9,FC_ENTRY(fc_guest_fileflush),g_ebx);
        if (g_eax) {
            fo_completed_items(sp,0);
            return 0;
        }
    }
    player_test(g_edi);
    uint32_t requested=fc_file_request(g_ebp,g_edi);
    if (g_edi) {
        g_edx=g_ebp-requested;
        player_sub(g_ebp,g_edx);
    }
    g_edi=requested;
    g_eax=fo_word(g_ebx+PC_STREAM_FD);
    FO_CALL(top,0x477bf1,FC_ENTRY(fc_guest_fdwrite),g_eax,g_esi,g_edi);
    FcFileOutput result=fc_file_output(g_edi,g_eax);
    if (result!=FC_OUTPUT_FAILED) {
        g_ebp-=g_eax;
        g_esi+=g_eax;
        MEM32(sp+4)=g_esi;
        if (result==FC_OUTPUT_FULL) return 1;
    }
    fo_completed_items(sp,1);
    return 0;
}
void fc_guest_streamwriteraw(void) {
    uint32_t sp=g_esp,top=sp-20;
    MEM32(sp-4)=g_ecx; MEM32(sp-8)=g_ebx; MEM32(sp-12)=g_ebp;
    g_ebp=MEM32(sp+12);
    MEM32(sp-16)=g_esi;
    g_ebp*=MEM32(sp+8);
    g_esi=MEM32(sp+4);
    MEM32(sp-20)=g_edi;
    MEM32(sp+4)=g_esi;
    MEM32(sp-4)=g_ebp;
    if (!g_ebp) {
        g_eax=0;
        player_test(0);
        goto finish;
    }
    /* The original overwrites the source and stream argument slots
       with the running source pointer and the current transfer unit. */
    g_ebx=MEM32(sp+16);
    MEM32(sp+16)=(fo_word(g_ebx+PC_STREAM_FLAGS)&FC_IO_STORAGE)
        ?fo_word(g_ebx+PC_STREAM_CAPACITY):FC_IO_DEFAULT;
    do {
        g_edi=MEM32(sp+16);
        g_ecx=fo_word(g_ebx+PC_STREAM_FLAGS)&FC_IO_BUFFERED;
        if (g_ecx) g_eax=fo_word(g_ebx+PC_STREAM_LEFT);
        FcFileTransfer next=fc_file_transfer(g_ebp,g_edi,g_ecx?g_eax:0);
        if (next.buffered_bytes) {
            fo_fill_buffer(sp,next.buffered_bytes);
        } else if (next.direct) {
            if (!fo_direct_output(sp)) goto finish;
        } else {
            player_sub(g_ebp,g_edi);
            g_ecx=(fo_byte(g_esi)^128u)-128u;
            FO_CALL(top,0x477c11,FC_ENTRY(fc_guest_streamput),g_ecx,g_ebx);
            if (g_eax==UINT32_MAX) {
                fo_completed_items(sp,0);
                goto finish;
            }
            g_eax=fo_word(g_ebx+PC_STREAM_CAPACITY);
            ++g_esi;
            --g_ebp;
            MEM32(sp+4)=g_esi;
            MEM32(sp+16)=(int32_t)g_eax>0?g_eax:1;
        }
    } while (g_ebp);
    player_test(g_ebp);
    g_eax=MEM32(sp+12);
finish:
    g_edi=MEM32(sp-20); g_esi=MEM32(sp-16);
    g_ebp=MEM32(sp-12); g_ebx=MEM32(sp-8);
    g_ecx=MEM32(sp-4);
    fo_finish(sp);
}
void fc_guest_streamwrite(void) {
    uint32_t sp=g_esp,top=sp-8;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+16);
    MEM32(sp-8)=g_edi;
    FO_CALL(top,0x477af7,FC_ENTRY(fc_guest_streamlock),g_esi);
    g_eax=MEM32(sp+12);
    g_ecx=MEM32(sp+8);
    g_edx=MEM32(sp+4);
    FO_CALL(top,0x477b0f,FC_ENTRY(fc_guest_streamwriteraw),g_edx,g_ecx,g_eax,g_esi);
    g_edi=g_eax;
    FO_CALL(top,0x477b1a,FC_ENTRY(fc_guest_streamunlock),g_esi);
    g_eax=g_edi;
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    fo_finish(sp);
}

enum {
    FO_SECURITY=24, FO_STATUS=19, FO_ACCESS=20, FO_FILENAME=40,
    FO_FLAGS=44, FO_SHARE=48, FO_PERMISSIONS=52
};
static void fo_open_exit(uint32_t top) {
    g_edi=MEM32(top); g_esi=MEM32(top+4);
    g_ebp=MEM32(top+8); g_ebx=MEM32(top+12);
    player_add(top+16,20);
    fo_finish(top+36);
}
static void fo_invalid_open(uint32_t top) {
    fo_error(top,0x47f134,0x47f13f,22,g_esi);
    fo_open_exit(top);
}
static void fo_abort_open(uint32_t top) {
    FO_CALL(top,0x47f0e7,FC_ENTRY(fc_guest_fdclose),g_esi);
    FO_CALL(top,0x47f0f0,FC_ENTRY(fc_guest_fdunlock),g_esi);
    fo_fail();
    fo_open_exit(top);
}

/* Read/write text files discard a trailing control-Z. The read buffer is
   the former share word, and ERROR_NEGATIVE_SEEK denotes an empty file. */
static int fo_trim_text(uint32_t top) {
    FO_CALL(top,0x47f087,FC_ENTRY(fc_guest_fileseekunlocked),g_esi,UINT32_MAX,2);
    g_ebp=g_eax;
    player_sub(g_ebp,UINT32_MAX);
    if (g_ebp==UINT32_MAX) {
        FO_CALL(top,0x47f096,FC_ENTRY(fc_guest_filedoserror));
        uint32_t error=fo_word(g_eax);
        player_sub(error,0x83);
        return error==0x83;
    }
    g_eax=top+FO_SHARE;
    MEM8(top+FO_SHARE)=0;
    FO_CALL(top,0x47f0b2,FC_ENTRY(fc_guest_readbytesunlocked),g_esi,g_eax,1);
    player_test(g_eax);
    if (!g_eax) {
        uint32_t ch=MEM8(top+FO_SHARE);
        fc_frame_cmp8(ch,0x1a);
        if (ch==0x1a) {
            FO_CALL(top,0x47f0c7,FC_ENTRY(fc_guest_fdresize),g_esi,g_ebp);
            player_sub(g_eax,UINT32_MAX);
            if (g_eax==UINT32_MAX) return 0;
        }
    }
    /* A failed read is nonzero and still reaches this rewind. */
    FO_CALL(top,0x47f0d9,FC_ENTRY(fc_guest_fileseekunlocked),g_esi,0,0);
    player_sub(g_eax,UINT32_MAX);
    return g_eax!=UINT32_MAX;
}

static void fo_publish_descriptor(uint32_t top) {
    FO_CALL(top,0x47f027,FC_ENTRY(fc_guest_fdassign),g_esi,g_edi);
    uint32_t status=MEM8(top+FO_STATUS)|FC_FD_OPEN;
    MEM8(top+FO_STATUS)=status;
    g_edi=fc_fd_slot_bytes(g_esi);
    g_eax=status;
    g_ecx=fc_fd_page(g_esi);
    g_ebx=PC_FD_PAGES+4*g_ecx;
    g_edx=fo_word(g_ebx);
    g_ecx=fc_frame_low8(g_ecx,status&(FC_FD_PIPE|FC_FD_DEVICE));
    fo_store8(g_edi+g_edx+PC_FD_FLAGS,g_eax);
    MEM8(top+FO_FILENAME)=(uint8_t)g_ecx;
    if (!(status&(FC_FD_PIPE|FC_FD_DEVICE)) && (status&FC_FD_TEXT)) {
        uint32_t flags=MEM8(top+FO_FLAGS);
        fc_frame_test8(flags,FC_OPEN_UPDATE);
        if ((flags&FC_OPEN_UPDATE) && !fo_trim_text(top)) {
            fo_abort_open(top);
            return;
        }
    }
    g_eax=fc_frame_low8(g_eax,MEM8(top+FO_FILENAME));
    fo_test8(g_eax);
    if (!(g_eax&255)) {
        uint32_t flags=MEM8(top+FO_FLAGS);
        fc_frame_test8(flags,FC_OPEN_APPEND);
        if (flags&FC_OPEN_APPEND) {
            g_ecx=fo_word(g_ebx);
            g_eax=g_edi+g_ecx+PC_FD_FLAGS;
            g_ecx=fc_frame_low8(g_ecx,fo_byte(g_eax)|FC_FD_APPEND);
            fo_test8(g_ecx);
            fo_store8(g_eax,g_ecx);
        }
    }
    FO_CALL(top,0x47f122,FC_ENTRY(fc_guest_fdunlock),g_esi);
    g_eax=g_esi;
    fo_open_exit(top);
}

static void fo_receive_device(uint32_t top) {
    MEM8(top+FO_STATUS)=(uint8_t)g_eax;
    fo_publish_descriptor(top);
}
static void fo_create_failed(uint32_t top) {
    FO_IAT(top,0x47efe6,PC_FILE_LAST_ERROR);
    FO_CALL(top,0x47efed,FC_ENTRY(fc_guest_filemaperror),g_eax);
    FO_CALL(top,0x47eff6,FC_ENTRY(fc_guest_fdunlock),g_esi);
    fo_fail();
    fo_open_exit(top);
}
static void fo_create_file(uint32_t top) {
    FO_CALL(top,0x47ef87,FC_ENTRY(fc_guest_fdreserve));
    g_esi=g_eax;
    player_sub(g_esi,UINT32_MAX);
    if (g_esi==UINT32_MAX) {
        fo_error(top,0x47ef93,0x47ef9e,24,0);
        fo_open_exit(top);
        return;
    }
    g_edx=MEM32(top+FO_ACCESS);
    g_eax=MEM32(top+FO_FILENAME);
    g_ecx=top+FO_SECURITY;
    FO_IAT(top,0x47efc7,FO_CREATE,g_eax,g_edx,g_ebx,g_ecx,g_ebp,g_edi,0);
    g_edi=g_eax;
    player_sub(g_edi,UINT32_MAX);
    if (g_edi==UINT32_MAX) {
        fo_create_failed(top);
        return;
    }
    FO_IAT(top,0x47efd5,PC_FILE_GET_TYPE,g_edi);
    player_test(g_eax);
    if (!g_eax) {
        FO_IAT(top,0x47efe0,FO_CLOSE,g_edi);
        fo_create_failed(top);
        return;
    }
    uint32_t device=fc_fd_kind(g_eax);
    if (device) {
        g_eax=fc_frame_low8(g_eax,MEM8(top+FO_STATUS)|device);
        fo_test8(g_eax);
        fo_receive_device(top);
    } else {
        player_sub(g_eax,3);
        fo_publish_descriptor(top);
    }
}

static void fo_open_attributes(uint32_t top) {
    uint32_t permissions=0;
    g_edi=FC_ATTR_NORMAL;
    if (g_ecx&FC_OPEN_CREATE) {
        g_esi=~fo_word(FO_UMASK);
        g_eax=MEM32(top+FO_PERMISSIONS)&g_esi;
        permissions=g_eax;
    }
    if (g_ecx&FC_OPEN_DELETE) {
        g_eax=MEM32(top+FO_ACCESS)|FC_FILE_DELETE_ACCESS;
        MEM32(top+FO_ACCESS)=g_eax;
    }
    g_edi=fc_file_attributes(g_ecx,permissions);
    if (g_ecx&(FC_OPEN_SEQUENTIAL|FC_OPEN_RANDOM)) player_test(g_edi);
    else fc_frame_test8(g_ecx,FC_OPEN_RANDOM);
    fo_create_file(top);
}

static void fo_disposition(uint32_t top) {
    g_eax=g_ecx&FC_OPEN_DISPOSITION;
    g_ebp=fc_file_disposition(g_eax);
    fo_open_attributes(top);
}
static void fo_share_kind(uint32_t top,uint32_t sharing) {
    g_ebx=sharing;
    fo_disposition(top);
}

void fc_guest_fdopen(void) {
    uint32_t sp=g_esp,top=sp-36;
    g_ecx=MEM32(sp+8);
    MEM32(top+12)=g_ebx; MEM32(top+8)=g_ebp;
    MEM32(top+4)=g_esi; MEM32(top)=g_edi;
    g_edx=fc_frame_low8(g_edx,0x80);
    g_esi=0;
    MEM32(top+FO_SECURITY)=12;
    MEM32(top+FO_SECURITY+4)=0;
    MEM32(top+FO_SECURITY+8)=!(g_ecx&FC_OPEN_PRIVATE);
    uint32_t default_mode=g_ecx&FC_OPEN_ENCODING ? 0 : fo_word(FO_MODE);
    MEM8(top+FO_STATUS)=fc_file_initial_flags(g_ecx,default_mode);
    uint32_t access=fc_file_access(g_ecx);
    if (!access) {
        g_eax=1;
        player_flags(FK_DEC,2,1,0);
        fo_invalid_open(top);
        return;
    }
    MEM32(top+FO_ACCESS)=access;
    uint32_t deny=MEM32(top+FO_SHARE);
    g_eax=deny-16;
    if (g_eax>48) {
        player_sub(g_eax,48);
        fo_invalid_open(top);
        return;
    }
    g_ebx=fc_file_share(deny);
    player_test(0);
    if (g_ebx==FC_SHARE_INVALID) fo_invalid_open(top);
    else fo_disposition(top);
}
void fc_guest_resume_fdopen_0(void) { fo_share_kind(g_esp,0); }
void fc_guest_resume_fdopen_1(void) { fo_share_kind(g_esp,1); }
void fc_guest_resume_fdopen_2(void) { fo_share_kind(g_esp,2); }
void fc_guest_resume_fdopen_3(void) { fo_share_kind(g_esp,3); }
void fc_guest_resume_fdopen_4(void) { fo_disposition(g_esp); }
void fc_guest_resume_fdopen_5(void) { fo_open_attributes(g_esp); }
void fc_guest_resume_fdopen_6(void) { fo_create_file(g_esp); }
void fc_guest_resume_fdopen_7(void) { fo_receive_device(g_esp); }
void fc_guest_resume_fdopen_8(void) { fo_abort_open(g_esp); }
void fc_guest_resume_fdopen_9(void) { fo_invalid_open(g_esp); }

static void fo_mode_exit(uint32_t top) {
    g_edi=MEM32(top); g_esi=MEM32(top+4);
    g_ebp=MEM32(top+8); g_ebx=MEM32(top+12);
    fo_finish(top+16);
}

static void fo_apply_mode(uint32_t top) {
    g_ecx=MEM32(top+28);
    g_edx=MEM32(top+20);
    FO_CALL(top,0x47a9d1,FC_ENTRY(fc_guest_fdopen),g_edx,g_eax,g_ecx,0x1a4);
    g_ecx=g_eax;
    if ((int32_t)g_ecx<0) {
        g_eax=0;
        player_test(0);
    } else {
        g_eax=fo_word(PC_STREAM_ATTEMPTS);
        player_flags(FK_INC,g_eax,1,0);
        ++g_eax;
        fo_store(PC_STREAM_ATTEMPTS,g_eax);
        g_eax=MEM32(top+32);
        fo_store(g_eax+PC_STREAM_FLAGS,g_edi);
        fo_store(g_eax+PC_STREAM_LEFT,0);
        fo_store(g_eax+PC_STREAM_CURSOR,0);
        fo_store(g_eax+PC_STREAM_BUFFER,0);
        fo_store(g_eax+PC_STREAM_AUX,0);
        fo_store(g_eax+PC_STREAM_FD,g_ecx);
    }
    fo_mode_exit(top);
}

static int fo_fetch_mode(uint32_t top) {
    g_ecx=MEM32(top+24)+1;
    MEM32(top+24)=g_ecx;
    g_ecx=fc_frame_low8(g_ecx,fo_byte(g_ecx));
    fo_test8(g_ecx);
    return (g_ecx&255)!=0;
}
/* The five mode words are live across every parser continuation. */
static void fo_publish_mode(FcFileMode mode) {
    g_eax=mode.open;
    g_edi=mode.stream;
    g_edx=mode.commit_seen;
    g_ebp=mode.hint_seen;
    g_esi=mode.scanning;
}

static void fo_accept_suffix(FcFileOption option) {
    FcFileMode mode={g_eax,g_edi,g_edx,g_ebp,g_esi};
    fc_file_option(&mode,option);
    fo_publish_mode(mode);
}

/* A duplicate or unknown suffix stops scanning after one final byte fetch.
   The first continuation can also resume with a pending byte in CL. */
static void fo_scan_mode(uint32_t top,int pending) {
    while (pending || fo_fetch_mode(top)) {
        pending=0;
        player_test(g_esi);
        if (!g_esi) break;
        unsigned ch=(uint8_t)g_ecx;
        g_ecx=(ch^128u)-128u-'+';
        if (g_ecx>'t'-'+') {
            fo_accept_suffix(FC_MODE_STOP);
            continue;
        }
        FcFileSuffix suffix=fc_file_suffix(ch);
        g_ebx=suffix.slot;
        player_test(0);
        fo_accept_suffix(suffix.option);
    }
    fo_apply_mode(top);
}

static void fo_resume_suffix(FcFileOption option) {
    fo_accept_suffix(option);
    fo_scan_mode(g_esp,0);
}

void fc_guest_streammode(void) {
    uint32_t sp=g_esp,top=sp-16;
    g_ecx=MEM32(sp+8);
    MEM32(top+12)=g_ebx; MEM32(top+8)=g_ebp; MEM32(top+4)=g_esi;
    uint32_t base=fo_byte(g_ecx);
    g_edx=g_ebp=0;
    MEM32(top)=g_edi;
    FcFileMode mode=fc_file_mode(base,fo_word(FO_COMMIT));
    if (!mode.scanning) {
        g_eax=0;
        player_test(0);
        fo_mode_exit(top);
        return;
    }
    fo_publish_mode(mode);
    fo_scan_mode(top,0);
}
void fc_guest_resume_streammode_0(void) { fo_scan_mode(g_esp,1); }
void fc_guest_resume_streammode_1(void) { fo_resume_suffix(FC_MODE_UPDATE); }
void fc_guest_resume_streammode_2(void) { fo_resume_suffix(FC_MODE_BINARY); }
void fc_guest_resume_streammode_3(void) { fo_resume_suffix(FC_MODE_TEXT); }
void fc_guest_resume_streammode_4(void) { fo_resume_suffix(FC_MODE_COMMIT); }
void fc_guest_resume_streammode_5(void) { fo_resume_suffix(FC_MODE_NO_COMMIT); }
void fc_guest_resume_streammode_6(void) { fo_resume_suffix(FC_MODE_SEQUENTIAL); }
void fc_guest_resume_streammode_7(void) { fo_resume_suffix(FC_MODE_RANDOM); }
void fc_guest_resume_streammode_8(void) { fo_resume_suffix(FC_MODE_SHORT_LIVED); }
void fc_guest_resume_streammode_9(void) { fo_resume_suffix(FC_MODE_DELETE); }
void fc_guest_resume_streammode_10(void) { fo_resume_suffix(FC_MODE_STOP); }
void fc_guest_resume_streammode_11(void) { fo_resume_suffix(FC_MODE_SKIP); }
void fc_guest_resume_streammode_12(void) { fo_apply_mode(g_esp); }

void fc_guest_streamshare(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    FO_CALL(sp-4,0x4777a1,FC_ENTRY(fc_guest_streamreserve));
    g_esi=g_eax;
    player_test(g_esi);
    if (g_esi) {
        g_eax=MEM32(sp+12);
        g_ecx=MEM32(sp+8);
        g_edx=MEM32(sp+4);
        MEM32(sp-8)=g_edi;
        FO_CALL(sp-8,0x4777bf,FC_ENTRY(fc_guest_streammode),g_edx,g_ecx,g_eax,g_esi);
        g_edi=g_eax;
        FO_CALL(sp-8,0x4777ca,FC_ENTRY(fc_guest_streamunlock),g_esi);
        g_eax=g_edi;
        g_edi=MEM32(sp-8);
    }
    g_esi=MEM32(sp-4);
    fo_finish(sp);
}
void fc_guest_streamopen(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+8);
    g_ecx=MEM32(sp+4);
    FO_CALL(sp,0x4777ec,FC_ENTRY(fc_guest_streamshare),g_ecx,g_eax,0x40);
    fo_finish(sp);
}

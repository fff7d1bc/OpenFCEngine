#ifndef FC_REWRITE_FILESVC_FRAME_H
#define FC_REWRITE_FILESVC_FRAME_H
#include "rewrite_file_layout.h"
#include "rewrite_filesvc.h"
#include "core/abi/rewrite_transfer.h"

enum {
    FILE_ERROR_MAP=0x495750, FILE_ERROR_END=PC_FD_NONE,
    FILE_POINTER_IAT=0x514550, FILE_READ_IAT=0x514560
};

static inline uint32_t file_read_operand(uint32_t p,unsigned width) {
    uint32_t v=width==4?MEM32(p):MEM8(p);
    return v;
}
static inline uint32_t file_word(uint32_t p) { return file_read_operand(p,4); }
static inline uint32_t file_byte(uint32_t p) { return file_read_operand(p,1); }
static inline void file_put(uint32_t p,uint32_t v,unsigned width) {
    if (width==4) MEM32(p)=v;
    else MEM8(p)=v=(uint8_t)v;
}
static inline void file_store(uint32_t p,uint32_t v) { file_put(p,v,4); }
static inline void file_store8(uint32_t p,uint32_t v) { file_put(p,v,1); }
static inline uint32_t file_page_addr(uint32_t fd) {
    return PC_FD_PAGES+4*fc_fd_page(fd);
}
static inline void file_end(uint32_t sp) { g_esp=sp+4; }
static inline void file_fail(void) { g_eax=UINT32_MAX; player_test(g_eax); }

static inline void file_child(uint32_t site,unsigned after) {
    (void)site;
    (void)after;
}

/* The callee sees the ordinary guest stack. Its argument writes remain
   observable until the next real push reuses the same space. */
static inline void file_dispatch(uint32_t slot,void (*child)(void)) {
    uint32_t parent=g_cur_func;
    MEM32(slot)=RECOMP_RETADDR;
    g_esp=slot;
    child();
    g_cur_func=parent;
}
static inline void file_call(uint32_t top,uint32_t site,void (*child)(void),unsigned count) {
    g_esp=top-count*4;
    file_child(site,0);
    file_dispatch(g_esp-4,child);
    file_child(site,1);
    if (count) {
        player_add(g_esp,4*count);
        g_esp+=4*count;
    }
}
#define FILE_CALL(top,site,child,...) do { \
    const uint32_t fc_args[]={__VA_ARGS__}; \
    const uint32_t fc_top=(top); \
    const unsigned fc_n=sizeof fc_args/sizeof fc_args[0]; \
    for (unsigned fc_i=fc_n;fc_i;--fc_i) MEM32(fc_top-(fc_n-fc_i+1)*4)=fc_args[fc_i-1]; \
    file_call(fc_top,site,child,fc_n); \
} while(0)

/* Imported services pop their own arguments. Preserve the live import
   table lookup even in fixtures, which accept only their synthetic stubs. */
static inline void file_service(uint32_t args,uint32_t site,uint32_t iat) {
    g_esp=args;
    file_child(site,0);
    uint32_t target=file_word(iat);
    RECOMP_ICALL_TRACE(target);
    recomp_func_t child=RECOMP_RESOLVE_SITE(target);
    if (child) file_dispatch(args-4,child);
    else g_eax=0;
    file_child(site,1);
}

static inline void file_bad_fd(uint32_t top,uint32_t errno_site,uint32_t dos_site) {
    file_call(top,errno_site,FC_ENTRY(fc_guest_fileerrno),0);
    file_store(g_eax,FC_EBADF);
    file_call(top,dos_site,FC_ENTRY(fc_guest_filedoserror),0);
    file_store(g_eax,0);
    file_fail();
}

/* The three descriptor-lock wrappers have the same validity query, but
   different lock sites and a fourth argument for the wide seek. */
typedef struct {
    uint32_t lock,action,unlock,bad_errno,bad_dos;
    void (*child)(void);
} FileFdAction;

static inline void file_locked_fd(FileFdAction op,int wide) {
    uint32_t sp=g_esp,top=sp-(wide?12:8);
    g_eax=file_word(PC_FD_LIMIT);
    if (wide) MEM32(sp-4)=g_ebx;
    MEM32(top+4)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(top)=g_edi;
    player_sub(g_esi,g_eax);
    int open=0;
    if (g_esi<g_eax) {
        g_ecx=fc_fd_page(g_esi);
        g_edx=fc_fd_slot_words(g_esi);
        g_eax=file_word(PC_FD_PAGES+4*g_ecx);
        uint32_t status=file_byte(g_eax+4*g_edx+PC_FD_FLAGS);
        fc_frame_test8(status,FC_FD_OPEN);
        open=status&FC_FD_OPEN;
    }
    if (open) {
        FILE_CALL(top,op.lock,FC_ENTRY(fc_guest_fdlock),g_esi);
        g_ecx=MEM32(sp+(wide?16:12));
        g_edx=MEM32(sp+(wide?12:8));
        if (wide) {
            g_eax=MEM32(sp+8);
            FILE_CALL(top,op.action,op.child,g_esi,g_eax,g_edx,g_ecx);
            g_ebx=g_edx;
        } else {
            FILE_CALL(top,op.action,op.child,g_esi,g_edx,g_ecx);
        }
        g_edi=g_eax;
        FILE_CALL(top,op.unlock,FC_ENTRY(fc_guest_fdunlock),g_esi);
        g_eax=g_edi;
        if (wide) g_edx=g_ebx;
    } else {
        file_bad_fd(top,op.bad_errno,op.bad_dos);
        if (wide) g_edx=UINT32_MAX;
    }
    g_edi=MEM32(top);
    g_esi=MEM32(top+4);
    if (wide) g_ebx=MEM32(sp-4);
    file_end(sp);
}

/* Stream mutexes are separate from locks on the numeric descriptor.
   Tell64 keeps both result words alive across the final unlock. */
enum FileOperation { FILE_TELL, FILE_TELL64, FILE_MOVE, FILE_MOVE64, FILE_READ_ITEMS };
typedef struct {
    uint32_t lock,action,unlock;
    void (*child)(void);
} FileStreamAction;
static inline void file_locked_stream(FileStreamAction op,enum FileOperation kind) {
    uint32_t sp=g_esp,top=sp-(kind==FILE_TELL64?12:8);
    if (kind==FILE_TELL64) MEM32(sp-4)=g_ebx;
    MEM32(top+4)=g_esi;
    g_esi=MEM32(sp+(kind==FILE_READ_ITEMS?16:4));
    MEM32(top)=g_edi;
    FILE_CALL(top,op.lock,FC_ENTRY(fc_guest_streamlock),g_esi);
    switch (kind) {
    case FILE_TELL:
    case FILE_TELL64:
        FILE_CALL(top,op.action,op.child,g_esi);
        if (kind==FILE_TELL64) g_ebx=g_edx;
        break;
    case FILE_MOVE:
        g_eax=MEM32(sp+12);
        g_ecx=MEM32(sp+8);
        FILE_CALL(top,op.action,op.child,g_esi,g_ecx,g_eax);
        break;
    case FILE_MOVE64:
        g_eax=MEM32(sp+16);
        g_ecx=MEM32(sp+12);
        g_edx=MEM32(sp+8);
        FILE_CALL(top,op.action,op.child,g_esi,g_edx,g_ecx,g_eax);
        break;
    case FILE_READ_ITEMS:
        g_eax=MEM32(sp+12);
        g_ecx=MEM32(sp+8);
        g_edx=MEM32(sp+4);
        FILE_CALL(top,op.action,op.child,g_edx,g_ecx,g_eax,g_esi);
        break;
    }
    g_edi=g_eax;
    FILE_CALL(top,op.unlock,FC_ENTRY(fc_guest_streamunlock),g_esi);
    g_eax=g_edi;
    g_edi=MEM32(top);
    g_esi=MEM32(top+4);
    if (kind==FILE_TELL64) {
        g_edx=g_ebx;
        g_ebx=MEM32(sp-4);
    }
    file_end(sp);
}
#endif

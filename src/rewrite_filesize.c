/* In-place PC descriptor resize, including the shared stack probe.
   All service calls go through the existing guest import resolver. */
#include "rewrite_filesize_frame.h"

void fc_guest_stackprobe(void) {
    uint32_t count=g_eax,cursor=g_esp+4;
    g_esp-=4;
    FC_FILESIZE_STACK32(g_esp)=g_ecx;
    while (count>=FSZ_PAGE) {
        cursor-=FSZ_PAGE;
        count-=FSZ_PAGE;
        (void)fsz_touch(cursor);
    }
    cursor-=count;
    uint32_t saved=g_esp;
    player_flags(FK_TEST,fsz_touch(cursor),saved,0);
    g_esp=cursor;
    g_ecx=fsz_touch(saved);
    g_eax=fsz_touch(saved+4);

    /* A PUSH followed by RET exposes the old return as EAX and leaves
       a copy below the new ESP. Only a non-sentinel needs a dispatch. */
    FC_FILESIZE_STACK32(cursor-4)=g_eax;
    uint32_t resume=FC_FILESIZE_STACK32(cursor-4);
    if (resume!=RECOMP_RETADDR) {
        RECOMP_ICALL_TRACE(resume);
        recomp_func_t target=RECOMP_RESOLVE_SITE(resume);
        if (target) target();
        else if (!(recomp_eh_jump_hook && recomp_eh_jump_hook(resume)))
            recomp_itail_miss(resume);
    }
}

/* Input is an existing descriptor. The original does not test its open
   bit or range before computing the address of the status byte. */
void fc_guest_fdsetmode(void) {
    uint32_t sp=g_esp,fd=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+8);
    g_ecx=fc_fd_page(fd);
    uint32_t page=fsz_word(0x512ec0+4*g_ecx);
    g_edx=page+4*fc_fd_slot_words(fd)+4;
    g_ecx=fc_file_byte(g_ecx,fsz_byte(g_edx));
    g_eax=g_ecx&FC_FD_TEXT;
    if (g_esi==FSZ_BINARY || g_esi==FSZ_TEXT) {
        g_eax=fsz_previous_mode(g_ecx);
        g_ecx=fsz_changed_flags(g_ecx,g_esi);
        fsz_store8(g_edx,g_ecx);
        player_add(g_eax-FSZ_BINARY,FSZ_BINARY);
    } else {
        player_sub(g_esi,FSZ_TEXT);
        FSZ_CALL(sp-4,0x4832b4,FC_ENTRY(fc_guest_fileerrno));
        fsz_store(g_eax,FC_EINVAL);
        g_eax=UINT32_MAX;
        player_test(g_eax);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

enum {
    FSZ_START_POSITION=16, FSZ_BUFFER=20,
    FSZ_SET_END=0x5144ec, FSZ_LAST_ERROR=0x5145f0
};

static void fsz_extend(uint32_t top) {
    /* The binary-mode argument was already pushed during the clear.
       The zeroed page ends just below the resize caller's return word. */
    g_ecx=FSZ_PAGE/4;
    g_eax=0;
    player_test(0);
    g_edi=top+FSZ_BUFFER;
    g_esp=top-4;
    MEM32(g_esp)=FSZ_BINARY;
    MEMSET32((void *)ADDR(g_edi),0,g_ecx);
    FC_FILESIZE_CLEAR(g_edi,g_ecx);
    g_edi+=FSZ_PAGE;
    g_ecx=0;
    g_esp=top-8;
    MEM32(g_esp)=g_ebx;
    fsz_cdecl(0x4807ad,FC_ENTRY(fc_guest_fdsetmode),8);
    g_edi=g_eax;

    /* Count actual bytes written. The real raw writer converts a
       zero-byte write of this zero-filled buffer to a disk-full error. */
    do {
        player_sub(g_esi,FSZ_PAGE);
        uint32_t count=fsz_chunk(g_esi);
        g_eax=top+FSZ_BUFFER;
        FSZ_CALL(top,0x4807cd,FC_ENTRY(fc_guest_fdwriteraw),g_ebx,g_eax,count);
        player_sub(g_eax,UINT32_MAX);
        if (g_eax==UINT32_MAX) {
            FSZ_CALL(top,0x4807e2,FC_ENTRY(fc_guest_filedoserror));
            uint32_t error=fsz_word(g_eax);
            player_sub(error,5);
            if (error==5) {
                FSZ_CALL(top,0x4807ec,FC_ENTRY(fc_guest_fileerrno));
                fsz_store(g_eax,FC_EACCES);
            }
            g_ebp=UINT32_MAX;
            player_test(g_ebp);
            break;
        }
        g_esi-=g_eax;
        player_test(g_esi);
    } while (fsz_change(g_esi)==FSZ_EXTEND);
    FSZ_CALL(top,0x4807fc,FC_ENTRY(fc_guest_fdsetmode),g_ebx,g_edi);
    g_edi=MEM32(top+FSZ_START_POSITION);
}

static void fsz_shorten(uint32_t top) {
    /* The recorded PC code ignores the seek result and calls
       SetEndOfFile at whatever file position the handle now owns. */
    FSZ_CALL(top,0x480827,FC_ENTRY(fc_guest_fileseekunlocked),g_ebx,g_ecx,0);
    FSZ_CALL(top,0x480830,FC_ENTRY(fc_guest_filehandle),g_ebx);
    g_esp=top-4;
    MEM32(g_esp)=g_eax;
    fsz_service(0x480839,FSZ_SET_END);
    g_ebp=g_eax?0:UINT32_MAX;
    player_sub(g_ebp,UINT32_MAX);
    if (g_ebp==UINT32_MAX) {
        FSZ_CALL(top,0x48084d,FC_ENTRY(fc_guest_fileerrno));
        fsz_store(g_eax,FC_EACCES);
        fsz_service(0x480858,FSZ_LAST_ERROR);
        g_esi=g_eax;
        FSZ_CALL(top,0x480860,FC_ENTRY(fc_guest_filedoserror));
        fsz_store(g_eax,g_esi);
    }
}

void fc_guest_fdresize(void) {
    uint32_t sp=g_esp;
    g_eax=FSZ_LOCAL;
    fsz_cdecl(0x480745,FC_ENTRY(fc_guest_stackprobe),0);
    uint32_t top=g_esp-16;
    MEM32(top+12)=g_ebx;
    g_ebx=MEM32(sp+4);
    MEM32(top+8)=g_ebp;
    MEM32(top+4)=g_esi;
    MEM32(top)=g_edi;
    g_ebp=0;
    player_test(0);
    FSZ_CALL(top,0x48075b,FC_ENTRY(fc_guest_fileseekunlocked),g_ebx,0,1);
    g_edi=g_eax;
    player_sub(g_edi,UINT32_MAX);
    MEM32(top+FSZ_START_POSITION)=g_edi;
    if (g_edi==UINT32_MAX) goto done;
    FSZ_CALL(top,0x480776,FC_ENTRY(fc_guest_fileseekunlocked),g_ebx,0,2);
    if (g_eax==UINT32_MAX) goto done;
    g_ecx=MEM32(sp+8);
    g_esi=g_ecx-g_eax;
    player_test(g_esi);
    uint32_t restore=0x48086b;
    switch (fsz_change(g_esi)) {
    case FSZ_EXTEND:
        fsz_extend(top);
        restore=0x48080c;
        break;
    case FSZ_TRUNCATE:
        fsz_shorten(top);
        break;
    case FSZ_NO_CHANGE:
        break;
    }
    /* Restore even after an error. The status survives a failed restore. */
    FSZ_CALL(top,restore,FC_ENTRY(fc_guest_fileseekunlocked),g_ebx,g_edi,0);
    g_eax=g_ebp;
done:
    g_edi=MEM32(top);
    g_esi=MEM32(top+4);
    g_ebp=MEM32(top+8);
    g_ebx=MEM32(top+12);
    player_add(top+16,FSZ_LOCAL);
    g_esp=sp+4;
}

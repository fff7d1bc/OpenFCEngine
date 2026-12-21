#ifndef FC_NATIVE_INITIAL_RUNTIME_H
#define FC_NATIVE_INITIAL_RUNTIME_H

#include <stdint.h>
#include <string.h>

/* Initial state for the 32-bit file, process and language services.
   The caller supplies a fresh, zero-filled little-endian image and the
   FC_ENTRY_* identities from the player dispatch registry. None of the
   stored addresses are host pointers. */
static inline unsigned char *fc_rt_at(unsigned char *image, unsigned address) {
    return image + (address - 0x400000u);
}
static inline void fc_rt_word(unsigned char *image, unsigned address, uint32_t value) {
    memcpy(fc_rt_at(image,address),&value,sizeof value);
}
static inline void fc_rt_text(unsigned char *image, unsigned address, const char *text) {
    memcpy(fc_rt_at(image,address),text,strlen(text)+1);
}

static inline void fc_rt_process(unsigned char *image) {
    /* Constructor and shutdown cursors scan half-open ranges, including
       empty slots. The high byte of the final identity is already zero. */
    fc_rt_word(image,0x48600c,FC_ENTRY_exitarray);
    fc_rt_word(image,0x486010,FC_ENTRY_streamtable);
    uint32_t shutdown=FC_ENTRY_streamshutdown;
    memcpy(fc_rt_at(image,0x48601c),&shutdown,3);

    enum { mask_exceptions=0x3f, extended_precision=3u<<8, round_down=1u<<10,
           affine_infinity=1u<<12, gui_application=2 };
    fc_rt_word(image,0x4953d8,FC_ENTRY_mathstartup);
    fc_rt_word(image,0x4953dc,FC_ENTRY_installend);
    fc_rt_word(image,0x4953e0,FC_ENTRY_installend);
    fc_rt_word(image,0x4953e4,mask_exceptions|extended_precision|round_down|affine_infinity);
    fc_rt_word(image,0x495400,FC_ENTRY_quickexit);
    fc_rt_word(image,0x495404,gui_application);
    for (unsigned i=0;i<6;i++)
        fc_rt_word(image,0x497908+4*i,FC_ENTRY_formatfailure);
}

static inline void fc_rt_streams(unsigned char *image) {
    enum { first_stream=0x495408, stream_bytes=32, input_buffer=0x512fe0,
           read_mode=1, write_mode=2, user_buffer=0x100, buffer_bytes=4096 };
    fc_rt_word(image,first_stream,input_buffer);
    fc_rt_word(image,first_stream+8,input_buffer);
    fc_rt_word(image,first_stream+12,read_mode|user_buffer);
    fc_rt_word(image,first_stream+24,buffer_bytes);
    for (unsigned fd=1;fd<=2;fd++) {
        unsigned stream=first_stream+stream_bytes*fd;
        fc_rt_word(image,stream+12,write_mode);
        *fc_rt_at(image,stream+16)=(unsigned char)fd;
    }
    fc_rt_word(image,0x495688,0x4847e4); /* null string for the formatter */

    /* Static lock storage precedes any lazily allocated critical sections.
       Each pointer fits in the three initialized bytes at the last slot. */
    enum { locks=0x495690, critical_sections=0x4cd6b0, section_size=24 };
    static const unsigned slots[]={1,17,9,13};
    for (unsigned i=0;i<sizeof slots/sizeof slots[0];i++) {
        uint32_t section=critical_sections+i*section_size;
        memcpy(fc_rt_at(image,locks+4*slots[i]),&section,3);
    }
    enum { invalid_fd=0x4958b8, empty_lookahead=10 };
    fc_rt_word(image,invalid_fd,UINT32_MAX);
    *fc_rt_at(image,invalid_fd+5)=empty_lookahead;
}

/* The guest file service stores Win32 status alongside a separate errno.
   Use the Windows and guest CRT definitions even when building host tests
   on a platform with different names or numeric assignments. */
enum FcRtWinStatus {
    FC_WIN_INVALID_FUNCTION=1, FC_WIN_FILE_NOT_FOUND=2, FC_WIN_PATH_NOT_FOUND=3,
    FC_WIN_TOO_MANY_OPEN_FILES=4, FC_WIN_ACCESS_DENIED=5, FC_WIN_INVALID_HANDLE=6,
    FC_WIN_ARENA_TRASHED=7, FC_WIN_NOT_ENOUGH_MEMORY=8, FC_WIN_INVALID_BLOCK=9,
    FC_WIN_BAD_ENVIRONMENT=10, FC_WIN_BAD_FORMAT=11, FC_WIN_INVALID_ACCESS=12,
    FC_WIN_INVALID_DATA=13, FC_WIN_INVALID_DRIVE=15, FC_WIN_CURRENT_DIRECTORY=16,
    FC_WIN_NOT_SAME_DEVICE=17, FC_WIN_NO_MORE_FILES=18, FC_WIN_LOCK_VIOLATION=33,
    FC_WIN_BAD_NETPATH=53, FC_WIN_NETWORK_ACCESS_DENIED=65, FC_WIN_BAD_NET_NAME=67,
    FC_WIN_FILE_EXISTS=80, FC_WIN_CANNOT_MAKE=82, FC_WIN_FAIL_I24=83,
    FC_WIN_INVALID_PARAMETER=87, FC_WIN_NO_PROC_SLOTS=89, FC_WIN_DRIVE_LOCKED=108,
    FC_WIN_BROKEN_PIPE=109, FC_WIN_DISK_FULL=112, FC_WIN_INVALID_TARGET_HANDLE=114,
    FC_WIN_WAIT_NO_CHILDREN=128, FC_WIN_CHILD_NOT_COMPLETE=129,
    FC_WIN_DIRECT_ACCESS_HANDLE=130, FC_WIN_NEGATIVE_SEEK=131,
    FC_WIN_SEEK_ON_DEVICE=132, FC_WIN_DIR_NOT_EMPTY=145, FC_WIN_NOT_LOCKED=158,
    FC_WIN_BAD_PATHNAME=161, FC_WIN_MAX_THRDS_REACHED=164, FC_WIN_LOCK_FAILED=167,
    FC_WIN_ALREADY_EXISTS=183, FC_WIN_FILENAME_EXCED_RANGE=206,
    FC_WIN_NESTING_NOT_ALLOWED=215, FC_WIN_NOT_ENOUGH_QUOTA=1816
};
enum FcRtFileError {
    FC_RT_ENOENT=2, FC_RT_E2BIG=7, FC_RT_ENOEXEC=8, FC_RT_EBADF=9, FC_RT_ECHILD=10,
    FC_RT_EAGAIN=11, FC_RT_ENOMEM=12, FC_RT_EACCES=13, FC_RT_EEXIST=17,
    FC_RT_EXDEV=18, FC_RT_EINVAL=22, FC_RT_EMFILE=24, FC_RT_ENOSPC=28,
    FC_RT_EPIPE=32, FC_RT_ENOTEMPTY=41
};

/* Only the explicitly listed statuses enter this function. The file
   service applies its error-range rules when it misses the whole list. */
static inline enum FcRtFileError fc_rt_file_error(enum FcRtWinStatus status) {
    switch (status) {
    case FC_WIN_FILE_NOT_FOUND: case FC_WIN_PATH_NOT_FOUND:
    case FC_WIN_INVALID_DRIVE: case FC_WIN_NO_MORE_FILES:
    case FC_WIN_BAD_NETPATH: case FC_WIN_BAD_NET_NAME:
    case FC_WIN_BAD_PATHNAME: case FC_WIN_FILENAME_EXCED_RANGE:
        return FC_RT_ENOENT;
    case FC_WIN_ACCESS_DENIED: case FC_WIN_CURRENT_DIRECTORY:
    case FC_WIN_LOCK_VIOLATION: case FC_WIN_NETWORK_ACCESS_DENIED:
    case FC_WIN_CANNOT_MAKE: case FC_WIN_FAIL_I24: case FC_WIN_DRIVE_LOCKED:
    case FC_WIN_SEEK_ON_DEVICE: case FC_WIN_NOT_LOCKED: case FC_WIN_LOCK_FAILED:
        return FC_RT_EACCES;
    case FC_WIN_ARENA_TRASHED: case FC_WIN_NOT_ENOUGH_MEMORY:
    case FC_WIN_INVALID_BLOCK: case FC_WIN_NOT_ENOUGH_QUOTA:
        return FC_RT_ENOMEM;
    case FC_WIN_INVALID_HANDLE: case FC_WIN_INVALID_TARGET_HANDLE:
    case FC_WIN_DIRECT_ACCESS_HANDLE:
        return FC_RT_EBADF;
    case FC_WIN_NO_PROC_SLOTS: case FC_WIN_MAX_THRDS_REACHED:
    case FC_WIN_NESTING_NOT_ALLOWED:
        return FC_RT_EAGAIN;
    case FC_WIN_WAIT_NO_CHILDREN: case FC_WIN_CHILD_NOT_COMPLETE:
        return FC_RT_ECHILD;
    case FC_WIN_FILE_EXISTS: case FC_WIN_ALREADY_EXISTS: return FC_RT_EEXIST;
    case FC_WIN_TOO_MANY_OPEN_FILES: return FC_RT_EMFILE;
    case FC_WIN_BAD_ENVIRONMENT: return FC_RT_E2BIG;
    case FC_WIN_BAD_FORMAT: return FC_RT_ENOEXEC;
    case FC_WIN_NOT_SAME_DEVICE: return FC_RT_EXDEV;
    case FC_WIN_BROKEN_PIPE: return FC_RT_EPIPE;
    case FC_WIN_DISK_FULL: return FC_RT_ENOSPC;
    case FC_WIN_DIR_NOT_EMPTY: return FC_RT_ENOTEMPTY;
    case FC_WIN_INVALID_FUNCTION: case FC_WIN_INVALID_ACCESS:
    case FC_WIN_INVALID_DATA: case FC_WIN_INVALID_PARAMETER: case FC_WIN_NEGATIVE_SEEK:
        return FC_RT_EINVAL;
    }
    return FC_RT_EINVAL;
}

static inline void fc_rt_file_errors(unsigned char *image) {
    /* The search walks these slots in order. INVALID_HANDLE occurs twice.
       EBADF on its first appearance shadows the later EINVAL entry. */
    static const enum FcRtWinStatus order[]={
        FC_WIN_INVALID_FUNCTION, FC_WIN_FILE_NOT_FOUND, FC_WIN_PATH_NOT_FOUND,
        FC_WIN_TOO_MANY_OPEN_FILES, FC_WIN_ACCESS_DENIED, FC_WIN_INVALID_HANDLE,
        FC_WIN_ARENA_TRASHED, FC_WIN_NOT_ENOUGH_MEMORY, FC_WIN_INVALID_BLOCK,
        FC_WIN_BAD_ENVIRONMENT, FC_WIN_BAD_FORMAT, FC_WIN_INVALID_ACCESS,
        FC_WIN_INVALID_DATA, FC_WIN_INVALID_DRIVE, FC_WIN_CURRENT_DIRECTORY,
        FC_WIN_NOT_SAME_DEVICE, FC_WIN_NO_MORE_FILES, FC_WIN_LOCK_VIOLATION,
        FC_WIN_BAD_NETPATH, FC_WIN_NETWORK_ACCESS_DENIED, FC_WIN_BAD_NET_NAME,
        FC_WIN_FILE_EXISTS, FC_WIN_CANNOT_MAKE, FC_WIN_FAIL_I24,
        FC_WIN_INVALID_PARAMETER, FC_WIN_NO_PROC_SLOTS, FC_WIN_DRIVE_LOCKED,
        FC_WIN_BROKEN_PIPE, FC_WIN_DISK_FULL, FC_WIN_INVALID_TARGET_HANDLE,
        FC_WIN_INVALID_HANDLE, FC_WIN_WAIT_NO_CHILDREN, FC_WIN_CHILD_NOT_COMPLETE,
        FC_WIN_DIRECT_ACCESS_HANDLE, FC_WIN_NEGATIVE_SEEK, FC_WIN_SEEK_ON_DEVICE,
        FC_WIN_DIR_NOT_EMPTY, FC_WIN_NOT_LOCKED, FC_WIN_BAD_PATHNAME,
        FC_WIN_MAX_THRDS_REACHED, FC_WIN_LOCK_FAILED, FC_WIN_ALREADY_EXISTS,
        FC_WIN_FILENAME_EXCED_RANGE, FC_WIN_NESTING_NOT_ALLOWED, FC_WIN_NOT_ENOUGH_QUOTA
    };
    enum { start=0x495750, stride=8, count=sizeof order/sizeof order[0] };
    _Static_assert(start+count*stride==0x4958b8,"File errors end at the invalid descriptor");
    int handle_seen=0;
    for (unsigned i=0;i<count;i++) {
        enum FcRtWinStatus status=order[i];
        enum FcRtFileError error=fc_rt_file_error(status);
        if (status==FC_WIN_INVALID_HANDLE) {
            if (handle_seen) error=FC_RT_EINVAL;
            handle_seen=1;
        }
        fc_rt_word(image,start+i*stride,status);
        fc_rt_word(image,start+i*stride+4,error);
    }
}

static inline void fc_rt_heap(unsigned char *image) {
    enum { page_bytes=4096, page_header=256, block_bytes=16,
           slots=(page_bytes-page_header)/block_bytes,
           head=0x4958e0, first_page=head+24 };
    fc_rt_word(image,head-4,page_bytes);
    fc_rt_word(image,head,head);
    fc_rt_word(image,head+4,head);
    fc_rt_word(image,head+8,first_page);
    fc_rt_word(image,head+12,first_page);
    fc_rt_word(image,head+16,UINT32_MAX); /* no reservation yet */
    fc_rt_word(image,head+20,UINT32_MAX);
    fc_rt_word(image,first_page,slots);
    *fc_rt_at(image,first_page+4)=slots+1; /* allocation hint */
    fc_rt_word(image,0x497900,head);
    fc_rt_word(image,0x497904,30*block_bytes); /* small allocation threshold */
}

static inline void fc_rt_signals(unsigned char *image) {
    enum { tls=0x497a3c, actions=0x497a40, stride=12, first_float=3,
           float_count=7, total=first_float+float_count,
           illegal=4, arithmetic=8, segmentation=11 };
    const uint32_t access_violation=0xc0000005u, illegal_instruction=0xc000001du;
    const uint32_t privileged_instruction=0xc0000096u, float_denormal=0xc000008du;
    fc_rt_word(image,tls,UINT32_MAX);
    /* Each status and signal pair is followed by a null handler. Floating
       exceptions are contiguous, from denormal operand through underflow. */
    fc_rt_word(image,actions,access_violation);
    fc_rt_word(image,actions+4,segmentation);
    fc_rt_word(image,actions+stride,illegal_instruction);
    fc_rt_word(image,actions+stride+4,illegal);
    fc_rt_word(image,actions+2*stride,privileged_instruction);
    fc_rt_word(image,actions+2*stride+4,illegal);
    for (unsigned i=0;i<float_count;i++) {
        unsigned record=actions+stride*(first_float+i);
        fc_rt_word(image,record,float_denormal+i);
        fc_rt_word(image,record+4,arithmetic);
    }
    fc_rt_word(image,0x497ab8,first_float);
    fc_rt_word(image,0x497abc,float_count);
    fc_rt_word(image,0x497ac0,stride*total);
    fc_rt_word(image,0x497ac4,total);
}

/* Each double-byte profile has two slots for full-width Latin case
   ranges, then four sets of inclusive byte intervals. The case triplets
   store the uppercase bounds and an increment to reach lowercase. The
   alphabet A-Z is contiguous on every page, but the lowercase letters
   span two runs on Big5 and Johab. */
enum FcRtByteClass { FC_RT_KANA, FC_RT_KANA_PUNCT, FC_RT_LEAD, FC_RT_TRAIL };
static inline void fc_rt_alphabet(unsigned char *profile, unsigned upper, unsigned lower,
                                  unsigned lower_row_end, unsigned next_lower) {
    enum { letters='Z'-'A'+1 };
    unsigned first=next_lower ? lower_row_end-lower+1 : letters;
    uint16_t range[3]={(uint16_t)upper,(uint16_t)(upper+first-1),(uint16_t)(lower-upper)};
    memcpy(profile+4,range,sizeof range);
    if (first<letters) {
        range[0]=(uint16_t)(upper+first);
        range[1]=(uint16_t)(upper+letters-1);
        range[2]=(uint16_t)(next_lower-range[0]);
        memcpy(profile+10,range,sizeof range);
    }
}
static inline void fc_rt_byte_range(unsigned char *profile, enum FcRtByteClass kind,
                                    unsigned index, unsigned first, unsigned last) {
    unsigned char *pair=profile+16+8*kind+2*index;
    pair[0]=(unsigned char)first;
    pair[1]=(unsigned char)last;
}

static inline void fc_rt_code_pages(unsigned char *image) {
    enum { japanese=932, simplified_chinese=936, korean=949,
           traditional_chinese=950, johab=1361 };
    static const unsigned pages[]={japanese,simplified_chinese,korean,traditional_chinese,johab};
    for (unsigned kind=FC_RT_KANA;kind<=FC_RT_TRAIL;kind++)
        *fc_rt_at(image,0x497ac8+kind)=(unsigned char)(1u<<kind);
    for (unsigned i=0;i<sizeof pages/sizeof pages[0];i++) {
        unsigned base=0x497ad0+48*i;
        unsigned char *profile=fc_rt_at(image,base);
        fc_rt_word(image,base,pages[i]);
        switch (pages[i]) {
        case japanese:
            fc_rt_alphabet(profile,0x8260,0x8281,0,0);
            fc_rt_byte_range(profile,FC_RT_KANA,0,0xa6,0xdf);
            fc_rt_byte_range(profile,FC_RT_KANA_PUNCT,0,0xa1,0xa5);
            fc_rt_byte_range(profile,FC_RT_LEAD,0,0x81,0x9f);
            fc_rt_byte_range(profile,FC_RT_LEAD,1,0xe0,0xfc);
            fc_rt_byte_range(profile,FC_RT_TRAIL,0,0x40,0x7e);
            fc_rt_byte_range(profile,FC_RT_TRAIL,1,0x80,0xfc);
            break;
        case simplified_chinese:
        case korean:
            fc_rt_alphabet(profile,0xa3c1,0xa3e1,0,0);
            fc_rt_byte_range(profile,FC_RT_LEAD,0,0x81,0xfe);
            fc_rt_byte_range(profile,FC_RT_TRAIL,0,pages[i]==korean?0x41:0x40,0xfe);
            break;
        case traditional_chinese:
            fc_rt_alphabet(profile,0xa2cf,0xa2e9,0xa2fe,0xa340);
            fc_rt_byte_range(profile,FC_RT_LEAD,0,0x81,0xfe);
            fc_rt_byte_range(profile,FC_RT_TRAIL,0,0x40,0x7e);
            fc_rt_byte_range(profile,FC_RT_TRAIL,1,0xa1,0xfe);
            break;
        case johab:
            fc_rt_alphabet(profile,0xda51,0xda71,0xda7e,0xda91);
            fc_rt_byte_range(profile,FC_RT_LEAD,0,0x81,0xd3);
            fc_rt_byte_range(profile,FC_RT_LEAD,1,0xd8,0xde);
            fc_rt_byte_range(profile,FC_RT_LEAD,2,0xe0,0xf9);
            fc_rt_byte_range(profile,FC_RT_TRAIL,0,0x31,0x7e);
            fc_rt_byte_range(profile,FC_RT_TRAIL,1,0x81,0xfe);
            break;
        }
    }
}

/* The C locale uses a 16-bit class per byte. All flags fit in the low
   byte. Input above ASCII gets no flags regardless of host locale. */
static inline unsigned char fc_rt_ascii(unsigned ch) {
    enum { upper=1, lower=2, digit=4, space=8, punctuation=16,
           control=32, blank=64, hex_digit=128 };
    if (ch<32 || ch==127) return control|((ch>='\t' && ch<='\r')?space:0);
    if (ch==' ') return space|blank;
    if (ch>='0' && ch<='9') return digit|hex_digit;
    if (ch>='A' && ch<='Z') return upper|(ch<='F'?hex_digit:0);
    if (ch>='a' && ch<='z') return lower|(ch<='f'?hex_digit:0);
    return ch<128?punctuation:0;
}
static inline void fc_rt_character_classes(unsigned char *image) {
    /* The diagnostics lookup also probes this first pointer on a miss. */
    const uint32_t classes=0x497c5a;
    fc_rt_word(image,0x497c50,classes);
    fc_rt_word(image,0x497c54,classes);
    for (unsigned ch=0;ch<128;ch++) *fc_rt_at(image,classes+2*ch)=fc_rt_ascii(ch);
}

/* Error IDs, addresses, CRLF on stderr and the fixed-size path copies
   are part of the reporting interface. The messages belong to the player. */
static inline void fc_rt_diagnostics(unsigned char *image) {
    static const struct { unsigned id, slot; const char *reason; } reports[]={
        {2,  0x484b5c,"R6002  No floating point provider\r\n"},
        {8,  0x484b30,"R6008  Cannot allocate launch arguments\r\n"},
        {9,  0x484b04,"R6009  Cannot allocate environment data\r\n"},
        {10, 0x484ae0,"Program stopped unexpectedly\r\n"},
        {16, 0x484ab4,"R6016  Cannot allocate thread state\r\n"},
        {17, 0x484a84,"R6017  A thread lock failed\r\n"},
        {18, 0x484a60,"R6018  Heap operation failed\r\n"},
        {19, 0x484a34,"R6019  Could not open console output\r\n"},
        {24, 0x4849fc,"R6024  Could not register exit handlers\r\n"},
        {25, 0x4849d4,"R6025  Missing virtual method\r\n"},
        {26, 0x48499c,"R6026  Cannot allocate stream descriptors\r\n"},
        {27, 0x484964,"R6027  Cannot allocate file handles\r\n"},
        {28, 0x48493c,"R6028  Heap setup failed\r\n"},
        {120,0x48492c,"Math domain\r\n"},
        {121,0x48491c,"Singularity\r\n"},
        {122,0x48490c,"Lost digits\r\n"},
        {252,0x484908,"\r\n"},
        {255,0x4848f8,"Runtime fault "}
    };
    static const char prefix[]="OpenFCEngine terminated\n\n";
    static const char fallback[]="[Unknown program path]";
    _Static_assert(sizeof prefix==26 && sizeof fallback==23,"Fixed error report copy sizes");
    _Static_assert(sizeof reports/sizeof reports[0]==18,"Error record count");
    for (unsigned i=0;i<sizeof reports/sizeof reports[0];i++) {
        fc_rt_word(image,0x497bc0+i*8,reports[i].id);
        fc_rt_word(image,0x497bc4+i*8,reports[i].slot);
        fc_rt_text(image,reports[i].slot,reports[i].reason);
    }
    fc_rt_text(image,0x484b84,"OpenFCEngine runtime error");
    fc_rt_text(image,0x484bac,"\n\n");
    fc_rt_text(image,0x484bb0,prefix);
    fc_rt_text(image,0x484bcc,"...");
    fc_rt_text(image,0x484bd0,fallback);
    fc_rt_text(image,0x484be8,"GetLastActivePopup");
    fc_rt_text(image,0x484bfc,"GetActiveWindow");
    fc_rt_text(image,0x484c0c,"MessageBoxA");
    fc_rt_text(image,0x484c18,"user32.dll");
}

static inline void fc_init_runtime(unsigned char *image) {
    fc_rt_process(image);
    fc_rt_streams(image);
    fc_rt_file_errors(image);
    fc_rt_heap(image);
    fc_rt_signals(image);
    fc_rt_code_pages(image);
    fc_rt_character_classes(image);
    fc_rt_diagnostics(image);
}

#endif

/* Pure tests of the limits and record widths. These need no game data. */
#include "platform/runtime/native_streamlife.h"
#include <stdio.h>
#include <stdlib.h>

static void check(int ok,const char *label) {
    if (ok) return;
    fprintf(stderr,"%s\n",label);
    exit(1);
}

static void check_lifetime(uint32_t flags) {
    SlHandle inherited=!(flags&1)?SL_SKIP_HANDLE:flags&8?SL_COPY_HANDLE:SL_QUERY_TYPE;
    check(sl_inherit_action(flags)==inherited,"inherited descriptor type query");
    check(sl_attach_flags(flags)==(flags|0x1102u),"console attach");
    check(sl_detach_flags(flags)==(flags&~0x1100u),"console detach");
    if (flags&0x83u) {
        check(sl_flush_action(1,flags)==SL_COUNT_SUCCESS,"all active streams");
        SlFlush target=flags&2?SL_CHECK_WRITER:SL_SKIP_READER;
        check(sl_flush_action(0,flags)==target,"only active writers");
        check(sl_flush_action(2,flags)==SL_BAD_MODE,"unsupported flush mode");
        check(sl_flush_action(UINT32_MAX,flags)==SL_BAD_MODE,"negative flush mode");
    } else {
        check(sl_flush_action(1,flags)==SL_INACTIVE,"inactive after lock");
        check(sl_flush_action(0,flags)==SL_INACTIVE,"inactive writer");
        check(sl_flush_action(2,flags)==SL_INACTIVE,"skip mode for inactive slot");
    }
}

int main(void) {
    const uint32_t prefixes[]={0,0x00010000,0x7fff0000,0x80000000,
                               0x80010000,0xfffd0000,0xfffe0000,0xffff0000};
    for (unsigned i=0;i<8;i++) for (uint32_t j=0;j<=65535;j++) {
        uint32_t value=prefixes[i]|j;
        uint32_t inherited=value;
        if (!(value>>31) && value>=2048) inherited=2048;
        check(sl_inherit_count(value)==inherited,"inherited descriptor count");
        uint32_t streams=(!value?512:(value>>31 || value<20?20:value));
        check(sl_stream_count(value)==streams,"stream count");
        int64_t signed_value=value;
        if (value>>31) signed_value-=INT64_C(4294967296);
        check(fc_stream_static_index(value)==(signed_value<20),"stream lock placement");
        int64_t index=signed_value<0?(signed_value-31)/32:signed_value/32;
        check(fc_fd_page(value)==(uint32_t)index,"signed page index");
        check(fc_fd_slot_bytes(value)==36*(value%32),"record offset");
        check(fc_fd_slot_bytes(value)<FC_FD_PAGE_BYTES,"record bounds");
        uint32_t kind=value%256;
        check(sl_kind(value)==(kind==2?64:kind==3?8:0),"standard handle type");
        check(fc_fd_kind(value)==(value==2?64: value==3?8:0),"opened handle type");
        check_lifetime(value);
    }
    for (unsigned i=0;i<3;i++) check(sl_std_handle_id(i)==0xfffffff6u-i,"GetStdHandle argument");
    check(FC_FD_PAGE_BYTES==0x480 && FC_STATIC_STREAMS*FC_STREAM_BYTES==0x280,"table extents");
    puts("524288 scalar cases");
    return 0;
}

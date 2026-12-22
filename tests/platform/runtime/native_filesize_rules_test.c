/* Host-only arithmetic checks. No files are opened and no CRT symbols
   are linked into the game from this test. */
#include "platform/runtime/native_filesize.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    for (uint32_t slot=0;slot<2048;slot++) {
        assert(fc_fd_page(slot)==slot/32);
        assert(fc_fd_slot_words(slot)*4==36*(slot%32));
    }
    for (uint32_t i=0;i<65536;i++) {
        uint32_t flags=0x5ab40000u|i;
        uint32_t original=(flags&128)?0x4000:0x8000;
        assert(fsz_previous_mode(flags)==original);
        assert(fsz_changed_flags(flags,0x4000)==(flags|128u));
        assert(fsz_changed_flags(flags,0x8000)==(flags&~128u));
        assert(fsz_changed_flags(flags,3)==flags);
        uint32_t temporary=fsz_changed_flags(flags,0x8000);
        assert(fsz_changed_flags(temporary,original)==flags);
    }
    for (uint32_t i=0;i<65536;i++) {
        uint32_t deltas[]={i,0u-i,0x80000000u+i,0x80000000u-i};
        for (unsigned j=0;j<4;j++) {
            uint32_t delta=deltas[j];
            enum FszChange expected=delta>INT32_MAX?FSZ_TRUNCATE:delta==0?FSZ_NO_CHANGE:FSZ_EXTEND;
            assert(fsz_change(delta)==expected);
            assert(fsz_chunk(delta)==(delta>4096?4096:delta));
        }
    }
    assert(fsz_change(1u-0xfffffff0u)==FSZ_EXTEND);
    assert(fsz_change(0x80000001u-1)==FSZ_TRUNCATE);
    puts("2048 slots, 65536 mode roundtrips, 262144 signed growth checks");
    return 0;
}

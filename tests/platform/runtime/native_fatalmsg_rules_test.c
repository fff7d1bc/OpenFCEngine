/* Independent byte-at-a-time controls for the aligned CRT copy. */
#include "platform/runtime/native_fatalmsg.h"
#include <assert.h>
#include <stdio.h>

static void check_word(uint32_t x) {
    unsigned n=0;
    uint32_t expected=0;
    while (n<4) {
        uint32_t byte=(x>>(8*n))&255u;
        if (!byte) break;
        expected|=byte<<(8*n++);
    }
    assert(fm_nonzero_prefix(x)==n);
    assert(fm_keep_prefix(x,n)==expected);
    assert(n==4 || fm_zero_candidate(x));
}

int main(void) {
    unsigned checked=0;
    for (unsigned j=0;j<4;j++) {
        for (uint32_t pair=0;pair<=65535;pair++) {
            uint32_t x=0x5a5a5a5au;
            uint32_t mask=255u<<(8*j);
            unsigned k=(j+1)%4;
            x=(x&~mask)|((pair&255)<<(8*j));
            mask=255u<<(8*k);
            check_word((x&~mask)|((pair>>8)<<(8*k)));
            checked++;
        }
    }
    assert(fm_zero_candidate(0x80434241u));
    assert(fm_nonzero_prefix(0x80434241u)==4);
    assert(!fm_zero_candidate(0x44434241u));
    for (uint32_t i=0;i<260;i++) {
        uint32_t left=i-fm_path_skip(i);
        assert(left==(i<=59?i:59));
    }
    printf("words=%u paths=260\n",checked);
    return 0;
}

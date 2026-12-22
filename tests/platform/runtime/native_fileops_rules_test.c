/* CRT request words and the resulting OS call, without guest pointers. */
#include "platform/runtime/native_fileops.h"
#include <assert.h>

static void check_bases(void) {
    for (unsigned c=0;c<256;c++) {
        const uint32_t defaults=0xa0004000;
        FcFileMode m=fc_file_mode(c,defaults);
        assert(!m.commit_seen && !m.hint_seen);
        assert(m.scanning==(c=='a' || c=='r' || c=='w'));
        assert(m.open==(c=='a'?0x109u:c=='w'?0x301u:0));
        assert(m.stream==defaults+(c=='r'?1u:m.scanning?2u:0u));
    }
}

static void check_options(void) {
    /* The five-word saved scan can contain high bits. A duplicate
       consumes no part of the second option and preserves the prefix. */
    const struct {
        FcFileOption option;
        unsigned group,request,set,clear;
    } choices[]={
        {FC_MODE_UPDATE,1,2,128,3},
        {FC_MODE_BINARY,2,0x8000,0,0}, {FC_MODE_TEXT,2,0x4000,0,0},
        {FC_MODE_COMMIT,3,0,0x4000,0}, {FC_MODE_NO_COMMIT,3,0,0,0x4000},
        {FC_MODE_SEQUENTIAL,4,0x20,0,0}, {FC_MODE_RANDOM,4,0x10,0,0},
        {FC_MODE_SHORT_LIVED,5,0x1000,0,0}, {FC_MODE_DELETE,6,0x40,0,0},
        {FC_MODE_SKIP,0,0,0,0}, {FC_MODE_STOP,7,0,0,0}
    };
    unsigned options=sizeof choices/sizeof *choices;
    for (unsigned a=0;a<options;a++) for (unsigned b=0;b<options;b++)
    for (unsigned c=0;c<options;c++) {
        const unsigned sequence[]={a,b,c};
        FcFileMode m={.open=0x80000109,.stream=0xface4002,.scanning=0x100};
        uint32_t active=0,request=m.open,stream=m.stream;
        for (unsigned i=0;i<3;i++) {
            unsigned k=sequence[i],group=choices[k].group;
            fc_file_option(&m,choices[k].option);
            int stop=group==7 || (group && (active&(1u<<group)));
            if (!stop) {
                active|=1u<<group;
                if (group==1) request--;
                request|=choices[k].request;
                stream=(stream|choices[k].set)&~choices[k].clear;
            }
            assert(m.scanning==(stop?0u:0x100u));
            assert(m.open==request && m.stream==stream);
            assert(m.commit_seen==((active>>3)&1));
            assert(m.hint_seen==((active>>4)&1));
            if (stop) break;
        }
    }

    /* A resumed hint or commit is guarded by its own word. The presence
       of the corresponding output bit alone does not stop that suffix. */
    FcFileMode partial={.open=0x10,.stream=0x4000,.scanning=1};
    fc_file_option(&partial,FC_MODE_NO_COMMIT);
    fc_file_option(&partial,FC_MODE_SEQUENTIAL);
    assert(partial.open==0x30 && partial.stream==0 && partial.scanning==1);
    partial.commit_seen=0x80000000u;
    fc_file_option(&partial,FC_MODE_COMMIT);
    assert(!partial.scanning && !partial.stream && partial.commit_seen==0x80000000u);
    partial.scanning=1;
    partial.hint_seen=0x100;
    partial.open=0;
    fc_file_option(&partial,FC_MODE_RANDOM);
    assert(!partial.scanning && !partial.open && partial.hint_seen==0x100);
}

static void check_open(void) {
    const uint32_t access[]={0x80000000u,0x40000000u,0xc0000000u,0};
    const uint32_t disposition[]={3,4,5,2,3,1,5,1};
    const uint32_t hints[]={0,0x10000000,0x08000000,0x08000000};
    const uint32_t defaults[]={0,0x4000,0x8000,0x18000};
    for (uint32_t i=0;i<=0xffff;i++) {
        uint32_t flags=0xabcd0000u|i;
        assert(fc_file_disposition(flags)==disposition[i/256%8]);
        assert(fc_file_access(flags)==access[i%4]);
        for (unsigned j=0;j<4;j++) {
            unsigned text=i<0x4000 ? j!=2 : i<0x8000;
            unsigned initial=128*text+16*(i/128%2);
            assert(fc_file_initial_flags(flags,defaults[j])==initial);
        }
        for (unsigned write=0;write<2;write++) {
            unsigned attributes=(i&256) && !write?1u:128u;
            attributes+=hints[i/16%4];
            if (i&64) attributes+=0x04000000;
            if (i&4096) attributes+=256;
            uint32_t permissions=write?0x80u:~0x80u;
            assert(fc_file_attributes(flags,permissions)==attributes);
        }
    }
}

int main(void) {
    check_bases();
    check_options();
    check_open();
    return 0;
}

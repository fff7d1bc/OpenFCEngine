/* No guest runtime or game files needed for these arithmetic checks. */
#include "platform/runtime/native_filesvc.h"
#include <assert.h>

/* Exercise every combination of active mode, direction, storage and EOF.
   A flush samples flags after writing. A larger-than-requested count is
   accepted by a direct output operation but fails a buffered flush. */
static void check_streams(void) {
    for (unsigned flags=0;flags<=0xffff;flags++) {
        int string=flags&64,reader=flags&1,writer=flags&2,update=flags&128,eof=flags&16;
        FcStreamAccess read=fc_file_begin_read(flags),write=fc_file_begin_write(flags);
        if (string || !(reader || writer || update)) assert(read==FC_STREAM_DENIED);
        else assert(read==(writer?FC_STREAM_WRITING:FC_STREAM_READY));
        if (string || !(writer || update)) assert(write==FC_STREAM_DENIED);
        else if (!reader) assert(write==FC_STREAM_READY);
        else assert(write==(eof?FC_STREAM_AFTER_EOF:FC_STREAM_READING));

        assert((flags&FC_IO_BUFFERED)==(flags&0x108));
        assert((flags&FC_IO_STORAGE)==(flags&0x10c));
        assert(fc_file_flush(9,8,flags)==FC_FLUSH_ERROR);
        assert(fc_file_flush(9,10,flags)==FC_FLUSH_ERROR);
        assert(fc_file_flush(9,9,flags)==(update?FC_FLUSH_CLEAR_WRITE:FC_FLUSH_KEEP));
    }
}

static void check_transfers(void) {
    const uint32_t sizes[]={0,1,2,3,511,512,513,4096,0x7fffffffu,0x80000000u,UINT32_MAX};
    const unsigned n=sizeof sizes/sizeof *sizes;
    for (unsigned i=1;i<n;i++) for (unsigned j=0;j<n;j++) {
        uint32_t remaining=sizes[i],unit=sizes[j];
        FcFileTransfer step=fc_file_transfer(remaining,unit,0);
        assert(!step.buffered_bytes && step.direct==(unit<=remaining));
        for (unsigned k=1;k<n;k++) {
            step=fc_file_transfer(remaining,unit,sizes[k]);
            assert(!step.direct && step.buffered_bytes==sizes[i<k?i:k]);
        }
        uint32_t requested=fc_file_request(remaining,unit);
        if (unit) {
            FcFileItems count=fc_file_items(remaining,unit);
            assert(count.partial<unit);
            assert((uint64_t)count.whole*unit==requested);
            assert(requested+count.partial==remaining);
        } else assert(requested==remaining);

        uint32_t reply=sizes[j];
        if (!reply) assert(fc_file_read_stop(reply)==16);
        else assert(fc_file_read_stop(reply)==(j==n-1?32u:0u));
        FcFileOutput output=fc_file_output(remaining,reply);
        if (j==n-1) assert(output==FC_OUTPUT_FAILED);
        else assert(output==(j<i?FC_OUTPUT_SHORT:FC_OUTPUT_FULL));
    }
}

typedef struct {
    uint8_t input[2048],output[1025];
    unsigned taken,written,extra;
} Text;

static uint8_t take_byte(void *context) {
    Text *t=context;
    assert(t->taken<2048);
    assert(t->written==t->taken+t->extra);
    return t->input[t->taken++];
}
static void put_byte(void *context,uint32_t offset,uint8_t byte,int inserted) {
    Text *t=context;
    assert(t->taken>0 && offset==t->written && offset<1025);
    assert(t->written+1==t->taken+t->extra);
    uint8_t source=t->input[t->taken-1];
    if (inserted) {
        assert(byte==13 && source==10);
        ++t->extra;
    } else assert(byte==source);
    t->output[t->written++]=byte;
}

static void check_text(void) {
    for (unsigned ch=0;ch<256;ch++) {
        FcTextInput normal=ch==26?FC_TEXT_END:FC_TEXT_BYTE;
        assert(fc_file_text_input(ch,0)==(ch==13?FC_TEXT_BOUNDARY:normal));
        assert(fc_file_text_input(ch,1)==(ch==13?FC_TEXT_CR:normal));
    }
    Text t={0};
    FcTextOutput out={&t,take_byte,put_byte};
    assert(!fc_file_text_stage(&out,0));
    t.input[1023]=10;
    assert(fc_file_text_stage(&out,2048)==1025);
    assert(t.taken==1024 && t.extra==1 && t.output[1023]==13 && t.output[1024]==10);
    t.taken=t.written=t.extra=0;
    for (unsigned i=0;i<2048;i++) t.input[i]=10;
    assert(fc_file_text_stage(&out,2048)==1024);
    assert(t.taken==512 && t.extra==512);
    for (unsigned i=0;i<1024;i++) assert(t.output[i]==(i%2?10:13));
    assert(fc_file_text_written(1024,t.extra)==512);
    assert(fc_file_text_written(511,t.extra)==UINT32_MAX);

    t.taken=t.written=t.extra=0;
    t.input[0]=13;
    t.input[1]=10;
    assert(fc_file_text_stage(&out,2)==3);
    assert(t.output[0]==13 && t.output[1]==13 && t.output[2]==10);
}

int main(void) {
    check_streams();
    check_transfers();
    check_text();
    for (uint32_t fd=0;fd<4096;fd++) {
        assert(fc_fd_page(fd)==fd/32);
        assert(fc_fd_slot_words(fd)*4==fd%32*36);
    }
    assert(fc_fd_page(UINT32_MAX)==UINT32_MAX);
    assert(fc_fd_page(0x80000000)==0xfc000000u);
    for (uint32_t code=0;code<=256;code++) {
        uint32_t expected=(code>=19 && code<=36)?13:(code>=188 && code<=202)?8:22;
        assert(fc_file_error_fallback(code)==expected);
    }
    assert(fc_file_error_fallback(UINT32_MAX)==22);
    for (unsigned flags=0;flags<=0xffff;flags++)
        assert(fc_file_default_buffer(flags)==(!!(flags&8) && !(flags&0x400)));
    for (unsigned status=0;status<256;status++) {
        for (unsigned c=0;c<256;c++) {
            assert(fc_file_byte(0x12345678,0xff00u+c)==0x12345600u+c);
            enum FcFileLookahead a=fc_file_lookahead(status,c,0),b=fc_file_lookahead(status,c,1);
            if (status&0x48) {
                assert(a==(c==10?FC_FILE_LF:FC_FILE_SAVE_BYTE));
                assert(b==a);
            } else if (c==10) {
                assert(a==FC_FILE_REWIND_LF && b==FC_FILE_LF);
            } else assert(a==FC_FILE_REWIND_OTHER && b==a);
        }
    }
    uint32_t x=0x1432de31u;
    for (unsigned i=0;i<65536;i++) {
        uint32_t lo=x;
        x=1664525u*x+1013904223u;
        uint64_t position=fc_file_position(lo,x);
        assert(fc_file_low(position)==lo && fc_file_high(position)==x);
        uint32_t block=x&8191u;
        uint32_t size=fc_file_request(lo,block);
        if (!block) assert(size==lo);
        else {
            assert(!(size%block));
            assert(size<=lo && lo-size<block);
        }
    }
    assert(fc_file_request(UINT32_MAX,4096)==0xfffff000u);
    assert(fc_file_request(UINT32_MAX,UINT32_MAX)==UINT32_MAX);
    assert(fc_file_request(1,UINT32_MAX)==0);
    return 0;
}

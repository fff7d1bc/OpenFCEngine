/* Exercise both cursor orders, 32-bit wrap and publication thresholds
   independently of the stream, Win32 and the diagnostic music clock. */
#include "audio/native_music.h"
#include <assert.h>
#include <limits.h>

static void cursor_pairs(void) {
    const uint32_t offsets[]={0,1,12255,24510,24511};
    for (unsigned a=0;a<9;a++) for (unsigned b=0;b<9;b++) {
        for (unsigned i=0;i<5;i++) for (unsigned j=0;j<5;j++) {
            uint32_t from=a*24512+offsets[i], to=b*24512+offsets[j];
            unsigned expected=b+9*(to<from)-a;
            FcMusicCursor delta=fc_music_cursor(from,to);
            assert(delta.consumed==expected);
            assert(delta.previous_segment==(to<from?0:a));
            assert(delta.wrapped_segments==(to<from?9-a:0));
            for (unsigned free=0;free<=9;free++) {
                FcMusicCapacity update=fc_music_capacity(free,delta.consumed);
                assert(update.value==free+expected && update.clamp==(free+expected>9));
            }
        }
        FcMusicWrite commit=fc_music_submitted(a*24512,b+1);
        assert(commit.offset==(a+1)*24512 && commit.wrap==(a==8));
        assert(commit.available==b);
        assert(fc_music_queued_ticks(a+1,515)==(8-a)*515);
    }
    assert(fc_music_submitted(UINT32_MAX,0).offset==24511);
    assert(!fc_music_submitted(UINT32_MAX,0).wrap);
    assert(fc_music_submitted(0,0).available==UINT32_MAX);
    assert(fc_music_capacity(UINT32_MAX,1).value==0);
    assert(!fc_music_capacity(UINT32_MAX,1).clamp);
    assert(fc_music_queued_ticks(10,0x80000000u)==2147483648LL);
    assert(fc_music_queued_ticks(0,0x7fffffffu)==19327352823LL);
    assert(fc_music_queued_ticks(UINT32_MAX,UINT32_MAX)==-10);
}

static void packets(void) {
    assert(FC_MUSIC_RING_BYTES==220608 && FC_MUSIC_SEGMENT_TICKS==515);
    assert(FC_MUSIC_HEADER_BYTES==28 && FC_MUSIC_CHUNK_BYTES==24576);
    assert(FC_MUSIC_SLOTS==4 && FC_MUSIC_PREFILL==2 && FC_MUSIC_READY_TICKS==550);
    for (uint32_t n=0;n<=65535;n++) {
        uint32_t next=n+1;
        assert(fc_music_payload_size(n)==n-28);
        assert(fc_music_wrap_slot(n)==(n>=4));
        assert(fc_music_can_start(n)==(n>=2));
        assert(fc_music_position(74,n)==74+n*24576);
        assert(fc_music_wrap_sequence(next,n) && !fc_music_track_end(next,n));
        uint16_t at=(uint16_t)next;
        assert(fc_music_wrap_sequence(next,at));
        assert(fc_music_track_end(next,at)==(n<65535));
        assert(fc_music_wrap_sequence(n,at)==(n==65535));
    }
    assert(!fc_music_wrap_slot(UINT32_MAX));
    assert(fc_music_position(24576,UINT32_MAX)==0);
    for (uint32_t phase=0;phase<=255;phase++) {
        assert(fc_music_accepts(phase)==(phase!=0 && phase!=2));
        assert(fc_music_waiting(phase)==(phase==3 || phase==4));
        FcMusicResume resume=fc_music_resume(phase);
        assert(resume.phase==(phase?4:3));
        assert(resume.clear_prefill==!phase);
    }
}

int main(void) {
    cursor_pairs();
    packets();
    return 0;
}

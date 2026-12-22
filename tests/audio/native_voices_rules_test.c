/* Pool policy only. The PC fixtures check field reads, writes, flags
   and child calls, including the device boundary. */
#include "audio/native_voices.h"
#include "audio/native_soundsvc.h"
#include <assert.h>

static void priority_order(void) {
    assert(fc_voice_priority(127,10)==287);
    assert(fc_voice_priority(UINT32_MAX,1)==15);
    assert(fc_voice_priority(4,0x10000000u)==4);

    /* Each resident with the same signed priority stays ahead of the
       newcomer. None of those peers can be displaced on an equal score. */
    const uint32_t scores[]={0x80000000u,UINT32_MAX,0,1,INT32_MAX};
    for (unsigned old=0;old<5;old++) for (unsigned in=0;in<5;in++) {
        assert(fc_voice_precedes(scores[old],scores[in])==(old<=in));
        assert(fc_voice_can_replace(scores[old],scores[in])==(old<in));
    }
    const uint32_t queue[]={0x80000000u,UINT32_MAX,UINT32_MAX,0};
    unsigned after=0;
    while (after<4 && fc_voice_precedes(queue[after],UINT32_MAX)) ++after;
    assert(after==3);
}

static void admission(void) {
    /* Active count and cap are unsigned bytes. Zero cap on an assigned
       sample also bypasses the free list. A reservation has no descriptor. */
    assert(fc_voice_search(7,0,0)==FC_VOICE_SAMPLE_HEAD);
    assert(fc_voice_search(7,127,128)==FC_VOICE_TRY_FREE);
    assert(fc_voice_search(7,128,127)==FC_VOICE_SAMPLE_HEAD);
    assert(fc_voice_search(7,255,255)==FC_VOICE_SAMPLE_HEAD);
    assert(fc_voice_search(7,254,255)==FC_VOICE_TRY_FREE);
    assert(fc_voice_search(FC_SOUND_UNASSIGNED,255,0)==FC_VOICE_TRY_FREE);

    /* Even nonstandard kinds mapped to the transient lane still need
       an association when the sample cap forces replacement. */
    for (unsigned kind=0;kind<256;kind++) {
        assert(fc_voice_lane(kind)==(kind==0 || kind==2 ? kind : 1));
        assert(fc_voice_capped_victim(kind,0)==(kind==1));
        assert(fc_voice_capped_victim(kind,0x80000000u));
    }
    uint32_t score=fc_voice_priority(12,2);
    assert(!fc_voice_can_replace(44,score));
    assert(fc_voice_placed_priority(score,1)==144);
    assert(fc_voice_placed_priority(UINT32_MAX,1)==99);
    assert(fc_voice_placed_priority(score,0)==44);
    assert(fc_voice_placed_priority(score,2)==44);
    assert(fc_voice_placed_priority(score,0x101)==44);
    assert(fc_voice_placed_priority(score,0xffffff01u)==44);
}

static void release_after_reuse(void) {
    FcVoiceHandle old={0x100100,UINT32_MAX};
    assert(fc_voice_matches(old,UINT32_MAX));
    assert(!fc_voice_matches(old,0));           /* invalidated before device stop */
    assert(!fc_voice_matches(old,0x7fffffffu));
    assert(!fc_voice_matches(old,0xfffffffeu));

    FcVoiceSerial last=fc_voice_advance_serial(UINT32_MAX-1);
    assert(last.incremented==UINT32_MAX && last.next==UINT32_MAX);
    FcVoiceSerial wrap=fc_voice_advance_serial(last.next);
    assert(wrap.incremented==0 && wrap.next==1);
    FcVoiceHandle current={old.voice,wrap.next};
    assert(!fc_voice_matches(old,current.serial)); /* stale release must skip stop */
    assert(fc_voice_matches(current,current.serial));
    FcVoiceSerial next=fc_voice_advance_serial(wrap.next);
    assert(next.incremented==2 && next.next==2);

    /* Handle validation compares a non-null slot even if both serials
       are zero. The stop routine separately tests whether it is active. */
    assert(!fc_voice_matches((FcVoiceHandle){0,1},1));
    assert(fc_voice_matches((FcVoiceHandle){old.voice,0},0));
}

int main(void) {
    priority_order();
    admission();
    release_after_reuse();
    return 0;
}

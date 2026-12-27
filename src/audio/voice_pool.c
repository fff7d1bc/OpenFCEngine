/* Voice slots live for the process. A generation disambiguates reuse.
   A playing voice belongs to a lane and, for effects, a sample queue. */
#include "voice_pool.h"
#include "math/native_vector.h"
#include <string.h>

FcVoicePool fc_audio_pool={.next_serial=1,.next_prefix=100};

void fc_samples_reset(void) {
    FcVoicePool *pool=&fc_audio_pool;
    pool->count=0;
    memset(pool->events,FC_SOUND_UNASSIGNED,sizeof pool->events);
    memset(pool->requests,FC_SOUND_UNASSIGNED,sizeof pool->requests);
    memset(pool->shared,FC_SOUND_UNASSIGNED,sizeof pool->shared);
    for (unsigned i=0;i<FC_SOUND_GROUPS;i++) {
        FcSample *sample=&pool->samples[i];
        sample->count=sample->cursor=sample->active=sample->limit=sample->loop=0;
        sample->priority=1;
        sample->group=FC_SOUND_UNASSIGNED;
        sample->first=NULL;
    }
}

void fc_voice_pool_begin(void) {
    FcVoicePool *pool=&fc_audio_pool;
    pool->free=pool->voices;
    for (unsigned i=0;i<FC_VOICE_CAPACITY;i++) {
        FcVoice *voice=&pool->voices[i];
        voice->slot=i;
        voice->serial=0;
        voice->lane.next=i+1<FC_VOICE_CAPACITY ? voice+1 : NULL;
    }
    for (unsigned i=0;i<3;i++) pool->lanes[i]=NULL;
    pool->duck=0;
    fc_samples_reset();
}

static FcVoiceLinks *links(FcVoice *voice,int by_sample) {
    return by_sample ? &voice->by_sample : &voice->lane;
}

static void insert_voice(FcVoice **first,FcVoice *voice,int by_sample) {
    FcVoice *before=NULL,*after=*first;
    if (by_sample || fc_voice_lane(voice->kind)==FC_VOICE_TRANSIENT) {
        while (after && fc_voice_precedes(after->priority,voice->priority)) {
            before=after;
            after=links(after,by_sample)->next;
        }
    }
    *links(voice,by_sample)=(FcVoiceLinks){before,after};
    if (before) links(before,by_sample)->next=voice;
    else *first=voice;
    if (after) links(after,by_sample)->prev=voice;
}

static void unlink_voice(FcVoice **first,FcVoice *voice,int by_sample) {
    FcVoiceLinks pair=*links(voice,by_sample);
    if (pair.prev) links(pair.prev,by_sample)->next=pair.next;
    else *first=pair.next;
    if (pair.next) links(pair.next,by_sample)->prev=pair.prev;
}

void fc_voice_rescore(FcVoice *voice,uint32_t priority) {
    if (voice->priority==priority) return;
    voice->priority=priority;
    if (voice->sample) {
        unlink_voice(&voice->sample->first,voice,1);
        insert_voice(&voice->sample->first,voice,1);
    }
}

void fc_stop_sample(FcVoice *voice) {
    if (!voice || !voice->buffer) return;
    fc_pcm_stop(voice->buffer);
    if (voice->variant && voice->buffer==voice->variant->buffer)
        voice->variant->borrowed=0;
    else fc_pcm_release(voice->buffer);
    voice->buffer=0;
}

void fc_stop_voice(FcVoice *voice) {
    if (!voice || !voice->serial) return;
    FcVoicePool *pool=&fc_audio_pool;
    voice->serial=0;
    fc_stop_sample(voice);
    unlink_voice(&pool->lanes[fc_voice_lane(voice->kind)],voice,0);
    voice->lane.next=pool->free;
    pool->free=voice;
    if (voice->sample) {
        unlink_voice(&voice->sample->first,voice,1);
        --voice->sample->active;
    }
    if (voice->owner) *voice->owner=NULL;
}

FcVoice *fc_take_voice(uint32_t gain,uint32_t priority,unsigned kind,FcSample *sample) {
    FcVoicePool *pool=&fc_audio_pool;
    uint32_t score=fc_voice_priority(gain,priority);
    int capped=sample && fc_voice_search(0,sample->active,sample->limit)==FC_VOICE_SAMPLE_HEAD;
    if (capped || !pool->free) {
        /* A full sample competes only against its own queue, even with
           free slots. The transient bonus applies after admission. */
        FcVoice *victim=capped ? sample->first : pool->lanes[FC_VOICE_TRANSIENT];
        if (!victim || !fc_voice_can_replace(victim->priority,score)) return NULL;
        if (capped && !fc_voice_capped_victim(victim->kind,victim->owner!=NULL)) return NULL;
        fc_stop_voice(victim);
    }
    FcVoice *voice=pool->free;
    if (!voice) return NULL;
    pool->free=voice->lane.next;
    voice->sample=sample;
    voice->variant=NULL;
    voice->buffer=0;
    voice->gain=gain;
    voice->requested=255;
    voice->kind=kind;
    voice->owner=NULL;
    voice->priority=fc_voice_placed_priority(score,kind);
    voice->serial=pool->next_serial;
    pool->next_serial=fc_voice_advance_serial(pool->next_serial).next;
    insert_voice(&pool->lanes[fc_voice_lane(voice->kind)],voice,0);
    if (sample) {
        insert_voice(&sample->first,voice,1);
        ++sample->active;
    }
    return voice;
}

FcVoice *fc_reserve_voice(void) {
    return fc_take_voice(127,10,FC_VOICE_RESERVED,NULL);
}

FcVoiceHandle fc_hold_voice(const FcVoice *voice) {
    return voice ? (FcVoiceHandle){voice->slot+1u,voice->serial} : (FcVoiceHandle){0};
}

FcVoice *fc_held_voice(FcVoiceHandle handle) {
    if (!handle.voice || handle.voice>FC_VOICE_CAPACITY) return NULL;
    FcVoice *voice=&fc_audio_pool.voices[handle.voice-1];
    return fc_voice_matches(handle,voice->serial) ? voice : NULL;
}

void fc_release_voice(FcVoiceHandle *handle) {
    FcVoice *voice=fc_held_voice(*handle);
    if (voice) {
        fc_stop_voice(voice);
        handle->voice=0;
    }
}

static void set_levels(FcVoice *voice,uint32_t pan,uint32_t gain) {
    voice->requested=gain;
    voice->gain=fc_audio_pool.duck ? fc_shift_signed(gain,1) : gain;
    voice->pan=pan;
}

static void apply_levels(FcVoice *voice) {
    if (voice->buffer) fc_pcm_levels(voice->buffer,(int8_t)voice->gain,(int8_t)voice->pan);
}

void fc_voice_levels(FcVoice *voice,uint32_t pan,uint32_t gain) {
    set_levels(voice,pan,gain);
    apply_levels(voice);
}

int fc_play_variant(FcSample *sample,FcVoice *voice,uint32_t pan,uint32_t gain) {
    if (!sample->count) return 0;
    /* A failed start consumes the choice. The first user borrows the
       catalogue buffer and subsequent users get independent cursors. */
    if (++sample->cursor>=sample->count) sample->cursor=0;
    FcSampleVariant *variant=&sample->variant[sample->cursor];
    voice->variant=variant;
    set_levels(voice,pan,gain);
    FcAudioBuffer original=variant->buffer;
    voice->buffer=variant->borrowed ? fc_pcm_duplicate(original) : original;
    if (!voice->buffer) return 0;
    fc_pcm_rewind(voice->buffer);
    if (!fc_pcm_play(voice->buffer,sample->loop)) return 0;
    apply_levels(voice);
    if (voice->buffer==original) variant->borrowed=1;
    return 1;
}

static void relevel(unsigned lane) {
    for (FcVoice *v=fc_audio_pool.lanes[lane];v;v=v->lane.next)
        if (v->requested!=255) fc_voice_levels(v,(int8_t)v->pan,(int8_t)v->requested);
}

void fc_duck_voices(void) {
    fc_audio_pool.duck=1;
    relevel(FC_VOICE_SPATIAL);
    relevel(FC_VOICE_RESERVED);
}

void fc_restore_voices(void) {
    if (!fc_audio_pool.duck) return;
    fc_audio_pool.duck=0;
    relevel(FC_VOICE_TRANSIENT);
    relevel(FC_VOICE_SPATIAL);
    relevel(FC_VOICE_RESERVED);
}

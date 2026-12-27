/* A Cshd catalogue maps local events, positional requests and shared
   aliases to sample groups. Each group can rotate through four Cwavs. */
#include "voice_pool.h"
#include <string.h>

static uint16_t word(const uint8_t *data) {
    return (uint16_t)(data[0] | data[1]<<8);
}

static uint32_t length(const uint8_t *data) {
    return word(data) | (uint32_t)word(data+2)<<16;
}

void fc_samples_clear(void) {
    for (unsigned i=0;i<FC_SOUND_GROUPS;i++) {
        FcSample *sample=&fc_audio_pool.samples[i];
        /* The first variant is removed each time. Fill its place with
           the last to retain the mixer's buffer release order. */
        while (sample->count) {
            fc_pcm_release(sample->variant[0].buffer);
            if (--sample->count) sample->variant[0]=sample->variant[sample->count];
        }
    }
}

FcSample *fc_sample_lookup(uint32_t event,int request) {
    FcVoicePool *pool=&fc_audio_pool;
    unsigned id;
    if (event>=FC_SOUND_ALIAS_LIMIT || !event) return NULL;
    if (event>=FC_SOUND_COMMON) id=pool->shared[event-FC_SOUND_COMMON];
    else if (request) id=pool->requests[event];
    else if (event<FC_SOUND_EVENT_LIMIT) id=pool->events[event];
    else return NULL;
    if (id>=FC_SOUND_GROUPS || !pool->samples[id].count) return NULL;
    return &pool->samples[id];
}

static FcSample *register_group(uint8_t *header,uint8_t group) {
    FcVoicePool *pool=&fc_audio_pool;
    /* A zero voice limit ends the searchable prefix. */
    for (unsigned i=0;i<pool->count && pool->samples[i].limit;i++)
        if (pool->samples[i].group==group) return &pool->samples[i];
    if (pool->count>=FC_SOUND_GROUPS) return NULL;
    uint8_t index=pool->count++;
    FcSample *sample=&pool->samples[index];
    header[0]=index;
    header[1]=0;
    header[4]=fc_sound_header_priority(header[4]);
    if (header[5]>4) header[5]=4;
    sample->priority=header[4];
    sample->limit=header[5];
    sample->loop=header[6];
    sample->group=group;
    sample->prefix=FC_SOUND_UNASSIGNED;
    for (unsigned i=0;i<4;i++) {
        uint8_t alias=header[8+i];
        switch (fc_sound_alias(alias)) {
        case FC_SOUND_LOCAL:
            (header[7]==1 ? pool->requests : pool->events)[alias]=index;
            break;
        case FC_SOUND_SHARED:
            pool->shared[alias-FC_SOUND_COMMON]=index;
            break;
        case FC_SOUND_SKIP: break;
        }
    }
    return sample;
}

typedef struct {
    const uint8_t *data;
    uint32_t bytes,prefix;
} Wave;

static int parse_wave(Wave *wave,const uint8_t *source,uint32_t bytes) {
    if (bytes<12 || memcmp(source,"RIFF",4) || memcmp(source+8,"WAVE",4)) return 0;
    uint32_t size=length(source+4);
    if (size<4 || size>bytes-8) return 0;
    uint32_t end=size+8;
    const uint8_t *format=NULL,*loop=NULL;
    uint32_t format_size=0;
    for (uint32_t pos=12;pos<end;) {
        if (end-pos<8) return 0;
        const uint8_t *chunk=source+pos;
        uint32_t n=length(chunk+4);
        pos+=8;
        if (n>end-pos) return 0;
        if (!memcmp(chunk,"fmt ",4) && !format) {
            if (n<14) return 0;
            format=source+pos;
            format_size=n;
        } else if (!memcmp(chunk,"data",4) && !wave->bytes) {
            wave->data=source+pos;
            wave->bytes=n;
        } else if (!memcmp(chunk,"smpl",4)) {
            loop=n>=52 ? chunk : NULL;
        }
        pos+=n;
        if (pos<end && (n&1)) ++pos;
    }
    if (!format || !wave->bytes) return 0;
    if (loop && length(loop+52)) {
        if (format_size<16) return 0;
        uint32_t width=word(format+14)>>3;
        uint32_t start=length(loop+52),last=length(loop+56);
        if (!width || start>wave->bytes/width || last<start) return 0;
        wave->prefix=start*width;
        wave->bytes-=wave->prefix;
        uint64_t span=((uint64_t)last-start+1)*width;
        if (span<wave->bytes) wave->bytes=(uint32_t)span;
    }
    return wave->bytes!=0;
}

/* Source width affects loop and prefix boundaries. Effects themselves
   always play as signed 16-bit mono at 22,050 Hz. */
static int upload(FcSampleVariant *slot,const uint8_t *data,uint32_t bytes) {
    slot->buffer=fc_pcm_create(bytes,1,16,22050);
    if (!slot->buffer) return 0;
    slot->bytes=bytes;
    if (fc_pcm_upload(slot->buffer,0,data,bytes)) return 1;
    fc_pcm_release(slot->buffer);
    slot->buffer=0;
    return 0;
}

static void load_prefix(FcSample *sample,const uint8_t *source,const Wave *wave) {
    uint8_t header[12]={0};
    memcpy(header,source,6);
    header[7]=source[7];
    FcSample *prefix=register_group(header,fc_audio_pool.next_prefix++);
    if (!prefix || !prefix->limit || prefix->count>=FC_VARIANT_CAPACITY) return;
    FcSampleVariant *slot=&prefix->variant[prefix->count];
    if (!upload(slot,wave->data,wave->prefix)) return;
    slot->key=(uint8_t)(prefix-fc_audio_pool.samples);
    slot->borrowed=0;
    ++prefix->count;
    sample->prefix=slot->key;
}

int fc_load_sample(uint8_t header[12],const uint8_t *wave,uint32_t bytes) {
    FcSample *sample=register_group(header,header[0]);
    if (!sample || !sample->limit || sample->count>=FC_VARIANT_CAPACITY) return 0;
    Wave source={0};
    if (!parse_wave(&source,wave,bytes)) return 0;
    FcSampleVariant *slot=&sample->variant[sample->count];
    if (!upload(slot,source.data+source.prefix,source.bytes)) return 0;
    if (source.prefix) load_prefix(sample,header,&source);
    /* Registering a prefix can itself consume a variant. */
    if (sample->count>=FC_VARIANT_CAPACITY) return 0;
    slot=&sample->variant[sample->count++];
    slot->key=header[2];
    slot->borrowed=0;
    return 1;
}

int fc_load_wave(uint8_t *dictionary,uint32_t bytes,uint32_t key,const uint8_t *wave,uint32_t size) {
    if (bytes<4) return 0;
    uint32_t groups=word(dictionary+2);
    if (groups>(bytes-4)/6) return 0;
    for (unsigned i=0;i<groups;i++) {
        uint8_t *group=dictionary+4+i*6;
        uint32_t count=word(group+2),offset=word(group+4);
        if (offset>bytes || count>(bytes-offset)/12) return 0;
        for (unsigned j=0;j<count;j++) {
            uint8_t *header=dictionary+offset+j*12;
            if (word(header+2)==key) {
                /* A matching record consumes the request, even on failure. */
                fc_load_sample(header,wave,size);
                return 1;
            }
        }
    }
    return 0;
}

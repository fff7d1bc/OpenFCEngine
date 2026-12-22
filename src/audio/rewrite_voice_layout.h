/* PC sample and voice slots. All offsets are bytes. Each voice belongs
   to one lane. Its second link pair is live only for an assigned sample. */
#ifndef FC_REWRITE_VOICE_LAYOUT_H
#define FC_REWRITE_VOICE_LAYOUT_H
#include <stdint.h>

enum {
    PC_VOICE_SAMPLE=0, PC_VOICE_GAIN=4, PC_VOICE_REQUESTED_GAIN=5,
    PC_VOICE_PAN=6, PC_VOICE_PRIORITY=8, PC_VOICE_KIND=12,
    PC_VOICE_SLOT=13, PC_VOICE_SERIAL=16,
    PC_VOICE_VARIANT=20, PC_VOICE_BUFFER=24, PC_VOICE_OWNER=28,
    PC_VOICE_LANE_NEXT=32, PC_VOICE_LANE_PREV=36,
    PC_VOICE_SAMPLE_NEXT=40, PC_VOICE_SAMPLE_PREV=44, PC_VOICE_BYTES=48,
    PC_VOICE_FREE_NEXT=PC_VOICE_LANE_NEXT,

    PC_VOICE_HANDLE_SLOT=0, PC_VOICE_HANDLE_SERIAL=4, PC_VOICE_HANDLE_BYTES=8,
    PC_VOICE_PENDING_HANDLES=0x4a1cc8, PC_VOICE_PENDING_COUNT=0x4a1d2c,

    /* Four 12-byte variant slots precede the per-sample control bytes. */
    PC_SAMPLE_VARIANTS=48, PC_SAMPLE_CURSOR=49, PC_SAMPLE_ACTIVE=50,
    PC_SAMPLE_PRIORITY=51, PC_SAMPLE_LIMIT=52, PC_SAMPLE_LOOP=53, PC_SAMPLE_GROUP=54,
    PC_SAMPLE_PREFIX=55, PC_SAMPLE_HEAD=56, PC_SAMPLE_BYTES=60,
    PC_SAMPLE_VARIANT_BYTES=12, PC_SAMPLE_VARIANT_CAPACITY=4,

    PC_SOUND_DESCRIPTORS=0x50ed80, PC_SOUND_GROUP_COUNT=0x4a1cc0,
    PC_VOICE_POOL=0x50e900, PC_VOICE_CAPACITY=24, PC_VOICE_NEXT_SERIAL=0x48b7c8,
    PC_VOICE_FREE_COUNT=0x4a1480, PC_VOICE_FREE_HEAD=0x4a1d14
};
_Static_assert(PC_SAMPLE_VARIANT_CAPACITY*PC_SAMPLE_VARIANT_BYTES==PC_SAMPLE_VARIANTS,
               "sample control bytes follow the four variants");
_Static_assert(PC_VOICE_POOL+PC_VOICE_CAPACITY*PC_VOICE_BYTES==PC_SOUND_DESCRIPTORS,
               "sample descriptors follow the voice pool");

/* The two local alias tables and the shared table hold sample numbers.
   Group lookup scans descriptors directly and never consults these tables. */
enum {
    PC_SOUND_EVENT_ALIASES=0x4a1c00, PC_SOUND_REQUEST_ALIASES=0x4a1488,
    PC_SOUND_SHARED_ALIASES=0x4a1bb0
};

/* Each player's repeat channels count down independently. A live timer
   can outlast the voice. Check the saved serial before reusing its slot. */
enum {
    PC_CHANNEL_TABLE=0x4a14d8,
    PC_CHANNEL_REMAINING=0, PC_CHANNEL_DEFERRAL=4, PC_CHANNEL_SAMPLE=8,
    PC_CHANNEL_VOICE=12, PC_CHANNEL_SERIAL=16, PC_CHANNEL_BYTES=20
};

/* Each player also has one reserved loop voice. The selector holds a
   walking command or a direct event. The event used for retries is stored
   separately. PLAYING is a byte and can be clear while REQUESTED is set. */
enum {
    PC_LOOP_TABLE=0x4a1ce8,
    PC_LOOP_REQUESTED=0, PC_LOOP_SELECTOR=4, PC_LOOP_VOICE=8,
    PC_LOOP_EVENT=12, PC_LOOP_PLAYING=16, PC_LOOP_BYTES=20,
    PC_LOOP_END=PC_LOOP_TABLE+2*PC_LOOP_BYTES
};

/* A moving sound keeps its row while it competes for a voice. The mixer
   ranks rows by priority before assigning voices. A row can have a nonzero
   priority while its voice pointer is still null. */
enum {
    PC_ASSOC_OWNER=0, PC_ASSOC_PRIORITY=4, PC_ASSOC_SAMPLE=8, PC_ASSOC_INDEX=10,
    PC_ASSOC_X=12, PC_ASSOC_Z=16, PC_ASSOC_PACKET=20, PC_ASSOC_PAN=PC_ASSOC_PACKET+1,
    PC_ASSOC_VOICE=40, PC_ASSOC_NEXT=44, PC_ASSOC_PREV=48, PC_ASSOC_BYTES=52,
    PC_ASSOC_CAPACITY=30,
    PC_ASSOC_FREE=0x4a14d0, PC_ASSOC_FIRST=0x4a156c, PC_ASSOC_LAST=0x4a1550,
    PC_ASSOC_TABLE=0x4a1578, PC_ASSOC_RANK_CACHE=0x4a1c48, PC_ASSOC_COUNT=0x4a1d28
};

static inline uint32_t pc_sound_association(uint32_t index) {
    return PC_ASSOC_TABLE+PC_ASSOC_BYTES*index;
}

static inline uint32_t pc_sound_descriptor(uint32_t sample) {
    return PC_SOUND_DESCRIPTORS+PC_SAMPLE_BYTES*sample;
}
#endif

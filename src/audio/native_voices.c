/* Audio on the simulation clock. Keep signed priority ordering and
 * the PC mixer's original word-sized multiply before attenuation. */
#include "native_voices.h"
#include "native_soundsvc.h"
#include "math/native_vector.h"

FcAttenuation fc_sound_level(uint32_t distance,uint32_t master,int split) {
    if (split) {
        if (distance>>31) distance=0;
        else if (distance>FC_HEARING_RADIUS) distance=FC_HEARING_RADIUS;
    }
    uint32_t raw=master-fc_shift_signed(distance*master,17);
    uint32_t volume=raw>>31 ? 0 : (int32_t)raw>(int32_t)master ? master : raw;
    return (FcAttenuation){volume,raw,distance};
}

static uint32_t contribution(uint32_t raw) {
    return raw>>31 ? 0 : raw>64 ? 64 : raw;
}
FcSplitPan fc_sound_pan(uint32_t left_x,uint32_t right_x) {
    return (FcSplitPan){contribution(32+fc_shift_signed(left_x,11)),
                        contribution(32+fc_shift_signed(right_x,11))};
}

unsigned fc_voice_lane(uint8_t kind) {
    return kind==FC_VOICE_SPATIAL || kind==FC_VOICE_RESERVED ? kind : FC_VOICE_TRANSIENT;
}
uint32_t fc_voice_priority(uint32_t gain,uint32_t priority) {
    return gain+priority*16;
}
/* Equal priorities keep arrival order. Displacement needs a strict win. */
int fc_voice_precedes(uint32_t existing,uint32_t incoming) {
    return (int32_t)existing<=(int32_t)incoming;
}
int fc_voice_can_replace(uint32_t existing,uint32_t incoming) {
    return (int32_t)existing<(int32_t)incoming;
}

/* A full descriptor competes only with its own voices. Other requests
   try the free list and then the transient head. Aging can change
   priorities in place, so the head need not have the lowest score. */
FcVoiceSearch fc_voice_search(uint32_t sample,uint8_t active,uint8_t limit) {
    if (sample!=FC_SOUND_UNASSIGNED && active>=limit) return FC_VOICE_SAMPLE_HEAD;
    return FC_VOICE_TRY_FREE;
}

int fc_voice_capped_victim(uint8_t kind,uint32_t owner) {
    /* Only the exact transient kind can be displaced without an owner.
       Other byte values can share its lane without this privilege. */
    return kind==FC_VOICE_TRANSIENT || owner!=0;
}

uint32_t fc_voice_placed_priority(uint32_t priority,uint32_t kind) {
    /* Admission uses the original priority. Apply the bonus only after
       selection, testing the entire argument before it narrows to a byte. */
    return kind==FC_VOICE_TRANSIENT ? priority+100 : priority;
}

FcVoiceSerial fc_voice_advance_serial(uint32_t current) {
    /* Zero marks a stopped slot. A wrapping counter publishes the zero
       increment, then publishes one for the next allocation. */
    uint32_t incremented=current+1;
    return (FcVoiceSerial){incremented,incremented?incremented:1};
}

int fc_voice_matches(FcVoiceHandle held,uint32_t live_serial) {
    /* A non-null handle compares all 32 bits, including a zero pair. */
    return held.voice && held.serial==live_serial;
}

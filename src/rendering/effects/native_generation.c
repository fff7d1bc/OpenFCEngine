/* Rules shared by the PC effect owners. Fixed-point products wrap before
   the final shift, including when a descriptor has a negative interval. */
#include "native_generation.h"
#include "rendering/models/native_modelsvc.h"

uint32_t fc_effect_interval(int16_t fixed) {
    return ((uint32_t)fixed*300u)>>12;
}

/* The maximum component has weight four. Preserve the two other lanes
   in encounter order as exposed by the PC helper. */
FcVectorEstimate fc_vector_estimate(int16_t x,int16_t y,int16_t z) {
    unsigned best=x<0?-x:x,side=y<0?-y:y,other=z<0?-z:z;
    if (side>best) { unsigned t=best; best=side; side=t; }
    if (other>best) { unsigned t=best; best=other; other=t; }
    return (FcVectorEstimate){(4*best+side+other)*4,side,other};
}

int fc_piece_contains(uint32_t vertex,uint32_t first,uint32_t last) {
    return (int32_t)vertex>=(int32_t)first && (int32_t)vertex<=(int32_t)last;
}

/* A whole model takes precedence even if component breakup is also
   requested. A failed component lookup falls back to face emission. */
enum FcFragmentPath fc_fragment_path(uint8_t flags) {
    if (flags&FC_FRAGMENT_MODEL) return FC_FRAGMENT_WHOLE;
    if (flags&FC_FRAGMENT_BREAKUP) return FC_FRAGMENT_COMPONENTS;
    return FC_FRAGMENT_FACES;
}

uint32_t fc_fragment_scale(uint16_t policy,uint16_t magnitude) {
    if (policy&FC_FRAGMENT_NO_MOTION) return 0;
    uint16_t scaled=(uint16_t)(magnitude<<3);
    return policy&FC_FRAGMENT_REVERSE?0u-scaled:scaled;
}

FcFragmentRequest fc_fragment_request(uint32_t commands,int8_t maximum) {
    int bounded=maximum>0;
    uint32_t count=bounded && (int32_t)commands>maximum?(uint32_t)maximum:commands;
    return (FcFragmentRequest){count,bounded};
}

FcFragmentBudget fc_fragment_budget(uint32_t request,uint32_t live) {
    uint32_t total=request+live;
    int clipped=(int32_t)total>FC_FRAGMENT_CAPACITY;
    return (FcFragmentBudget){total,clipped?FC_FRAGMENT_CAPACITY-live:request,clipped};
}

/* A multiple of 32 still writes a full tail after the complete words.
   At 256 commands this reaches the following scratch space. */
FcFragmentMask fc_fragment_mask(uint32_t commands) {
    uint32_t full=(uint32_t)((int32_t)commands/32);
    uint32_t empty=(int32_t)(full+1)<FC_FRAGMENT_WORDS?FC_FRAGMENT_WORDS-1-full:0;
    uint32_t shift=32-(commands&31);
    return (FcFragmentMask){full,empty,UINT32_MAX<<(shift&31),shift};
}

/* A candidate outside the command table is halved repeatedly, without
   advancing the generator. */
static uint32_t fc_fragment_start(uint32_t random,uint32_t commands) {
    uint32_t index=random&255;
    while (index>=commands && index) index>>=1;
    return index;
}

/* Select the smaller of the requested set and its complement. A collision
   advances linearly. Every successful pick, even the last, draws again. */
FcFragmentCursor fc_fragment_sample(uint32_t commands,uint32_t requested,int include,
                                    uint32_t first_draw,const FcFragmentSampler *sampler) {
    FcFragmentCursor cursor={fc_fragment_start(first_draw,commands),
                             include?requested:commands-requested};
    while ((int32_t)cursor.remaining>0) {
        FcFragmentBit bit=fc_fragment_bit(cursor.index);
        uint32_t available=sampler->available(sampler->context,cursor,bit.word);
        if (!(available&bit.mask)) {
            if (++cursor.index>=commands) cursor.index=0;
            continue;
        }
        uint32_t draw=sampler->commit(sampler->context,bit,available^bit.mask);
        cursor.index=fc_fragment_start(draw,commands);
        --cursor.remaining;
    }
    return cursor;
}

/* The all-pieces sentinel uses the already reduced request. Mode one
   halves the attachment quota again, including negative signed limits. */
uint32_t fc_fragment_attachment_limit(uint8_t limit,uint32_t requested,uint32_t mode) {
    uint32_t count=limit==FC_FRAGMENT_ALL?requested:(uint32_t)(int8_t)limit;
    return fc_fragment_quantity(count,mode);
}

uint8_t fc_fragment_kind(uint32_t command,int attached) {
    return fc_model_command(command).shape|(attached?FC_FRAGMENT_ATTACHED:0);
}

/* A triangle repeats its first vertex for the transform and center, but
   only its three actual corners get recentered. Other shapes are skipped. */
FcFragmentFace fc_fragment_face(uint8_t kind) {
    uint8_t corners=kind&~FC_FRAGMENT_ATTACHED;
    return (FcFragmentFace){corners,corners==FC_MODEL_QUAD?3:0,
                            corners==FC_MODEL_TRIANGLE || corners==FC_MODEL_QUAD};
}

/* Triangles include the first corner a second time. Truncate each sum
   to its signed halfword before dividing by four. */
FcPieceCenter fc_fragment_center(uint32_t x,uint32_t y,uint32_t z) {
    return (FcPieceCenter){
        fc_asr32((uint32_t)(int16_t)x,2),
        fc_asr32((uint32_t)(int16_t)y,2),
        fc_asr32((uint32_t)(int16_t)z,2)
    };
}

FcStrandFlags fc_strand_flags(unsigned settings,unsigned palette) {
    unsigned shared=(settings&1)|((settings&32)?8:0);
    return (FcStrandFlags){
        shared|((settings>>1)&2),
        shared|((palette&128)?16:0),
        2|((settings&2)<<12)|((settings&64)?32:0)
    };
}

/* Solo selection uses the larger axis plus half the smaller axis
   rounded upward. Keep the PC's wrapping signed comparisons at limits. */
FcSelectionDistance fc_selection_distance(uint32_t x,uint32_t z) {
    uint32_t sx=0u-(x>>31),sz=0u-(z>>31);
    uint32_t dx=(x+sx)^sx,dz=(z+sz)^sz;
    int32_t nearest=(int32_t)dx<(int32_t)dz?(int32_t)dx:(int32_t)dz;
    uint32_t depth=dz-(uint32_t)(nearest/2);
    return (FcSelectionDistance){dx+depth,depth,sz};
}

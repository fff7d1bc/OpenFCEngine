#ifndef FC_NATIVE_GENERATION_H
#define FC_NATIVE_GENERATION_H
#include <stdint.h>
#include "math/native_integer.h"
#include "native_effect_bank.h"

uint32_t fc_effect_interval(int16_t fixed);

/* A model displacement is one sixteenth of a world displacement. In
   both inherited motion and area endpoints, round before multiplying,
   then round the wrapping product. The last axis exposes a shifted bit. */
static inline uint32_t fc_piece_from_world(uint32_t value) {
    return fc_asr32(value,4);
}
typedef struct { uint32_t value,carry; } FcEffectAxis;
static inline FcEffectAxis fc_effect_axis(uint32_t direction,uint32_t scale) {
    uint32_t product=fc_piece_from_world(direction)*scale;
    return (FcEffectAxis){fc_asr32(product,8),(product>>7)&1};
}

typedef struct { uint32_t length,side,other; } FcVectorEstimate;
FcVectorEstimate fc_vector_estimate(int16_t x,int16_t y,int16_t z);

int fc_piece_contains(uint32_t vertex,uint32_t first,uint32_t last);

/* Breakup components move independently until they cross the floor.
   The signed speed and angle lanes are updated in place. In particular
   the vertical position uses the newly stored, narrowed velocity. */
enum FcPieceLane {
    FC_PIECE_X, FC_PIECE_Y, FC_PIECE_Z,
    FC_PIECE_VX, FC_PIECE_VY, FC_PIECE_VZ,
    FC_PIECE_PITCH, FC_PIECE_YAW, FC_PIECE_GRAVITY, FC_PIECE_PITCH_RATE, FC_PIECE_YAW_RATE
};
typedef struct {
    int16_t (*read)(uint32_t piece,enum FcPieceLane lane);
    void (*write)(uint32_t piece,enum FcPieceLane lane,uint16_t value);
    int16_t (*floor)(uint32_t owner);
} FcPieceFields;
enum FcPieceState { FC_PIECE_IDLE, FC_PIECE_LANDED, FC_PIECE_MOVING };
typedef struct {
    enum FcPieceState state;
    uint32_t pitch,yaw;
    int16_t height,floor;
} FcPieceStep;

static inline uint32_t fc_piece_delta(int16_t speed,uint32_t elapsed,unsigned shift) {
    return fc_asr32((uint32_t)speed*elapsed,shift);
}
static inline void fc_piece_add(const FcPieceFields *io,uint32_t piece,
                                enum FcPieceLane lane,uint32_t delta) {
    io->write(piece,lane,(uint16_t)(io->read(piece,lane)+delta));
}
static inline FcPieceStep fc_piece_step(const FcPieceFields *io,uint32_t owner,
                                        uint32_t piece,uint32_t elapsed) {
    if (!io->read(piece,FC_PIECE_GRAVITY)) return (FcPieceStep){.state=FC_PIECE_IDLE};
    int16_t y=io->read(piece,FC_PIECE_Y);
    int16_t floor=io->floor(owner);
    if (y<floor) {
        io->write(piece,FC_PIECE_GRAVITY,0);
        return (FcPieceStep){.state=FC_PIECE_LANDED,.height=y,.floor=floor};
    }

    int16_t gravity=io->read(piece,FC_PIECE_GRAVITY);
    int16_t vx=io->read(piece,FC_PIECE_VX);
    fc_piece_add(io,piece,FC_PIECE_VY,fc_piece_delta(gravity,elapsed,8));
    int16_t vy=io->read(piece,FC_PIECE_VY);
    int16_t yaw_rate=io->read(piece,FC_PIECE_YAW_RATE);
    fc_piece_add(io,piece,FC_PIECE_X,fc_piece_delta(vx,elapsed,8));
    int16_t vz=io->read(piece,FC_PIECE_VZ);
    fc_piece_add(io,piece,FC_PIECE_Y,fc_piece_delta(vy,elapsed,8));
    uint32_t pitch=fc_piece_delta(io->read(piece,FC_PIECE_PITCH_RATE),elapsed,6);
    uint32_t yaw=fc_piece_delta(yaw_rate,elapsed,6);
    fc_piece_add(io,piece,FC_PIECE_Z,fc_piece_delta(vz,elapsed,8));
    fc_piece_add(io,piece,FC_PIECE_YAW,yaw);
    fc_piece_add(io,piece,FC_PIECE_PITCH,pitch);
    return (FcPieceStep){.state=FC_PIECE_MOVING,.pitch=pitch,.yaw=yaw};
}

enum {
    FC_FRAGMENT_MODEL=8, FC_FRAGMENT_BREAKUP=16, FC_FRAGMENT_DEFAULT_TICKS=300,
    FC_FRAGMENT_NO_MOTION=0x200, FC_FRAGMENT_REVERSE=0x400,
    FC_FRAGMENT_CAPACITY=200, FC_FRAGMENT_HALF_MODE=1
};
enum FcFragmentPath { FC_FRAGMENT_FACES, FC_FRAGMENT_WHOLE, FC_FRAGMENT_COMPONENTS };
enum FcFragmentPath fc_fragment_path(uint8_t flags);
uint32_t fc_fragment_scale(uint16_t policy,uint16_t magnitude);

/* The signed descriptor is applied before the live pool count is read.
   The nominal budget includes the free list's unallocatable last node. */
typedef struct { uint32_t count; int bounded; } FcFragmentRequest;
typedef struct { uint32_t total,allowed; int clipped; } FcFragmentBudget;
FcFragmentRequest fc_fragment_request(uint32_t commands,int8_t maximum);
FcFragmentBudget fc_fragment_budget(uint32_t request,uint32_t live);
static inline uint32_t fc_fragment_quantity(uint32_t count,uint32_t mode) {
    return mode==FC_FRAGMENT_HALF_MODE?fc_asr32(count,1):count;
}

/* A zero timer does not draw. Otherwise the owner is sampled again
   after the draw, even when that second sample has become zero. */
typedef struct {
    uint16_t (*lifetime)(void *context);
    uint32_t (*draw)(void *context,uint16_t initial);
} FcFragmentClock;
typedef struct { uint16_t ticks; unsigned carry; } FcFragmentTime;
static inline FcFragmentTime fc_fragment_time(const FcFragmentClock *clock,void *context) {
    uint16_t initial=clock->lifetime(context);
    if (!initial) return (FcFragmentTime){0,0};
    uint8_t extra=(uint8_t)clock->draw(context,initial);
    uint32_t ticks=(uint32_t)clock->lifetime(context)+extra;
    return (FcFragmentTime){(uint16_t)ticks,ticks>UINT16_MAX};
}

/* Fragment commands run forward, most significant bit first. The model
   renderer has a different mask that counts backwards. */
enum { FC_FRAGMENT_WORDS=8, FC_FRAGMENT_ATTACHED=0x80, FC_FRAGMENT_ALL=0xff };
typedef struct { uint32_t full_words,empty_words,tail,shift; } FcFragmentMask;
FcFragmentMask fc_fragment_mask(uint32_t commands);
typedef struct { uint32_t word,shift,mask; } FcFragmentBit;
static inline FcFragmentBit fc_fragment_bit(uint32_t index) {
    uint32_t shift=31-(index&31);
    return (FcFragmentBit){index>>5,shift,1u<<shift};
}
static inline int fc_fragment_include(uint32_t commands,uint32_t requested) {
    return (int32_t)requested<=(int32_t)commands/2;
}

/* Both passes remove each pick from the live available mask. Keeping a
   pick also sets the corresponding bit in a separate selection mask.
   The commit callback publishes the change and returns the next draw. */
typedef struct { uint32_t index,remaining; } FcFragmentCursor;
typedef struct {
    void *context;
    uint32_t (*available)(void *,FcFragmentCursor cursor,uint32_t word);
    uint32_t (*commit)(void *,FcFragmentBit bit,uint32_t unpicked);
} FcFragmentSampler;
FcFragmentCursor fc_fragment_sample(uint32_t commands,uint32_t requested,int include,
                                    uint32_t first_draw,const FcFragmentSampler *sampler);

uint32_t fc_fragment_attachment_limit(uint8_t limit,uint32_t requested,uint32_t mode);
static inline int fc_fragment_in_quota(uint32_t ordinal,uint32_t limit) {
    return (int32_t)ordinal<(int32_t)limit;
}
uint8_t fc_fragment_kind(uint32_t command,int attached);
typedef struct { uint8_t corners,fourth; int supported; } FcFragmentFace;
FcFragmentFace fc_fragment_face(uint8_t kind);
typedef struct { uint32_t x,y,z; } FcPieceCenter;
FcPieceCenter fc_fragment_center(uint32_t x,uint32_t y,uint32_t z);

typedef struct { uint32_t first,second,style; } FcStrandFlags;
FcStrandFlags fc_strand_flags(unsigned settings,unsigned palette);

typedef struct { uint32_t distance,depth_term,depth_sign; } FcSelectionDistance;
FcSelectionDistance fc_selection_distance(uint32_t x,uint32_t z);
#endif

/* Emit loose faces in command order. Face selection and inherited motion
   belong to this invocation, including during nested child effects. */
#include "fragment_internal.h"
#include "breakup.h"
#include "effect_request.h"
#include "effect_callbacks.h"
#include "rendering/models/native_packed.h"
#include "rendering/models/rewrite_model_layout.h"
#include "resources/game_pool.h"
#include "math/native_rng.h"

/* A pick starts at an eight-bit index and advances past earlier picks.
   There can be at most 200 earlier picks. The complement path is used
   only below twice the requested count and fits the same bound. */
enum { MASK_WORDS=FC_FRAGMENT_WORDS+(FC_FRAGMENT_CAPACITY+31)/32 };
typedef struct {
    uint32_t available[MASK_WORDS],selected[MASK_WORDS];
    int include;
} Selection;

static uint32_t available(void *context,FcFragmentCursor cursor,uint32_t word) {
    (void)cursor;
    Selection *selection=context;
    return selection->available[word];
}

static uint32_t choose(void *context,FcFragmentBit bit,uint32_t unpicked) {
    Selection *selection=context;
    selection->available[bit.word]=unpicked;
    if (selection->include) selection->selected[bit.word]|=bit.mask;
    return fc_random_primary();
}

static const uint32_t *select_commands(Selection *selection,uint32_t commands,uint32_t requested) {
    FcFragmentMask layout=fc_fragment_mask(commands);
    for (unsigned i=0;i<MASK_WORDS;i++)
        selection->available[i]=i<layout.full_words?UINT32_MAX:i==layout.full_words?layout.tail:0;
    /* Even a full selection consumes the first draw. Every successful
       pick, including the last, consumes another. */
    uint32_t draw=fc_random_primary();
    selection->include=fc_fragment_include(commands,requested);
    FcFragmentSampler sampler={selection,available,choose};
    fc_fragment_sample(commands,requested,selection->include,draw,&sampler);
    return selection->include?selection->selected:selection->available;
}

/* Leave the terminal node in the free list. The original stops the
   entire emission if it runs out of pieces. */
static uint32_t take_face(void) {
    uint32_t face=fc_get_u32(FRAGMENT_FREE);
    if (!face) return 0;
    uint32_t next=fc_get_u32(face+PART_NEXT);
    if (!next) return 0;
    fc_set_u32(FRAGMENT_FREE,next);
    return face;
}

static int attach_face(uint32_t part) {
    uint32_t link=fc_attach_effect(0,0,0,NULL,0,0);
    if (!link) return 0;
    fc_set_u32(part+PART_LINK,link);
    fc_set_u16(link+PC_FX_LINK_COUNT,fc_get_u16(link+PC_FX_LINK_COUNT)+1);
    return 1;
}

static unsigned copy_face(uint32_t owner,uint32_t part,uint32_t geometry,uint32_t command,int attached) {
    uint32_t word=fc_get_u32(command);
    uint8_t kind=fc_fragment_kind(word,attached);
    FcFragmentFace face=fc_fragment_face(kind);
    fc_set_u8(part+PART_KIND,kind);
    fc_set_u16(part+PART_MATERIAL,word>>16);
    fc_set_u8(part+PART_STYLE,word);
    uint32_t vertices=fc_get_u32(fc_get_u32(geometry+PC_MODEL_VERTICES)+4)+4;
    uint32_t normals=fc_get_u32(fc_get_u32(geometry+PC_MODEL_NORMALS)+4)+4;
    /* Triangles repeat vertex zero to form the four-point center. */
    for (unsigned i=0;i<4;i++) {
        unsigned index=i==3?face.fourth:i;
        uint32_t source=vertices+8*fc_get_u8(command+4+index);
        fc_set_u32(part+8*i,fc_get_u32(source));
        fc_set_u32(part+8*i+4,fc_get_u32(source+4));
    }
    uint32_t normal=normals+8*fc_get_u8(command+8);
    fc_set_u32(part+PART_NORMAL,fc_get_u32(normal));
    fc_set_u32(part+PART_NORMAL+4,fc_get_u32(normal+4));
    void *points=fc_game_pointer(part);
    fc_model_batch(FC_MODEL_VECTOR,fc_game_pointer(owner+PC_FX_POSE),points,points,5);
    return face.corners;
}

static void recenter(uint32_t part,unsigned corners,uint32_t center[3]) {
    uint32_t sum[3]={0};
    for (unsigned i=0;i<4;i++) for (unsigned j=0;j<3;j++)
        sum[j]+=fc_get_u16(part+8*i+2*j);
    FcPieceCenter c=fc_fragment_center(sum[0],sum[1],sum[2]);
    /* The radius comes from the first corner. Only real corners are
       recentered, leaving the triangle's duplicate in its original form. */
    while (corners) {
        uint32_t vertex=part+8*--corners;
        fc_set_u16(vertex,fc_get_u16(vertex)-c.x);
        fc_set_u16(vertex+2,fc_get_u16(vertex+2)-c.y);
        fc_set_u16(vertex+4,fc_get_u16(vertex+4)-c.z);
    }
    FcVectorEstimate distance=fc_vector_estimate((int16_t)fc_get_u16(part),(int16_t)fc_get_u16(part+2),
                                                  (int16_t)fc_get_u16(part+4));
    uint32_t radius=part+PART_RADIUS;
    if (fc_get_u8(part+PART_KIND)&FC_FRAGMENT_ATTACHED)
        radius=fc_get_u32(part+PART_LINK)+FRAGMENT_LINK_RADIUS;
    fc_set_u16(radius,fc_piece_from_world(distance.length));
    center[0]=c.x<<4;
    center[1]=c.y<<4;
    center[2]=c.z<<4;
}

static void launch(uint32_t owner,uint32_t part,unsigned corners,const uint32_t *motion) {
    uint32_t center[3];
    recenter(part,corners,center);
    for (unsigned i=0;i<3;i++) {
        uint32_t coordinate=fc_get_u32(owner+PC_FX_POSE+36+4*i)+center[i];
        fc_set_u32(fc_fragment_position(part)+4*i,coordinate);
    }
    fc_set_u16(part+PART_PITCH,0);
    fc_set_u16(part+PART_YAW,0);
    fc_piece_speed(owner,center,motion,fc_game_pointer(part+PART_PITCH_RATE),
                   fc_game_pointer(part+PART_YAW_RATE),fc_game_pointer(part+PART_GRAVITY),
                   fc_game_pointer(part+PART_VELOCITY));
}

static uint16_t lifetime(void *context) {
    return fc_get_u16(*(const uint32_t *)context+FRAGMENT_DURATION);
}
static uint32_t extra_time(void *context,uint16_t initial) {
    (void)context;
    (void)initial;
    return fc_random_primary();
}

static void publish(uint32_t owner,uint32_t part,int attached) {
    static const FcFragmentClock timer={lifetime,extra_time};
    fc_set_u16(part+PART_LIFETIME,fc_fragment_time(&timer,&owner).ticks);
    fc_set_u32(FRAGMENT_COUNT,fc_get_u32(FRAGMENT_COUNT)+1);
    fc_set_u32(part+PART_NEXT,fc_get_u32(owner+FRAGMENT_HEAD));
    fc_set_u32(owner+FRAGMENT_HEAD,part);
    if (attached) {
        uint32_t child=fc_get_u8(owner+FRAGMENT_CHILD);
        if (child) {
            uint32_t bank=(fc_get_u8(owner+PC_FX_MODE)>>1)&1;
            fc_spawn_effect(fc_get_u32(part+PART_LINK),0,child,NULL,bank);
        }
    }
}

int fc_emit_fragments(uint32_t owner,const void *overrides) {
    uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
    uint32_t model=link?fc_get_u32(link+PC_FX_LINK_SOURCE):0;
    fc_set_u32(owner+FRAGMENT_HEAD,0);
    if (!model) return 0;
    uint32_t geometry=fc_get_u32(model);
    if (!geometry) return 0;
    fc_set_u32(owner+FRAGMENT_MATERIALS,fc_get_u32(geometry+PC_MODEL_MATERIALS));
    uint32_t commands=fc_get_u32(fc_get_u32(geometry+PC_MODEL_LINKS));
    int8_t maximum=fc_get_u8(owner+FRAGMENT_MAXIMUM);
    uint32_t count=fc_fragment_request(commands,maximum).count;
    FcFragmentBudget budget=fc_fragment_budget(count,fc_get_u32(FRAGMENT_COUNT));
    uint32_t mode=fc_arena_crowded();
    uint32_t requested=fc_fragment_quantity(budget.allowed,mode);
    if (!requested || (int32_t)commands<=0 || requested>FC_FRAGMENT_CAPACITY) return 0;

    Selection selection={0};
    const uint32_t *mask=select_commands(&selection,commands,requested);
    uint32_t motion[3];
    int inherit=fc_fragment_base(owner,overrides,motion);
    uint8_t limit=fc_get_u8(owner+FRAGMENT_QUOTA);
    for (unsigned i=0;i<48;i+=4) fc_set_u32(owner+PC_FX_POSE+i,fc_get_u32(model+4+i));
    uint32_t quota=fc_fragment_attachment_limit(limit,requested,mode);
    uint32_t ordinal=0;
    for (uint32_t i=0;i<commands && ordinal<requested;i++) {
        FcFragmentBit bit=fc_fragment_bit(i);
        if (!(mask[bit.word]&bit.mask)) continue;
        uint32_t command=fc_get_u32(geometry+PC_MODEL_LINKS)+4+i*MODEL_COMMAND_BYTES;
        /* Unsupported commands consume their selection and attachment
           ordinal, but never take a free-list node. */
        int attach=fc_fragment_in_quota(ordinal++,quota);
        if (!fc_fragment_face(fc_fragment_kind(fc_get_u32(command),0)).supported) continue;
        uint32_t part=take_face();
        if (!part) break;
        attach=attach && fc_get_u8(owner+FRAGMENT_CHILD) && attach_face(part);
        unsigned corners=copy_face(owner,part,geometry,command,attach);
        launch(owner,part,corners,inherit?motion:NULL);
        publish(owner,part,attach);
    }
    uint32_t first=fc_get_u32(owner+FRAGMENT_HEAD);
    fc_set_u16(owner+PC_FX_FINAL_TIMER,0);
    fc_set_u16(owner+FRAGMENT_DURATION,0);
    if (!first) fc_finish_fragment_owner(owner);
    return first!=0;
}

uint32_t fc_fragment_effect(FcEffectMessage message) {
    fc_prepare_effect(message);
    switch (message.method) {
    case FC_FX_METHOD_START: return fc_start_fragments(message.owner,message.overrides);
    case 1: return 0;
    case FC_FX_METHOD_RELEASE:
        fc_free_fragment_owner(message.owner);
        return 0;
    default: return fc_common_effect_method(message);
    }
}

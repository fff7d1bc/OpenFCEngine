/* Chain effects. Only the segment walker uses a frame pointer:
   those locals, including the reused first argument, are observed operands. */
#include "gameplay/actors/actor_class.h"
#include "math/native_integer.h"
#include "rewrite_areasvc_frame.h"

static uint32_t chain_target_at(uint32_t node,unsigned slot) {
    g_ecx=pc_chain_target(node,slot);
    return areasvc_word(g_ecx);
}

/* A full list sets only the low result byte and skips the candidate
   read. A duplicate returns the full word 1. */
void fc_guest_chaintarget(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_edi=MEM32(sp+4);
    uint8_t count=areasvc_byte(g_edi+PC_CHAIN_TARGET_COUNT);
    if (count<FC_CHAIN_TARGET_LIMIT) {
        g_esi=MEM32(sp+8);
        g_edx=count;
    }
    switch (fc_chain_target(g_edi,count,g_esi,chain_target_at)) {
    case FC_CHAIN_FULL:
        g_edx=fc_frame_low8(g_edx,count);
        fc_frame_cmp8(count,FC_CHAIN_TARGET_LIMIT);
        g_eax=fc_frame_low8(g_eax,1);
        break;
    case FC_CHAIN_REPEAT:
        player_sub(g_esi,g_esi);
        g_eax=1;
        break;
    case FC_CHAIN_NEW:
        if (count) g_ecx+=4;
        areasvc_store(pc_chain_target(g_edi,count),g_esi);
        areasvc_store8(g_edi+PC_CHAIN_TARGET_COUNT,areasvc_byte(g_edi+PC_CHAIN_TARGET_COUNT)+1);
        g_eax=0;
        fc_frame_test8(0,0);
        break;
    }
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* Re-read the owner after effect creation, following a proxy back to its
   player. The two publishers leave different live registers at the mark. */
static int chain_prepare_mark(uint32_t node,int impact) {
    if (!g_eax) return 0;
    uint32_t source=areasvc_word(node+PC_AREA_SOURCE);
    if (impact) g_ecx=source;
    else g_edi=source;
    if (!source) return 0;
    uint32_t kind=areasvc_byte(source+PC_ACTOR_CLASS);
    if (impact) g_edx=fc_frame_low8(g_edx,kind);
    else g_ecx=fc_frame_low8(g_ecx,kind);
    if (kind==FC_CLASS_PLAYER_PROXY) {
        source=areasvc_word(source+PC_PROXY_OWNER);
        if (!impact) g_edi=source;
    } else if (kind!=FC_CLASS_PLAYER) return 0;
    uint32_t player=areasvc_word(source+PC_ACTOR_PLAYER);
    if (impact || kind==FC_CLASS_PLAYER_PROXY) g_ecx=player;
    else g_edi=player;
    if (!player) return 0;
    uint32_t slot=areasvc_byte(player+PC_PLAYER_INDEX);
    if (impact || kind==FC_CLASS_PLAYER_PROXY) g_edx=fc_frame_low8(g_edx,slot);
    uint32_t mark=areasvc_byte(g_eax+PC_FX_MODE)|(slot?16:8);
    g_ecx=fc_frame_low8(g_ecx,mark);
    fc_frame_test8(mark,mark);
    return 1;
}

void fc_guest_chainimpact(void) {
    uint32_t sp=g_esp,f=sp-80,packet=f+4;
    MEM32(f)=g_esi;
    g_esi=MEM32(sp+12);
    uint32_t previous=areasvc_byte(g_esi+PC_CHAIN_WALL_WAIT);
    FcChainWall wall=fc_chain_wall(previous);
    g_eax=fc_frame_low8(g_eax,wall.remaining);
    areasvc_store8(g_esi+PC_CHAIN_WALL_WAIT,g_eax);
    if (wall.issue) {
        uint32_t point=MEM32(sp+4);
        MEM32(packet)=MEM32(sp+8);
        /* Keep the last creation argument below the classification call. */
        MEM32(f-4)=0;
        uint32_t x=areasvc_word(point);
        MEM8(packet+73)=5;
        MEM32(packet+16)=x;
        g_edx=areasvc_word(g_esi+PC_AREA_SOURCE);
        MEM32(packet+20)=areasvc_word(point+4);
        g_ecx=areasvc_word(point+8);
        areasvc_store(PC_AREA_PENDING_SOURCE,g_edx);
        g_eax=areasvc_word(g_esi+PC_AREA_SOURCE);
        MEM32(packet+24)=g_ecx;
        MEM32(f-8)=g_eax;
        player_flags(FK_NARROW(FK_DEC,24),previous<<24,1u<<24,sp<76);
        areasvc_call(0x44be4a,FC_ENTRY(fc_guest_matches_player_impact),f-12,1);
        g_edx=fc_frame_low8(g_edx,areasvc_byte(g_esi+PC_AREA_IMPACT_EFFECT));
        g_ecx=packet;
        MEM32(f-8)=g_eax;
        MEM32(f-12)=packet;
        MEM32(f-16)=g_edx;
        MEM32(f-20)=0;
        areasvc_call(0x44be5e,FC_ENTRY(fc_guest_effectrequest),f-24,5);
        if (chain_prepare_mark(g_esi,1)) areasvc_store8(g_eax+PC_FX_MODE,g_ecx);
        areasvc_store(PC_AREA_PENDING_SOURCE,0);
        /* Even a failed creation consumes this attempt. */
        areasvc_store8(g_esi+PC_CHAIN_WALL_WAIT,FC_CHAIN_WALL_DELAY);
    }
    g_esi=MEM32(f);
    player_add(packet,76);
    g_esp=sp+4;
}

static void chain_return(uint32_t f) {
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    g_esp=g_ebp+8;
    g_ebp=MEM32(g_ebp);
}

/* The second wall measurement and the actor test spill the Y term.
   For an actor it replaces the tail projection in argument one. */
static void chain_distance_squared(uint32_t vector,uint32_t spill) {
    g_ecx=areasvc_square(vector);
    uint32_t y=areasvc_square(vector+4);
    if (spill) areasvc_store(spill,y);
    else g_esi=y;
    uint32_t z=areasvc_square(vector+8);
    if (spill) {
        g_edx=areasvc_word(spill);
        y=g_edx;
    } else g_edx=z&0xffff0000u;
    player_add(z+y,g_ecx);
    g_eax=z+y+g_ecx;
}

static uint32_t chain_scaled_radius(uint32_t leaf) {
    uint32_t radius=areasvc_i16(leaf+PC_LEAF_RADIUS);
    player_shift(radius<<4,(radius>>28)&1);
    return radius<<4;
}

static void chain_end_leaf(uint32_t leaf) {
    uint32_t status=areasvc_byte(leaf+PC_LEAF_FLAGS)|1;
    areasvc_store8(leaf+PC_LEAF_FLAGS,status);
    fc_frame_test8(status,status);
}

/* A single point still reports a wall impact when marked for removal.
   A multi-point chain ending before its head has different behavior. */
static void chain_single_point(uint32_t f) {
    uint32_t hit=g_ebp-56;
    g_edx=areasvc_word(g_ebp+12);
    g_ecx=hit;
    g_esi=g_edi+PC_LEAF_X;
    player_add(g_edx,PC_AREA_ORIGIN);
    g_edx+=PC_AREA_ORIGIN;
    AREASVC_INVOKE(f,0x44bda9,FC_ENTRY(fc_guest_gridwalk),g_edx,g_esi,hit,0,1);
    player_test(g_eax);
    if (!g_eax) return;

    uint32_t node=areasvc_word(g_ebp+12);
    if (areasvc_byte(node+PC_CHAIN_FLAGS)&FC_AREA_ENDING) chain_end_leaf(g_edi);
    else {
        uint32_t x=areasvc_word(hit);
        uint32_t y=areasvc_word(hit+4);
        areasvc_store(g_esi,x);
        g_ecx=areasvc_word(hit+8);
        areasvc_store(g_esi+4,y);
        areasvc_store(g_esi+8,g_ecx);
    }
    g_edx=chain_scaled_radius(g_edi);
    g_eax=hit;
    AREASVC_INVOKE(f,0x44bde6,FC_ENTRY(fc_guest_chainimpact),hit,g_edx,node);
}

/* Subtract the origin-to-head length from the origin-to-wall length.
   The same guest vector is reused for both measurements. */
static void chain_wall_distance(uint32_t f) {
    uint32_t hit=g_ebp-36,delta=g_ebp-124;
    uint32_t x=areasvc_word(hit);
    uint32_t origin_x=areasvc_word(g_esi);
    uint32_t y=areasvc_word(hit+4);
    uint32_t node=areasvc_word(g_ebp+12);
    areasvc_store(delta,x-origin_x);
    uint32_t origin_y=areasvc_word(node+PC_AREA_ORIGIN+4);
    uint32_t z=areasvc_word(hit+8);
    areasvc_store(delta+4,y-origin_y);
    areasvc_store(delta+8,z-areasvc_word(node+PC_AREA_ORIGIN+8));
    chain_distance_squared(delta,0);
    AREASVC_INVOKE(f,0x44b945,FC_ENTRY(fc_guest_sqrt_q16),g_eax);

    uint32_t origin=areasvc_word(g_ebp-40);
    g_esi=g_eax>>4;
    x=areasvc_word(g_edi+PC_LEAF_X);
    areasvc_store(delta,x-areasvc_word(origin));
    node=areasvc_word(g_ebp+12);
    y=areasvc_word(g_edi+PC_LEAF_Y);
    areasvc_store(delta+4,y-areasvc_word(node+PC_AREA_ORIGIN+4));
    z=areasvc_word(g_edi+PC_LEAF_Z);
    areasvc_store(delta+8,z-areasvc_word(node+PC_AREA_ORIGIN+8));
    chain_distance_squared(delta,g_ebp-40);
    AREASVC_INVOKE(f,0x44b9af,FC_ENTRY(fc_guest_sqrt_q16),g_eax);
    g_eax>>=4;
    g_esi-=g_eax;
}

static void chain_clip_head(uint32_t f) {
    g_ecx=areasvc_word(g_ebp+12);
    if (areasvc_byte(g_ecx+PC_CHAIN_FLAGS)&FC_AREA_ENDING) {
        chain_end_leaf(g_edi);
        return;
    }
    uint32_t hit=g_ebp-36;
    uint32_t x=areasvc_word(hit);
    uint32_t y=areasvc_word(hit+4);
    areasvc_store(g_edi+PC_LEAF_X,x);
    uint32_t z=areasvc_word(hit+8);
    areasvc_store(g_edi+PC_LEAF_Y,y);
    areasvc_store(g_edi+PC_LEAF_Z,z);
    g_eax=areasvc_word(g_edi+PC_LEAF_NEXT);
    MEM32(f-4)=g_ecx;
    g_edx=hit;
    chain_end_leaf(g_eax);
    g_ecx=chain_scaled_radius(g_edi);
    MEM32(f-8)=g_ecx;
    MEM32(f-12)=hit;
    areasvc_call(0x44b9f7,FC_ENTRY(fc_guest_chainimpact),f-16,3);
}

static void chain_clip_tail(uint32_t f) {
    uint32_t hit=g_ebp-36;
    g_eax=areasvc_word(g_ebp+8);
    g_edi=areasvc_word(g_eax+PC_RIBBON_FIRST_LEAF);
    while (g_edi && (int32_t)g_esi>=0) {
        g_ecx=areasvc_word(g_ebp+8);
        g_edi=areasvc_word(g_edi+PC_LEAF_NEXT);
        g_edx=areasvc_i16(g_ecx+PC_RIBBON_SPACING);
        g_esi-=g_edx;
    }
    player_test(g_edi);
    if (g_edi) {
        uint32_t next=areasvc_word(g_edi+PC_LEAF_NEXT);
        g_ebx=g_edi;
        if (next) {
            /* The impact uses the original head's radius. */
            g_ecx=areasvc_word(g_ebp-44);
            chain_end_leaf(next);
            uint32_t node=areasvc_word(g_ebp+12);
            g_edx=chain_scaled_radius(g_ecx);
            g_eax=hit;
            AREASVC_INVOKE(f,0x44ba49,FC_ENTRY(fc_guest_chainimpact),hit,g_edx,node);
        }
        g_ecx=areasvc_word(hit);
        player_add(g_edi,PC_LEAF_X);
        areasvc_store(g_edi+PC_LEAF_X,g_ecx);
        g_edx=areasvc_word(hit+4);
        areasvc_store(g_edi+PC_LEAF_Y,g_edx);
        g_eax=areasvc_word(hit+8);
        areasvc_store(g_edi+PC_LEAF_Z,g_eax);
    }
    g_edi=areasvc_word(g_ebp-44);
}

/* Return true if the clipped chain can proceed to the actor scan. */
static int chain_world_segment(uint32_t f) {
    g_edx=areasvc_word(g_ebp+12);
    g_eax=g_ebp-36;
    g_ecx=g_ebx+PC_LEAF_X;
    g_esi=g_edx+PC_AREA_ORIGIN;
    MEM32(f-4)=1;
    MEM32(f-8)=0;
    MEM32(f-12)=g_eax;
    MEM32(f-16)=g_ecx;
    MEM32(f-20)=g_esi;
    areasvc_store(g_ebp-40,g_esi);
    areasvc_call(0x44b8d9,FC_ENTRY(fc_guest_gridwalk),f-24,5);
    player_test(g_eax);
    if (!g_eax) return 1;
    chain_wall_distance(f);
    if ((int32_t)g_esi<0) {
        chain_clip_head(f);
        return 0;
    }
    chain_clip_tail(f);
    return 1;
}

/* Build the direction only for a live recipient with a different owner.
   Preserve the signed, per-axis rejection before normalization. */
static int chain_direction(uint32_t f) {
    g_ecx=areasvc_word(g_ebp-64);
    g_esi=areasvc_word(g_ecx);
    uint32_t identity=areasvc_half(g_esi+PC_ACTOR_NUMBER);
    if (identity==g_eax || (int32_t)areasvc_word(g_esi+PC_ACTOR_ID)<=0) return 0;
    uint32_t radius=areasvc_i16(g_esi+PC_AREA_ACTOR_RADIUS);
    radius+=areasvc_i16(g_ebx+PC_LEAF_RADIUS);
    uint32_t head=areasvc_word(g_ebp-44);
    uint32_t head_x=areasvc_word(head+PC_LEAF_X);
    g_edi=fc_area_radius_squared(radius);
    uint32_t x=areasvc_word(g_ebx+PC_LEAF_X)-head_x;
    uint32_t direction=g_ebp-12;
    areasvc_store(direction,x);
    uint32_t y=areasvc_word(g_ebx+PC_LEAF_Y);
    y-=areasvc_word(head+PC_LEAF_Y);
    areasvc_store(direction+4,y);
    uint32_t z=areasvc_word(g_ebx+PC_LEAF_Z);
    z-=areasvc_word(head+PC_LEAF_Z);
    areasvc_store(direction+8,z);
    if ((int32_t)fc_magnitude32(x)>=FC_CHAIN_AXIS_LIMIT) return 0;
    g_ecx=fc_magnitude32(areasvc_word(direction+4));
    if ((int32_t)g_ecx>=FC_CHAIN_AXIS_LIMIT) return 0;
    uint32_t magnitude=fc_magnitude32(z);
    if ((int32_t)magnitude>=FC_CHAIN_AXIS_LIMIT) return 0;
    g_eax=(uint32_t)((int32_t)z>>31);
    g_edx=direction;
    player_sub(magnitude,FC_CHAIN_AXIS_LIMIT);
    AREASVC_INVOKE(f,0x44bb4c,FC_ENTRY(fc_guest_normalize),direction);
    return 1;
}

static void chain_dot(uint32_t f,uint32_t site,uint32_t offset,uint32_t z,uint32_t origin_z) {
    g_eax=g_ebp-12;
    g_ecx=offset;
    g_edx=z-origin_z;
    player_sub(z,origin_z);
    MEM32(f-4)=g_eax;
    MEM32(f-8)=offset;
    areasvc_store(offset+8,g_edx);
    areasvc_call(site,FC_ENTRY(fc_guest_dot),f-12,2);
}

/* The point lies inside the segment. The saved first argument now stores
   the tail projection and is reread for every axis. */
static void chain_project_point(void) {
    uint32_t point=g_ebp-124,direction=g_ebp-12,offset=g_ebp-24;
    for (unsigned i=0;i<8;i+=4) {
        uint32_t component=areasvc_word(direction+i);
        uint32_t dot=areasvc_word(g_ebp+8);
        uint32_t coordinate=fc_fixed_product(component,dot)+areasvc_word(g_ebx+PC_LEAF_X+i);
        areasvc_store(point+i,coordinate);
    }
    uint32_t component=areasvc_word(direction+8);
    uint32_t dot=areasvc_word(g_ebp+8);
    g_eax=fc_fixed_product(component,dot)+areasvc_word(g_ebx+PC_LEAF_Z);
    uint32_t x=areasvc_word(point);
    areasvc_store(point+8,g_eax);
    areasvc_store(offset,areasvc_word(g_esi+PC_ACTOR_BOUND_CENTER)-x);
    g_ecx=areasvc_word(g_esi+PC_ACTOR_BOUND_CENTER+4);
    g_ecx-=areasvc_word(point+4);
    areasvc_store(offset+4,g_ecx);
    uint32_t z=areasvc_word(g_esi+PC_ACTOR_BOUND_CENTER+8);
    g_edx=z-g_eax;
    player_sub(z,g_eax);
    areasvc_store(offset+8,g_edx);
}

static int chain_nearest(uint32_t f) {
    if (!chain_direction(f)) return 0;
    uint32_t offset=g_ebp-24,point=g_ebp-124;
    uint32_t x=areasvc_word(g_esi+PC_ACTOR_BOUND_CENTER);
    areasvc_store(offset,x-areasvc_word(g_ebx+PC_LEAF_X));
    uint32_t y=areasvc_word(g_esi+PC_ACTOR_BOUND_CENTER+4);
    areasvc_store(offset+4,y-areasvc_word(g_ebx+PC_LEAF_Y));
    uint32_t z=areasvc_word(g_esi+PC_ACTOR_BOUND_CENTER+8);
    uint32_t tail_z=areasvc_word(g_ebx+PC_LEAF_Z);
    chain_dot(f,0x44bb7b,offset,z,tail_z);
    areasvc_store(g_ebp+8,g_eax);
    player_test(g_eax);
    if (fc_chain_uses_tail(g_eax)) {
        g_edx=areasvc_word(g_ebx+PC_LEAF_X);
        areasvc_store(point,g_edx);
        g_eax=areasvc_word(g_ebx+PC_LEAF_Y);
        areasvc_store(point+4,g_eax);
        g_ecx=areasvc_word(g_ebx+PC_LEAF_Z);
        areasvc_store(point+8,g_ecx);
        return 1;
    }

    /* A point on or behind the head is excluded. The tail itself counts. */
    uint32_t head=areasvc_word(g_ebp-44),behind=g_ebp-56;
    x=areasvc_word(g_esi+PC_ACTOR_BOUND_CENTER);
    x-=areasvc_word(head+PC_LEAF_X);
    y=areasvc_word(g_esi+PC_ACTOR_BOUND_CENTER+4);
    areasvc_store(behind,x);
    y-=areasvc_word(head+PC_LEAF_Y);
    z=areasvc_word(g_esi+PC_ACTOR_BOUND_CENTER+8);
    areasvc_store(behind+4,y);
    uint32_t head_z=areasvc_word(head+PC_LEAF_Z);
    chain_dot(f,0x44bbcd,behind,z,head_z);
    if (!fc_chain_past_head(g_eax)) return 0;
    chain_project_point();
    return 1;
}

static int chain_new_contact(uint32_t f) {
    chain_distance_squared(g_ebp-24,g_ebp+8);
    if (!areasvc_contact(g_eax,g_edi)) return 0;
    g_edi=areasvc_word(g_ebp+12);
    AREASVC_INVOKE(f,0x44bc86,FC_ENTRY(fc_guest_chaintarget),g_edi,g_esi);
    fc_frame_test8(g_eax,g_eax);
    return !(uint8_t)g_eax;
}

static void chain_contact(uint32_t f) {
    uint32_t packet=g_ebp-152,effect=g_ebp-140;
    uint32_t power=areasvc_half(g_edi+PC_AREA_AMOUNT);
    uint32_t tag=areasvc_byte(g_edi+PC_CHAIN_IMPACT_KIND);
    g_edx=areasvc_word(g_ebp-60);
    areasvc_store16(packet+PC_IMPACT_AMOUNT,power);
    g_ecx=packet;
    MEM32(f-4)=0;
    areasvc_store8(packet+PC_IMPACT_KIND,tag);
    g_eax=areasvc_word(g_edi+PC_AREA_SOURCE);
    MEM32(f-8)=packet;
    MEM32(f-12)=g_esi;
    MEM32(f-16)=FC_HIT_IMPACT;
    areasvc_store(packet,g_edx);
    areasvc_store(packet+PC_PACKET_SOURCE,g_eax);
    areasvc_callback(0x44bcc8,g_esi+PC_ACTOR_METHOD,f-20,4);

    /* A recipient can alter the chain. Resolve the owner again and keep
       the trailing zero live across classification. */
    g_eax=areasvc_word(g_edi+PC_AREA_SOURCE);
    areasvc_store8(effect+73,5);
    uint32_t radius=areasvc_i16(g_ebx+PC_LEAF_RADIUS);
    areasvc_store(PC_AREA_PENDING_SOURCE,g_eax);
    g_ecx=areasvc_word(g_edi+PC_AREA_SOURCE);
    g_edx=radius<<4;
    player_shift(g_edx,(radius>>28)&1);
    MEM32(f-4)=0;
    MEM32(f-8)=g_ecx;
    areasvc_store(effect,g_edx);
    areasvc_call(0x44bced,FC_ENTRY(fc_guest_matches_player_impact),f-12,1);
    g_edx=effect;
    MEM32(f-8)=g_eax;
    g_eax=fc_frame_low8(g_eax,areasvc_byte(g_edi+PC_AREA_IMPACT_EFFECT));
    MEM32(f-12)=effect;
    MEM32(f-16)=g_eax;
    MEM32(f-20)=0;
    areasvc_call(0x44bd03,FC_ENTRY(fc_guest_effectrequest),f-24,5);
}

static int chain_scan_begin(void) {
    g_ecx=areasvc_word(g_ebp+12);
    uint32_t state=areasvc_byte(g_ecx+PC_CHAIN_FLAGS);
    fc_frame_test8(state,FC_AREA_SKIP_CONTACT);
    if (state&FC_AREA_SKIP_CONTACT) return 0;
    player_sub(g_edi,g_ebx);
    if (g_edi==g_ebx) return 0;
    g_eax=areasvc_word(PC_ACTIVE_COUNT);
    areasvc_store(g_ebp-40,0);
    player_test(g_eax);
    if ((int32_t)g_eax<=0) return 0;
    areasvc_store(g_ebp-64,PC_ACTIVE_SLOTS);
    return 1;
}

static void chain_source_identity(void) {
    g_edx=areasvc_word(g_ebp+12);
    g_ecx=areasvc_word(g_edx+PC_AREA_SOURCE);
    player_test(0);
    if (g_ecx) {
        g_eax=areasvc_half(g_ecx+PC_ACTOR_NUMBER);
        areasvc_store(g_ebp-60,g_eax);
    } else {
        areasvc_store(g_ebp-60,UINT32_MAX);
        g_eax=areasvc_word(g_ebp-60);
    }
}

static int chain_advance(void) {
    g_eax=areasvc_word(g_ebp-40);
    g_edx=areasvc_word(g_ebp-64);
    g_ecx=areasvc_word(PC_ACTIVE_COUNT);
    ++g_eax;
    g_edx+=4;
    player_sub(g_eax,g_ecx);
    areasvc_store(g_ebp-40,g_eax);
    areasvc_store(g_ebp-64,g_edx);
    return (int32_t)g_eax<(int32_t)g_ecx;
}

/* Each continuation resumes the current candidate exactly once. All
   subsequent candidates reload the source and selected actor independently. */
enum AreaChainStage { AREA_CHAIN_BEGIN, AREA_CHAIN_SOURCE, AREA_CHAIN_CANDIDATE, AREA_CHAIN_DISTANCE, AREA_CHAIN_MARK };
static void chain_scan(uint32_t f,enum AreaChainStage stage) {
    if (stage==AREA_CHAIN_BEGIN && !chain_scan_begin()) {
        chain_return(f);
        return;
    }
    do {
        if (stage<=AREA_CHAIN_SOURCE) chain_source_identity();
        if (stage==AREA_CHAIN_MARK) {
            areasvc_store8(g_eax+PC_FX_MODE,g_ecx);
            areasvc_store(PC_AREA_PENDING_SOURCE,0);
        } else if ((stage==AREA_CHAIN_DISTANCE || chain_nearest(f)) && chain_new_contact(f)) {
            chain_contact(f);
            if (chain_prepare_mark(g_edi,0)) areasvc_store8(g_eax+PC_FX_MODE,g_ecx);
            areasvc_store(PC_AREA_PENDING_SOURCE,0);
        }
        stage=AREA_CHAIN_SOURCE;
    } while (chain_advance());
    chain_return(f);
}

void fc_guest_chainstep(void) {
    uint32_t sp=g_esp,f=sp-168;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    g_eax=areasvc_word(g_ebp+8);
    MEM32(f+8)=g_ebx;
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    g_esp=f;
    g_ecx=areasvc_word(g_eax+PC_FX_DEFINITION);
    uint32_t kind=areasvc_byte(g_ecx+PC_FX_DEF_KIND);
    fc_frame_cmp8(kind,FC_AREA_RIBBON);
    if (kind!=FC_AREA_RIBBON) {
        chain_return(f);
        return;
    }
    g_edi=areasvc_word(g_eax+PC_RIBBON_FIRST_LEAF);
    player_test(g_edi);
    areasvc_store(g_ebp-44,g_edi);
    g_ebx=g_edi;
    if (!g_edi) {
        chain_return(f);
        return;
    }
    while ((g_eax=areasvc_word(g_ebx+PC_LEAF_NEXT))!=0) g_ebx=g_eax;
    uint32_t next=areasvc_word(g_edi+PC_LEAF_NEXT);
    player_sub(next,0);
    if (!next) chain_single_point(f);
    else if (!chain_world_segment(f)) {
        chain_return(f);
        return;
    }
    chain_scan(f,AREA_CHAIN_BEGIN);
}

void fc_guest_resume_chainstep_0(void) { chain_scan(g_esp,AREA_CHAIN_BEGIN); }
void fc_guest_resume_chainstep_1(void) { chain_scan(g_esp,AREA_CHAIN_SOURCE); }
void fc_guest_resume_chainstep_2(void) { chain_scan(g_esp,AREA_CHAIN_CANDIDATE); }
void fc_guest_resume_chainstep_3(void) { chain_scan(g_esp,AREA_CHAIN_DISTANCE); }
void fc_guest_resume_chainstep_4(void) { chain_scan(g_esp,AREA_CHAIN_MARK); }

/* Vehicle navigation and route publication on the PC game clock. */
#include "native_route_policy.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "rewrite_route_layout.h"
#include "math/native_vector.h"
#include "core/abi/rewrite_simulation_frame.h"

static inline void nav_half(uint32_t p,uint32_t v) { sim_write(p,v,2); }
static inline void nav_store(uint32_t p,uint32_t v) { sim_write(p,v,4); }

void fc_guest_routenode(void) {
    uint32_t sp=g_esp;
    g_ecx=MEM32(sp+4);
    uint32_t position=MEM32(sp+8);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    g_edx=sim_i16(g_ecx+PC_ROUTE_COUNT);
    uint32_t x=fc_shift_signed(sim_word(position),8);
    MEM32(sp-12)=g_edi;
    uint32_t z=fc_shift_signed(sim_word(position+8),8);
    g_esp=sp+4;
    if ((int32_t)g_edx>0) {
        g_ecx=pc_route_node(g_ecx,0)+PC_NODE_Z;
        for (uint32_t i=0;i<g_edx;i++,g_ecx+=PC_NODE_BYTES) {
            if (sim_i16(g_ecx-(PC_NODE_Z-PC_NODE_X))==x && sim_i16(g_ecx)==z) {
                g_eax=i;
                player_sub(z,z);
                return;
            }
        }
    }
    player_test(g_eax=0xffffffffu);
}

/* The heading may be locked independently of the three position
 * corrections. Angular and positional channels use different weights. */
static void corner_sample(uint32_t sp,int bank) {
    uint32_t state=g_ecx;
    uint32_t extent=g_esi,distance=g_ebx;
    if (bank) {
        uint32_t amount=sim_i16(state+PC_ROUTE_BANK)<<16;
        MEM32(sp+8)=amount;
        uint32_t scaled=fc_fixed_product(MEM32(sp+4),amount);
        g_edx=scaled&0xffff0000u;
        g_eax=(scaled>>16)&4095;
        nav_half(state+PC_ROUTE_BANK_AMOUNT,g_eax);
    }
    uint32_t yaw=sim_i16(state+PC_ROUTE_YAW_CHANGE);
    g_eax=fc_frame_low16(g_eax,yaw);
    if (yaw) {
        if (!(sim_word(state+PC_ROUTE_FLAGS)&FC_ROUTE_LOCK_YAW)) {
            uint32_t offset=fc_route_heading(yaw,sim_i16(state+PC_ROUTE_TURN_SCALE),extent+distance);
            nav_half(state+PC_ROUTE_YAW,(offset+sim_i16(state+PC_ROUTE_START_YAW))&4095);
        }
        uint32_t weight=fc_route_weight(fc_route_gap(extent,distance),sim_i16(state+PC_ROUTE_TURN_SCALE));
        MEM32(sp+4)=weight;
        uint32_t actor=MEM32(sp+12);
        for (unsigned i=0;i<3;i++) {
            uint32_t axis=sim_i16(state+PC_ROUTE_BLEND+2*i)<<8;
            MEM32(sp+8)=axis;
            g_eax=fc_fixed_product(weight,axis);
            g_edx=g_eax&0xffff0000u;
            uint32_t p=actor+PC_ACTOR_X+4*i;
            nav_store(p,sim_word(p)+g_eax);
        }
    }
    if (sim_read(state+PC_ROUTE_PITCH_CHANGE,2)) {
        uint32_t scale=sim_i16(state+PC_ROUTE_TURN_SCALE)<<10;
        uint32_t factor=fc_fixed_product(scale,fc_shift_signed(extent+distance,1));
        MEM32(sp+4)=factor;
        uint32_t pitch=sim_i16(state+PC_ROUTE_PITCH_CHANGE)<<16;
        MEM32(sp+8)=pitch;
        uint32_t scaled=fc_fixed_product(factor,pitch);
        g_eax=fc_shift_signed(scaled,16);
        uint32_t value=fc_frame_low16(scaled,sim_read(state+PC_ROUTE_START_PITCH,2)+g_eax);
        player_flags(FK_TEST,value,4095,0);
        g_edx=value&4095;
        nav_half(state+PC_ROUTE_PITCH,g_edx);
    } else player_flags(FK_NARROW(FK_CMP,16),0,0,0);
    g_edi=MEM32(sp-20);
    g_esi=MEM32(sp-16);
    g_ebx=MEM32(sp-12);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_resume_routecorner_0(void) { corner_sample(g_esp+20,1); }

void fc_guest_routecorner(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    MEM32(sp-8)=g_ecx;
    g_ecx=MEM32(sp+4);
    MEM32(sp-12)=g_ebx;
    g_ebx=MEM32(sp+8);
    MEM32(sp-16)=g_esi;
    g_esi=sim_i16(g_ecx+PC_ROUTE_TURN_EXTENT)<<8;
    uint32_t bank=sim_read(g_ecx+PC_ROUTE_BANK,2);
    MEM32(sp-20)=g_edi;
    if (bank && (sim_word(g_ecx+PC_ROUTE_FLAGS)&FC_ROUTE_TURN)) {
        uint32_t gap=fc_route_gap(g_esi,g_ebx);
        FcRouteRatio fraction=fc_route_fraction(gap,g_esi);
        if ((int32_t)gap<=0) MEM32(sp-8)=0u-gap;
        MEM32(sp+4)=fraction.ratio;
        corner_sample(sp,1);
    } else corner_sample(sp,0);
}

static void route_ascend(uint32_t sp) {
    uint32_t state=g_esi;
    uint32_t length=sim_i16(state+PC_ROUTE_LENGTH);
    g_ebx=MEM32(sp+12);
    uint32_t progress=sim_word(state+PC_ROUTE_PROGRESS);
    uint32_t y=sim_word(g_ebx+PC_ACTOR_Y);
    uint32_t factor=fc_route_ascent(length,progress);
    MEM32(sp+12)=factor;
    uint32_t rise=sim_i16(state+PC_ROUTE_DY)<<8;
    MEM32(sp+4)=rise;
    g_edx=sim_i16(state+PC_ROUTE_Y)<<4;
    uint32_t target=((sim_i16(state+PC_ROUTE_HEIGHT)+g_edx)<<4)+fc_fixed_product(factor,rise);
    if ((int32_t)y<(int32_t)target) y+=fc_shift_signed(sim_i16(state+PC_ROUTE_SPEED)*MEM32(sp+8),1);
    g_eax=1;
    if ((int32_t)y<(int32_t)target) {
        g_ecx=target;
        player_sub(y,target);
        nav_store(g_ebx+PC_ACTOR_Y,y);
    } else {
        /* Completion signals the controller. It does not publish an
         * overshoot or even snap the actor to the requested altitude. */
        uint32_t flags=sim_word(state+PC_ROUTE_FLAGS);
        nav_half(state+PC_ROUTE_TIMER,0);
        player_flags(FK_TEST,flags,~(uint32_t)FC_ROUTE_ASCEND,0);
        g_ecx=flags&~(uint32_t)FC_ROUTE_ASCEND;
        nav_store(state+PC_ROUTE_FLAGS,g_ecx);
        g_ecx=fc_frame_low16(g_ecx,sim_read(state+PC_ROUTE_SPEED,2));
        nav_half(state+PC_ROUTE_TARGET_SPEED,g_ecx);
        nav_store(g_ebx+PC_VEHICLE_SPEED,1);
    }
}

static void route_descend(uint32_t sp) {
    g_edi=MEM32(sp+12);
    MEM32(sp-20)=0xffffffffu;
    g_ebx=sim_word(g_edi+PC_ACTOR_Y);
    g_edx=g_edi+PC_ACTOR_X;
    MEM32(sp-24)=g_edx;
    sim_call(0x441586,FC_ENTRY(fc_guest_floorshift),sp-28,2);
    g_ecx=sim_word(g_edi+PC_ACTOR_MODEL);
    if (g_ecx) {
        /* Place the bottom of the current pose's first box at floor height.
           Each box unit spans 16 world units. */
        uint32_t pose=sim_i16(g_edi+PC_ACTOR_MODEL+PC_SHAPE_FRAME);
        uint32_t boxes=sim_word(g_ecx+PC_MODEL_CONTACT_BOXES);
        uint32_t box=pc_contact_boxes(boxes,pose);
        uint32_t center_y=g_edx=sim_i16(box+PC_BOX_CENTER+2);
        uint32_t extent_y=sim_i16(box+PC_BOX_EXTENT+2);
        g_ecx=(extent_y-center_y)<<4;
        g_eax+=g_ecx;
    }
    if ((int32_t)g_ebx>(int32_t)g_eax) {
        g_edx=fc_shift_signed(sim_i16(g_esi+PC_ROUTE_SPEED)*MEM32(sp+8),1);
        g_ebx-=g_edx;
    }
    player_sub(g_ebx,g_eax);
    if ((int32_t)g_ebx<=(int32_t)g_eax) {
        g_ebx=g_eax;
        g_eax=sim_word(g_esi+PC_ROUTE_FLAGS)|FC_ROUTE_ASCEND;
        player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,g_eax<<24,0);
        nav_store(g_esi+PC_ROUTE_FLAGS,g_eax);
    }
    nav_store(g_edi+PC_ACTOR_Y,g_ebx);
    g_eax=(g_eax&~255u)|1;
}

void fc_guest_routerise(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    MEM32(sp-8)=g_ebx;
    MEM32(sp-12)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-16)=g_edi;
    g_eax=sim_word(g_esi+PC_ROUTE_FLAGS);
    g_ecx=g_eax&FC_ROUTE_STOP;
    enum FcRouteMotion motion=fc_route_motion(g_eax);
    if (motion==FC_ROUTE_RISING) route_ascend(sp);
    else if (motion==FC_ROUTE_DESCENDING) {
        player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,16u<<24,0);
        route_descend(sp);
    } else {
        player_flags(FK_NARROW(FK_TEST,24),0,0,0);
        g_eax&=~255u;
    }
    g_edi=MEM32(sp-16);
    g_esi=MEM32(sp-12);
    g_ebx=MEM32(sp-8);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

#ifndef FC_CLASSIFIER
#define FC_CLASSIFIER(p) ((void)0)
#endif
/* Four directed links are scored in file order. Ties are settled in
 * reverse order with a new draw for each equal candidate. The older
 * history entry (-1) is still a legal fallback, even if blocked. */
enum { N_GRAPH=16, N_SCORES=20, N_LINKS=36, N_MODE=56, N_INDEX=60, N_SOURCE=64 };
enum RoutePhase {
    OPEN_LINKS, CHECK_LINK, DRAW_SCORE, USE_NODE, USE_ACTOR, PROJECT, UNUSED, APPLY_LOAD, NEXT_LINK
};

/* A positive threshold can turn this junction into a random choice.
 * The same thing happens on a failed actor search. Modes 6 and 14 name
 * a target node and bypass the actor search altogether. */
static void resolve_route_mode(uint32_t f) {
    g_edi=fc_route_mode(sim_word(g_ebx+PC_ROUTE_FLAGS));
    MEM32(f+N_MODE)=g_edi;
    g_esi=0;
    if (!g_edi) return;
    uint32_t threshold=sim_read(g_ebx+PC_ROUTE_DRAW_THRESHOLD,2);
    if ((int16_t)threshold>0) {
        player_flags(FK_NARROW(FK_CMP,16),threshold<<16,0,0);
        sim_call(0x440f96,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
        g_eax&=4095;
        if ((int32_t)g_eax<(int32_t)sim_i16(g_ebx+PC_ROUTE_DRAW_THRESHOLD)) {
            MEM32(f+N_MODE)=0;
            return;
        }
    }
    g_ebp=fc_route_selector(g_edi);
    if (g_ebp==FC_ROUTE_NODE_SELECTOR) return;
    g_eax=sim_word(g_ebx+PC_ROUTE_TARGET);
    g_edi=MEM32(f+N_INDEX);
    if (g_eax) {
        g_ecx=sim_word(g_ebx+PC_ROUTE_TARGET_ID);
        g_edx=sim_word(g_eax+PC_ACTOR_ID);
        if (g_ecx==g_edx) {
            /* The range call is observable. Both possible outcomes
             * clear a matching cache. A mismatched identity survives. */
            uint32_t radius=sim_i16(g_ebx+PC_ROUTE_RANGE);
            g_edx=radius<<4;
            player_shift(g_edx,(radius>>28)&1);
            MEM32(f-4)=0xffff0000u;
            MEM32(f-8)=g_edx;
            MEM32(f-12)=g_eax;
            MEM32(f-16)=g_edi;
            sim_call(0x440fe2,FC_ENTRY(fc_guest_lock_range),f-20,4);
            nav_store(g_ebx+PC_ROUTE_TARGET,0);
        }
    }
    if (!sim_word(g_ebx+PC_ROUTE_TARGET)) {
        uint32_t radius=sim_i16(g_ebx+PC_ROUTE_RANGE);
        g_ecx=sim_i16(g_ebx+PC_ROUTE_SELECTOR);
        g_eax=radius<<4;
        player_shift(g_eax,(radius>>28)&1);
        MEM32(f-4)=0;
        MEM32(f-8)=0xffff0000u;
        MEM32(f-12)=g_eax;
        MEM32(f-16)=1;
        MEM32(f-20)=g_ecx;
        MEM32(f-24)=g_ebp;
        MEM32(f-28)=g_edi;
        sim_call(0x441010,FC_ENTRY(fc_guest_selectactor),f-32,7);
        nav_store(g_ebx+PC_ROUTE_TARGET,g_eax);
        if (g_eax) {
            g_edx=sim_word(g_eax+PC_ACTOR_ID);
            nav_store(g_ebx+PC_ROUTE_TARGET_ID,g_edx);
        } else MEM32(f+N_MODE)=0;
    }
}

static void route_open_links(uint32_t f) {
    uint32_t junction=MEM32(f+N_SOURCE);
    g_ecx=sim_word(g_ebx+PC_ROUTE_GRAPH);
    MEM32(f+N_GRAPH)=g_ecx;
    MEM32(f+N_INDEX)=g_esi;
    g_edi=pc_route_node(g_ecx,junction);
    MEM32(f+N_SOURCE)=g_edi;
    uint32_t packed=sim_word(g_edi+PC_NODE_LINKS);
    uint32_t tail=sim_read(g_edi+PC_NODE_TAIL,2);
    FcRouteExits exits=fc_route_exits(packed,tail);
    for (unsigned i=0;i<FC_ROUTE_EXITS;i++) MEM32(f+N_LINKS+i*4)=exits.node[i];
    g_edx=exits.node[1];
}

/* Look back before testing the gate. The immediate return loses outright
   and the older node remains a last resort, even when closed. A vehicle
   allowed to return subjects both nodes to the ordinary gate test. */
static enum FcRouteScore route_admission(uint32_t route,uint32_t graph,uint32_t candidate) {
    if (candidate==FC_NODE_UNUSED) return FC_ROUTE_UNUSED;
    for (unsigned age=0;age<2;age++) {
        uint32_t previous=g_edx=sim_i16(route+PC_ROUTE_PREVIOUS+2*age);
        if (candidate!=previous) continue;
        uint8_t flags=sim_read(route+PC_ROUTE_FLAGS,1);
        enum FcRouteScore score=fc_route_revisit(age,flags);
        if (score!=FC_ROUTE_EVALUATE) return score;
    }
    /* Preserve the candidate record for the traffic read after scoring. */
    g_ebp=pc_route_node(graph,candidate);
    uint8_t flags=sim_read(g_ebp+PC_NODE_LINKS,1);
    g_eax=(candidate*3&~255u)|flags;
    return flags&FC_NODE_CLOSED?FC_ROUTE_BLOCKED:FC_ROUTE_EVALUATE;
}

static enum FcRouteMethod route_scoring_method(uint32_t f) {
    g_eax=MEM32(f+N_MODE);
    if (g_eax>FC_ROUTE_LAST_MODE) return FC_ROUTE_DISABLED;
    FC_CLASSIFIER(0x441250+g_eax);
    g_edx=fc_route_policy(g_eax);
    FC_SWITCH(0x441238+4*g_edx);
    return fc_route_method(g_edx);
}

/* Closed links consume no score draw. A busy link still competes.
   Its traffic is sampled only after the draw or projection returns. */
static enum RoutePhase route_score_phase(uint32_t f) {
    uint32_t candidate=g_eax=MEM32(f+N_LINKS+g_esi);
    enum FcRouteScore admission=route_admission(g_ebx,g_ecx,candidate);
    if (admission!=FC_ROUTE_EVALUATE) {
        MEM32(f+N_SCORES+g_esi)=admission;
        return NEXT_LINK;
    }
    switch (route_scoring_method(f)) {
    case FC_ROUTE_DRAW:
        player_test(0);
        return DRAW_SCORE;
    case FC_ROUTE_TO_NODE: return USE_NODE;
    case FC_ROUTE_TO_ACTOR: return USE_ACTOR;
    default: return UNUSED;
    }
}

static void route_direction(uint32_t f,enum RoutePhase phase) {
    if (phase==USE_NODE) {
        uint32_t target=pc_route_node(g_ecx,sim_i16(g_ebx+PC_ROUTE_SELECTOR));
        g_esi=sim_i16(g_edi+PC_NODE_X);
        g_edi=sim_i16(g_edi+PC_NODE_Z);
        g_edx=sim_i16(target+PC_NODE_Z);
        g_ecx=sim_i16(target+PC_NODE_X)-g_esi;
    } else if (phase==USE_ACTOR) {
        uint32_t actor=sim_word(g_ebx+PC_ROUTE_TARGET);
        g_esi=sim_i16(g_edi+PC_NODE_X);
        g_ecx=fc_shift_signed(sim_word(actor+PC_ACTOR_X),8)-g_esi;
        g_edx=fc_shift_signed(sim_word(actor+PC_ACTOR_Z),8);
        g_edi=sim_i16(g_edi+PC_NODE_Z);
    }
    uint32_t x=sim_i16(g_ebp+PC_NODE_X)-g_esi;
    g_edx-=g_edi;
    uint32_t z=sim_i16(g_ebp+PC_NODE_Z)-g_edi;
    uint32_t dx=g_ecx;
    g_ecx=MEM32(f+N_MODE);
    uint32_t dot=fc_route_projection(x,z,dx,g_edx,g_ecx);
    int negative=(int32_t)dot<0;
    if (negative) player_sub(0,dot);
    else player_test(dot);
    g_eax=negative?0u-dot:dot;
    MEM32(f-4)=g_eax;
    sim_call(negative?0x441179:0x441193,FC_ENTRY(fc_guest_exponent),f-8,1);
    g_esi=MEM32(f+N_INDEX);
    g_edi=MEM32(f+N_SOURCE);
    g_edx=fc_route_direction_score(negative,g_eax);
}

/* Links were unpacked once. Read each score only when it is offered,
 * since a preceding tie draw can change a later score. */
static FcRouteOffer route_offer(void *frame,unsigned k) {
    uint32_t f=*(uint32_t *)frame;
    g_edi=k;
    g_ebp=f+N_SCORES+k*4;
    g_esi=sim_word(g_ebp);
    return (FcRouteOffer){(int32_t)g_esi,(int32_t)g_ebx};
}
static uint32_t route_tie(void *frame) {
    uint32_t f=*(uint32_t *)frame;
    player_sub(g_esi,g_ebx);
    sim_call(0x4411f9,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    return g_eax;
}
static void route_leader(void *frame,unsigned k) {
    uint32_t f=*(uint32_t *)frame;
    g_ebx=g_esi;
    MEM32(f+N_MODE)=k;
}

static void route_best(uint32_t f) {
    g_ebx=FC_ROUTE_UNUSED;
    MEM32(f+N_MODE)=UINT32_MAX;
    FcRouteBallot ballot={&f,route_offer,route_tie,route_leader};
    fc_route_rank(&ballot);
    uint32_t which=MEM32(f+N_MODE);
    g_eax=which==UINT32_MAX?(uint32_t)FC_ROUTE_NO_SUCCESSOR:MEM32(f+N_LINKS+which*4);
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebp=MEM32(f+8);
    g_ebx=MEM32(f+12);
    player_add(f+16,36);
    g_esp=f+56;
}

/* A resumed link can already have a direction or score. Do exactly the
   remaining work before advancing to the next link in file order. */
static void route_score_link(uint32_t f,enum RoutePhase phase) {
    if (phase==CHECK_LINK) phase=route_score_phase(f);
    if (phase==NEXT_LINK) return;
    if (phase==DRAW_SCORE) {
        sim_call(0x441101,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
        g_edx=g_eax&65535;
    } else if (phase==UNUSED) g_edx=FC_ROUTE_UNUSED;
    else if (phase!=APPLY_LOAD) route_direction(f,phase);
    uint32_t score=g_edx;
    uint8_t traffic=sim_read(g_ebp+PC_NODE_TAIL,1);
    g_edx=fc_route_load(score,traffic);
    g_ecx=MEM32(f+N_GRAPH);
    MEM32(f+N_SCORES+g_esi)=g_edx;
}

static void route_choose(uint32_t f,enum RoutePhase phase) {
    if (phase==OPEN_LINKS) {
        route_open_links(f);
        phase=CHECK_LINK;
    }
    do {
        route_score_link(f,phase);
        g_esi+=4;
        MEM32(f+N_INDEX)=g_esi;
        phase=CHECK_LINK;
    } while (g_esi<4*FC_ROUTE_EXITS);
    /* Only now visit the scores in reverse and break ties. */
    route_best(f);
}

void fc_guest_routepick(void) {
    uint32_t f=g_esp-52;
    MEM32(f+12)=g_ebx;
    g_ebx=MEM32(f+N_MODE);
    MEM32(f+8)=g_ebp;
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    resolve_route_mode(f);
    route_choose(f,OPEN_LINKS);
}

#define ROUTE_CUT(n,phase) \
    void fc_guest_resume_routepick_##n(void) { route_choose(g_esp,phase); }
ROUTE_CUT(0,OPEN_LINKS)
ROUTE_CUT(1,CHECK_LINK)
ROUTE_CUT(2,DRAW_SCORE)
ROUTE_CUT(3,USE_NODE)
ROUTE_CUT(4,USE_ACTOR)
ROUTE_CUT(5,PROJECT)
ROUTE_CUT(6,UNUSED)
ROUTE_CUT(7,APPLY_LOAD)
ROUTE_CUT(8,NEXT_LINK)
#undef ROUTE_CUT

/* Entering a new segment selects the following node once. Prepare
 * the adjacent tangents even if the facing is locked. */
static void route_step_vector(uint32_t sp) {
    uint32_t state=g_esi,end=pc_route_node(g_edi,(uint32_t)(int16_t)g_eax);
    uint32_t dx=sim_read(end+PC_NODE_X,2);
    dx-=sim_read(state+PC_ROUTE_X,2);
    dx-=sim_read(state+PC_ROUTE_DX,2);
    g_edi=state+PC_ROUTE_NEXT_X;
    MEM32(sp-20)=g_edi;
    nav_half(state+PC_ROUTE_NEXT_DX,dx);
    uint32_t dy=sim_read(end+PC_NODE_Y,2);
    dy-=sim_read(state+PC_ROUTE_Y,2);
    dy-=sim_read(state+PC_ROUTE_DY,2);
    nav_half(state+PC_ROUTE_NEXT_DY,dy);
    uint32_t dz=sim_read(end+PC_NODE_Z,2);
    dz-=sim_read(state+PC_ROUTE_Z,2);
    g_ecx=(uint32_t)(int16_t)dx<<8;
    nav_store(g_edi,g_ecx);
    dz-=sim_read(state+PC_ROUTE_DZ,2);
    nav_half(state+PC_ROUTE_NEXT_DZ,dz);
    g_edx=(uint32_t)(int16_t)dy<<8;
    nav_store(state+PC_ROUTE_NEXT_Y,g_edx);
    g_eax=(uint32_t)(int16_t)dz<<8;
    player_shift(g_eax,g_eax>>31);
    nav_store(state+PC_ROUTE_NEXT_Z,g_eax);
    sim_call(0x4409a5,FC_ENTRY(fc_guest_length),sp-24,1);
    nav_half(state+PC_ROUTE_NEXT_LENGTH,fc_shift_signed(g_eax,8));
    g_ecx=fc_shift_signed(g_eax,1);
    player_shift(g_ecx,g_eax&1);
    g_edx=g_ecx?0x80000000u%g_ecx:0;
    g_eax=g_ecx?0x80000000u/g_ecx:0;
    MEM32(sp-20)=g_edi;
    MEM32(sp-24)=g_eax;
    sim_call(0x4409c5,FC_ENTRY(fc_guest_scale_xyz),sp-28,2);
}

static int route_step_angles(uint32_t sp) {
    uint32_t state=g_esi;
    g_eax=fc_frame_low16(g_eax,sim_read(state+PC_ROUTE_NEXT,2));
    int reverse=(uint16_t)g_eax==sim_read(state+PC_ROUTE_PREVIOUS,2);
    /* Reversing loads the full turn state. Its high word stays live
     * when the old heading replaces just the low half. */
    if (reverse) g_eax=sim_word(state+PC_ROUTE_FLAGS);
    if (!reverse || !(g_eax&FC_ROUTE_REVERSE)) {
        g_eax=fc_frame_low16(g_eax,sim_read(state+PC_ROUTE_NEXT_YAW,2));
        uint32_t previous=sim_read(state+PC_ROUTE_YAW,2);
        if (previous==(uint16_t)g_eax)
            player_flags(FK_NARROW(FK_CMP,16),previous<<16,previous<<16,0);
        else {
            uint32_t flags=sim_word(state+PC_ROUTE_FLAGS);
            player_flags(FK_NARROW(FK_TEST,24),(flags&0xff00)<<16,16u<<24,0);
            if (!(flags&FC_ROUTE_LOCK_YAW)) nav_half(state+PC_ROUTE_YAW,g_eax);
        }
        g_ecx=sim_word(g_edi);
        g_edx=sim_word(state+PC_ROUTE_NEXT_Z);
        MEM32(sp-20)=g_ecx;
        MEM32(sp-24)=g_edx;
        sim_call(0x4409fc,FC_ENTRY(fc_guest_heading),sp-28,2);
        nav_half(state+PC_ROUTE_NEXT_YAW,fc_shift_signed(g_eax,12)&4095);
    }
    uint32_t x=sim_word(g_edi);
    FcRouteFlat flat=fc_route_flat(x,sim_word(state+PC_ROUTE_NEXT_Z),0);
    g_edi=flat.angle;
    g_ecx=sim_word(state+PC_ROUTE_NEXT_Y);
    g_edx=flat.first;
    g_eax=flat.length;
    MEM32(sp-20)=g_ecx;
    MEM32(sp-24)=g_eax;
    player_add(g_eax-g_edi,g_edi);
    sim_call(0x440a64,FC_ENTRY(fc_guest_heading),sp-28,2);
    g_ecx=sim_word(state+PC_ROUTE_FLAGS)&~(uint32_t)FC_ROUTE_TURN;
    g_eax=(0u-fc_shift_signed(g_eax,12))&4095;
    g_edx=g_ecx&FC_ROUTE_ENABLE_BANK;
    nav_half(state+PC_ROUTE_NEXT_PITCH,g_eax);
    nav_store(state+PC_ROUTE_FLAGS,g_ecx);
    MEM32(sp+4)=g_edx;
    if (g_edx) {
        nav_half(state+PC_ROUTE_BANK_AMOUNT,0);
        nav_half(state+PC_ROUTE_BANK,0);
    }
    /* Read the approach argument after the heading calls. */
    g_edx=(uint8_t)MEM32(sp+12);
    return g_edx!=0;
}

static void route_step_snap(uint32_t sp) {
    uint32_t state=g_esi;
    if (!(g_ecx&FC_ROUTE_LOCK_PITCH)) {
        player_flags(FK_NARROW(FK_TEST,24),(g_ecx&0xff00)<<16,1u<<24,0);
        nav_half(state+PC_ROUTE_START_PITCH,g_eax);
        nav_half(state+PC_ROUTE_PITCH,g_eax);
        g_ecx=state+PC_ROUTE_DIRECTION_Y;
        g_edx=sp+12;
        MEM32(sp-20)=g_ecx;
        MEM32(sp-24)=g_edx;
        MEM32(sp-28)=g_eax;
        sim_call(0x440ab8,FC_ENTRY(fc_guest_sincos),sp-32,3);
    }
    g_eax=sim_word(state+PC_ROUTE_FLAGS);
    player_flags(FK_NARROW(FK_TEST,24),(g_eax&0xff00)<<16,16u<<24,0);
    if (g_eax&FC_ROUTE_LOCK_YAW) return;
    g_eax=fc_frame_low16(g_eax,sim_read(state+PC_ROUTE_NEXT_YAW,2));
    g_ecx=state+PC_ROUTE_DIRECTION_Z;
    nav_half(state+PC_ROUTE_START_YAW,g_eax);
    nav_half(state+PC_ROUTE_YAW,g_eax);
    g_edx=(uint32_t)(int16_t)g_eax;
    g_esi+=PC_ROUTE_DIRECTION_X;
    player_add(state,PC_ROUTE_DIRECTION_X);
    MEM32(sp-20)=g_ecx;
    MEM32(sp-24)=g_esi;
    MEM32(sp-28)=g_edx;
    sim_call(0x440ae4,FC_ENTRY(fc_guest_sincos),sp-32,3);
}

static void finish_route_step(uint32_t sp) {
    g_edi=MEM32(sp-16);
    g_esi=MEM32(sp-12);
    g_ebx=MEM32(sp-8);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

/* Blend signed tangents in the same fixed-point units as the motion
 * routine. The three alternate entries carry partially evaluated ratios. */
static void route_step_blend(uint32_t sp) {
    uint32_t state=g_esi;
    uint32_t incoming=MEM32(sp+8),outgoing=g_eax;
    uint32_t next=sim_i16(state+PC_ROUTE_NEXT_DX)<<8;
    MEM32(sp+12)=outgoing;
    for (unsigned i=0;i<6;i+=2) {
        MEM32(sp+4)=next;
        uint32_t end=fc_fixed_product(next,outgoing);
        uint32_t previous=sim_i16(state+PC_ROUTE_DX+i)<<8;
        MEM32(i<4?sp+4:sp+12)=previous;
        uint32_t start=fc_fixed_product(previous,incoming);
        g_edx=start&0xffff0000u;
        uint32_t delta=fc_shift_signed(end-start,10);
        if (i<4) next=sim_i16(state+PC_ROUTE_NEXT_DY+i)<<8;
        else {
            g_ecx=delta;
            g_eax=(sim_word(state+PC_ROUTE_FLAGS)&~(uint32_t)FC_ROUTE_DEPART)|FC_ROUTE_APPROACH;
            player_test(g_eax);
        }
        nav_half(state+PC_ROUTE_BLEND+i,delta);
    }
    nav_store(state+PC_ROUTE_FLAGS,g_eax);
    finish_route_step(sp);
}

static void route_step_outgoing(uint32_t sp) {
    uint32_t extent=sim_i16(g_esi+PC_ROUTE_TURN_EXTENT)<<8;
    uint32_t distance=sim_i16(g_esi+PC_ROUTE_NEXT_LENGTH)<<8;
    MEM32(sp+8)=g_eax;
    FcRouteRatio r=fc_route_fraction(extent,distance);
    MEM32(sp+4)=extent>>31?0u-extent:extent;
    MEM32(sp+12)=r.reciprocal;
    g_eax=r.ratio;
    route_step_blend(sp);
}

static void route_step_incoming(uint32_t sp) {
    uint32_t extent=sim_i16(g_esi+PC_ROUTE_TURN_EXTENT)<<8;
    uint32_t distance=sim_i16(g_esi+PC_ROUTE_LENGTH)<<8;
    FcRouteRatio r=fc_route_fraction(extent,distance);
    MEM32(sp+8)=extent>>31?0u-extent:extent;
    MEM32(sp+12)=r.reciprocal;
    g_eax=r.ratio;
    route_step_outgoing(sp);
}

static void route_step_lean(uint32_t sp) {
    if ((int32_t)g_eax>65536) g_eax=65536;
    MEM32(sp+12)=g_eax;
    MEM32(sp+8)=g_edi<<16;
    nav_half(g_esi+PC_ROUTE_BANK,fc_fixed_product(g_eax,g_edi<<16)>>16);
    route_step_incoming(sp);
}

static void route_step_turn(uint32_t sp) {
    uint32_t state=g_esi;
    player_flags(FK_NARROW(FK_TEST,24),(g_ecx&0xff00)<<16,8u<<24,0);
    if (g_ecx&FC_ROUTE_SNAP) return finish_route_step(sp);
    g_edx=sim_read(state+PC_ROUTE_PREVIOUS,2);
    if (g_edx==sim_read(state+PC_ROUTE_NEXT,2) && (g_ecx&FC_ROUTE_REVERSE)) {
        player_flags(FK_NARROW(FK_TEST,24),(g_ecx&0xff00)<<16,4u<<24,0);
        nav_half(state+PC_ROUTE_YAW_CHANGE,0);
        nav_half(state+PC_ROUTE_PITCH_CHANGE,0);
        return finish_route_step(sp);
    }
    int16_t target=(int16_t)sim_i16(state+PC_ROUTE_NEXT_YAW);
    g_edx=sim_i16(state+PC_ROUTE_START_YAW);
    int16_t start=(int16_t)g_edx;
    FcRouteYaw yaw=fc_route_yaw(start,target);
    /* Save the raw difference for banking. Steering uses the signed change. */
    MEM32(sp+12)=(uint32_t)yaw.difference;
    g_ebx=yaw.gap;
    if (!yaw.change) nav_half(state+PC_ROUTE_YAW_CHANGE,0);
    if (g_ecx&FC_ROUTE_LOCK_PITCH) g_eax=0;
    else {
        g_ecx=fc_frame_low16(g_ecx,sim_read(state+PC_ROUTE_START_PITCH,2));
        g_eax=(g_eax-g_ecx)&4095;
    }
    if (g_eax>2048) g_eax-=4096;
    nav_half(state+PC_ROUTE_PITCH_CHANGE,g_eax);
    if (!g_eax && !yaw.change) {
        player_test(0);
        return finish_route_step(sp);
    }
    int32_t current=(int32_t)sim_i16(state+PC_ROUTE_LENGTH);
    int32_t progress=(int32_t)fc_shift_signed(sim_word(state+PC_ROUTE_PROGRESS),8);
    int32_t next=(int32_t)sim_i16(state+PC_ROUTE_NEXT_LENGTH);
    g_ecx=fc_route_turn(current,progress,next);
    nav_half(state+PC_ROUTE_TURN_EXTENT,g_ecx);
    uint32_t factor=g_ecx?((0x80000000u/(g_ecx<<7))>>10):32767;
    nav_half(state+PC_ROUTE_TURN_SCALE,factor);
    if (!yaw.change) return route_step_incoming(sp);
    g_ebx=(uint32_t)yaw.change;
    nav_half(state+PC_ROUTE_YAW_CHANGE,g_ebx);
    if (!MEM32(sp+4)) return route_step_incoming(sp);
    g_edi=fc_route_bank((int32_t)MEM32(sp+12));
    uint32_t velocity=sim_word(MEM32(sp+8)+PC_VEHICLE_SPEED);
    uint32_t speed=sim_i16(state+PC_ROUTE_SPEED);
    FcRouteRatio r=fc_route_fraction(velocity,speed);
    MEM32(sp+8)=velocity>>31?0u-velocity:velocity;
    MEM32(sp+12)=r.reciprocal;
    g_eax=r.ratio;
    route_step_lean(sp);
}

/* Ask fc_guest_routepick about the junction at the end of the current
   segment. Publish its answer before any geometry or heading calls. */
static int16_t route_pick_next(uint32_t sp,uint32_t route,uint32_t actor) {
    uint32_t junction=g_eax=sim_i16(route+PC_ROUTE_CURRENT);
    g_edi=sim_word(route+PC_ROUTE_GRAPH);
    MEM32(sp-20)=junction;
    MEM32(sp-24)=actor;
    MEM32(sp-28)=route;
    sim_call(0x440935,FC_ENTRY(fc_guest_routepick),sp-32,3);
    g_ebx=0;
    player_flags(FK_NARROW(FK_CMP,16),g_eax<<16,0,0);
    nav_half(g_esi+PC_ROUTE_NEXT,g_eax);
    return (int16_t)g_eax;
}

void fc_guest_routestep(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    MEM32(sp-8)=g_ebx;
    g_ecx=MEM32(sp+8);
    MEM32(sp-12)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-16)=g_edi;
    int16_t next=route_pick_next(sp,g_esi,g_ecx);
    if (next<0) return finish_route_step(sp);
    route_step_vector(sp);
    /* The caller can plan a gradual turn before arrival or install
       the next direction immediately when already crossing the node. */
    int approaching=route_step_angles(sp);
    if (approaching) return route_step_turn(sp);
    route_step_snap(sp);
    finish_route_step(sp);
}
void fc_guest_resume_routestep_0(void) { route_step_lean(g_esp+16); }
void fc_guest_resume_routestep_1(void) { route_step_outgoing(g_esp+16); }
void fc_guest_resume_routestep_2(void) { route_step_blend(g_esp+16); }

static void route_scale_vector(uint32_t site,uint32_t sp,uint32_t vector) {
    g_ecx=g_eax;
    g_edx=g_ecx>>31?0u-g_ecx:g_ecx;
    if ((int32_t)g_edx>1) {
        g_ecx=fc_shift_signed(g_ecx,1);
        g_edx=0x80000000u%g_ecx;
        g_eax=0x80000000u/g_ecx;
    } else g_eax=0;
    player_test(0);
    MEM32(sp-20)=vector;
    MEM32(sp-24)=g_eax;
    sim_call(site,FC_ENTRY(fc_guest_scale_xyz),sp-28,2);
}

static void initial_route_config(uint32_t sp) {
    uint32_t config=MEM32(sp+4);
    uint32_t state=g_esi;
    uint32_t first=pc_route_node(g_ebx,(uint32_t)(int16_t)g_eax);
    nav_half(state+PC_ROUTE_OLDER,g_eax);
    nav_half(state+PC_ROUTE_PREVIOUS,g_eax);
    for (unsigned i=0;i<6;i+=2) nav_half(state+PC_ROUTE_X+i,sim_read(first+PC_NODE_X+i,2));
    nav_store(state+PC_ROUTE_PROGRESS,0);
    nav_store(state+PC_ROUTE_TARGET,0);
    nav_half(state+PC_ROUTE_SELECTOR,sim_read(config+PC_ROUTE_CFG_SELECTOR,2));
    uint32_t flags=sim_read(config+PC_ROUTE_CFG_FLAGS,2);
    nav_store(state+PC_ROUTE_FLAGS,flags);
    flags|=sim_read(config+PC_ROUTE_CFG_MODE,1)<<24;
    nav_store(state+PC_ROUTE_FLAGS,flags);
    uint32_t elevation=sim_i16(config+PC_ROUTE_CFG_HEIGHT);
    nav_half(state+PC_ROUTE_HEIGHT,elevation);
    g_ebp=elevation<<4;
    if ((int32_t)g_ebp>0 && (sim_read(state+PC_ROUTE_FLAGS,1)&FC_ROUTE_ASCEND)) g_ebp=0;
    nav_store(g_edi+PC_VEHICLE_SPEED,0);
    uint32_t speed=fc_shift_signed(fc_route_speed(sim_i16(config+PC_ROUTE_CFG_SPEED)),4);
    nav_half(state+PC_ROUTE_TARGET_SPEED,speed);
    nav_half(state+PC_ROUTE_SPEED,speed);
    nav_half(state+PC_ROUTE_ACCEL,fc_route_speed(sim_i16(config+PC_ROUTE_CFG_ACCEL)));
    nav_half(state+PC_ROUTE_DECEL,fc_route_speed(sim_i16(config+PC_ROUTE_CFG_DECEL)));
    nav_half(state+PC_ROUTE_SPEED_FACTOR,sim_read(config+PC_ROUTE_CFG_FACTOR,2));
    uint32_t threshold=sim_read(config+PC_ROUTE_CFG_THRESHOLD,2);
    g_edx=sim_i16(state+PC_ROUTE_PREVIOUS);
    nav_half(state+PC_ROUTE_DRAW_THRESHOLD,threshold);
    g_ecx=fc_frame_low16(config,sim_read(config+PC_ROUTE_CFG_RANGE,2));
    MEM32(sp-20)=g_edx;
    MEM32(sp-24)=g_edi;
    MEM32(sp-28)=state;
    g_eax=0;
    player_test(0);
    nav_half(state+PC_ROUTE_RANGE,g_ecx);
    nav_half(state+PC_ROUTE_TIMER,0);
    nav_half(state+PC_ROUTE_BANK_AMOUNT,0);
    nav_half(state+PC_ROUTE_BANK,0);
    sim_call(0x44172d,FC_ENTRY(fc_guest_routepick),sp-32,3);
}

static void initial_route_direction(uint32_t sp) {
    uint32_t state=g_esi;
    nav_half(state+PC_ROUTE_CURRENT,g_eax);
    nav_half(state+PC_ROUTE_NEXT,FC_ROUTE_PENDING);
    uint32_t choice=(uint32_t)(int16_t)g_eax;
    if ((int32_t)choice<0) nav_store(state+PC_ROUTE_FLAGS,sim_word(state+PC_ROUTE_FLAGS)|FC_ROUTE_STOP);
    /* Even a negative choice continues through the initial pose reads. */
    uint32_t end=pc_route_node(g_ebx,choice);
    nav_half(state+PC_ROUTE_DX,sim_read(end+PC_NODE_X,2));
    uint32_t x=sim_read(state+PC_ROUTE_X,2);
    nav_half(state+PC_ROUTE_DY,sim_read(end+PC_NODE_Y,2));
    uint32_t dest_z=sim_read(end+PC_NODE_Z,2);
    nav_half(state+PC_ROUTE_DX,sim_read(state+PC_ROUTE_DX,2)-x);
    uint32_t y=sim_read(state+PC_ROUTE_Y,2);
    nav_half(state+PC_ROUTE_DY,sim_read(state+PC_ROUTE_DY,2)-y);
    uint32_t z=sim_read(state+PC_ROUTE_Z,2);
    nav_half(state+PC_ROUTE_DZ,dest_z);
    g_edx=sim_i16(state+PC_ROUTE_DX)<<8;
    nav_half(state+PC_ROUTE_DZ,sim_read(state+PC_ROUTE_DZ,2)-z);
    g_ebx=g_edi+PC_VEHICLE_DIRECTION_X;
    nav_store(g_ebx,g_edx);
    MEM32(sp-20)=g_ebx;
    g_eax=sim_i16(state+PC_ROUTE_DY)<<8;
    nav_store(g_ebx+4,g_eax);
    uint32_t dz=sim_i16(state+PC_ROUTE_DZ);
    g_ecx=dz<<8;
    player_shift(g_ecx,(dz>>24)&1);
    nav_store(g_ebx+8,g_ecx);
    sim_call(0x4417aa,FC_ENTRY(fc_guest_length),sp-24,1);
    nav_half(state+PC_ROUTE_LENGTH,fc_shift_signed(g_eax,8));
    route_scale_vector(0x4417db,sp,g_ebx);
}

static void initial_route_angles(uint32_t sp) {
    g_eax=sim_word(g_ebx);
    g_ecx=sim_word(g_edi+PC_VEHICLE_DIRECTION_Z);
    MEM32(sp-20)=g_eax;
    MEM32(sp-24)=g_ecx;
    sim_call(0x4417ed,FC_ENTRY(fc_guest_heading),sp-28,2);
    uint32_t yaw=fc_shift_signed(g_eax,12);
    player_flags(FK_TEST,yaw,4095,0);
    g_edx=g_eax=yaw&4095;
    g_ecx=g_esi+PC_ROUTE_DIRECTION_X;
    MEM32(sp-20)=g_esi+PC_ROUTE_DIRECTION_Z;
    MEM32(sp-24)=g_ecx;
    MEM32(sp-28)=g_edx;
    for (unsigned i=0;i<6;i+=2) nav_half(g_esi+PC_ROUTE_NEXT_YAW-i,g_eax);
    sim_call(0x441815,FC_ENTRY(fc_guest_sincos),sp-32,3);
    uint32_t x=sim_word(g_ebx);
    FcRouteFlat flat=fc_route_flat(x,sim_word(g_edi+PC_VEHICLE_DIRECTION_Z),g_ebx);
    g_ebx=flat.scratch;
    g_ecx=flat.angle;
    g_eax=flat.first;
    g_edx=flat.length;
    player_add(g_edx-g_ecx,g_ecx);
    MEM32(sp-20)=sim_word(g_edi+PC_VEHICLE_DIRECTION_Y);
    MEM32(sp-24)=g_edx;
    sim_call(0x441873,FC_ENTRY(fc_guest_heading),sp-28,2);
    g_ecx=fc_shift_signed(g_eax,12);
    uint32_t pitch=(~g_ecx)&4095;
    for (unsigned i=0;i<6;i+=2) nav_half(g_esi+PC_ROUTE_NEXT_PITCH-i,pitch);
}

void fc_guest_routestart(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+12);
    MEM32(sp-4)=g_ebp;
    if (!g_eax) {
        g_eax=MEM32(sp+8);
        nav_store(g_eax+PC_ROUTE_GRAPH,0);
        player_sub(0,0);
        g_esp=sp+4;
        return;
    }
    g_ebp=0;
    MEM32(sp-8)=g_edi;
    g_edi=MEM32(sp+16);
    g_ecx=MEM32(sp+20);
    MEM32(sp-12)=g_esi;
    g_edx=sim_word(g_edi+PC_ACTOR_FLAGS)|0x80000000u;
    g_esi=MEM32(sp+8);
    MEM32(sp-16)=g_ebx;
    nav_store(g_edi+PC_ACTOR_FLAGS,g_edx);
    g_ebx=sim_word(g_eax);
    player_add(g_ebx,12);
    g_ebx+=12;
    MEM32(sp-20)=g_ecx;
    MEM32(sp-24)=g_ebx;
    nav_store(g_esi+PC_ROUTE_GRAPH,g_ebx);
    sim_call(0x441627,FC_ENTRY(fc_guest_routenode),sp-28,2);
    initial_route_config(sp);
    initial_route_direction(sp);
    initial_route_angles(sp);
    g_edx=sim_word(g_edi+PC_VEHICLE_DIRECTION_Y);
    g_eax=sim_i16(g_esi+PC_ROUTE_Y)<<8;
    player_add(g_eax,g_ebp);
    g_eax+=g_ebp;
    nav_store(g_esi+PC_ROUTE_DIRECTION_Y,g_edx);
    g_ebx=MEM32(sp-16);
    nav_store(g_edi+PC_ACTOR_Y,g_eax);
    g_esi=MEM32(sp-12);
    g_edi=MEM32(sp-8);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

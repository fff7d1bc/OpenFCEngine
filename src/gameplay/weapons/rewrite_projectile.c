/* The frame owns actor links, effect callbacks and live caller slots.
   Keep the source link and target identity separate for each actor class. */
#include "native_projectile.h"
#include "gameplay/actors/actor_callbacks.h"
#include "rewrite_pulse_layout.h"
#include "rendering/effects/rewrite_dome_layout.h"
#include "gameplay/combat/rewrite_impact_layout.h"
#include "rewrite_dispatch_layout.h"
#include "gameplay/actors/rewrite_behavior_frame.h"

static void impact_unrelated(void) {
    player_test(g_eax=0);
    g_esp+=4;
}

static void impact_match(void) {
    g_eax=1;
    g_esp+=4;
}

/* A split shell stores its source at +192 and the source's saved
   center at +200. A shot or mine stores its source pointer at +200. */
static void impact_link(unsigned field) {
    g_eax=behavior_word(g_eax+field);
    if (!g_eax) {
        impact_unrelated();
        return;
    }
    unsigned kind=behavior_byte(g_eax+PC_ACTOR_CLASS);
    g_eax=fc_impact_link_matches(kind);
    if (field==PC_IMPACT_OWNER) {
        g_ecx=behavior_al(g_ecx,kind);
        g_edx=g_eax;
    } else {
        g_edx=behavior_al(g_edx,kind);
        g_ecx=g_eax;
    }
    player_flags(FK_NARROW(FK_CMP,24),kind<<24,FC_CLASS_PLAYER_PROXY<<24,kind<FC_CLASS_PLAYER_PROXY);
    g_esp+=4;
}

void fc_guest_matches_player_impact(void) {
    g_eax=MEM32(g_esp+4);
    if (g_eax && (g_ecx=behavior_byte(g_eax+PC_ACTOR_CLASS)-1)<PC_IMPACT_CLASSES) {
        player_test(0);
        FcImpactLookup lookup=fc_impact_lookup(g_ecx+1);
        g_edx=lookup.slot;
        FC_SWITCH(PC_IMPACT_BRANCHES+4*g_edx);
        switch (lookup.relation) {
        case FC_IMPACT_DIRECT: impact_match(); return;
        case FC_IMPACT_SPLIT_LINK: impact_link(PC_IMPACT_OWNER); return;
        case FC_IMPACT_SHOT_OR_MINE_LINK: impact_link(PC_IMPACT_SOURCE); return;
        case FC_IMPACT_NONE: break;
        }
    }
    impact_unrelated();
}

void fc_guest_resume_matches_player_impact_0(void) { impact_match(); }
void fc_guest_resume_matches_player_impact_1(void) { impact_link(PC_IMPACT_OWNER); }
void fc_guest_resume_matches_player_impact_2(void) { impact_link(PC_IMPACT_SOURCE); }
void fc_guest_resume_matches_player_impact_3(void) { impact_unrelated(); }

static void impact_test(uint32_t a,uint32_t b) {
    player_flags(FK_NARROW(FK_TEST,24),a<<24,b<<24,0);
}

typedef struct { uint32_t sp,variant; } ImpactDraw;
static uint32_t impact_draw(void *context) {
    const ImpactDraw *call=context;
    g_eax=call->variant;
    impact_test(g_eax,g_eax);
    behavior_call(0x42ba8f,FC_ENTRY(fc_guest_rng_draw_primary),call->sp-12,0);
    impact_test(g_eax,1);
    return g_eax;
}

/* Only a variant request on the first channel can consume a random
   number. Both selectors reload the record after making this choice. */
void fc_guest_impactpick(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4)&255;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    g_ebx=MEM32(sp+8);
    g_esi=pc_impact_aggregate(g_eax);
    g_ecx=behavior_word(g_esi);
    uint32_t flags=behavior_byte(g_ecx+PC_IMPACT_POLICY);
    ImpactDraw draw={sp,MEM8(sp+12)};
    if (fc_impact_choose(flags,g_ebx,draw.variant,impact_draw,&draw)) {
        g_edx=behavior_word(g_esi);
        g_eax=behavior_al(g_eax,behavior_byte(g_edx+PC_IMPACT_ALTERNATE));
    } else {
        g_eax=behavior_word(g_esi);
        player_flags(FK_TEST,g_ebx,255,0);
        g_ebx&=255;
        g_eax=behavior_al(g_eax,behavior_byte(g_eax+pc_impact_channel(g_ebx)));
    }
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

static void impact_classify(uint32_t frame,uint32_t site) {
    MEM32(frame-4)=0;
    MEM32(frame-8)=g_esi;
    behavior_call(site,FC_ENTRY(fc_guest_matches_player_impact),frame-12,0);
    player_add(frame-8,4);
    MEM32(frame-8)=g_eax;
}
static void impact_send(uint32_t frame,uint32_t site,uint32_t index,uint32_t point) {
    MEM32(frame-12)=point;
    MEM32(frame-16)=index;
    MEM32(frame-20)=g_esi;
    behavior_call(site,FC_ENTRY(fc_guest_effectrequest),frame-24,5);
}

/* The index is assigned one byte at a time in the caller's stack.
   The effect call and the preserved upper bytes are observable. */
static void impact_channel(void *context,enum FcImpactPass pass) {
    uint32_t frame=*(const uint32_t *)context;
    int fallback=pass==FC_IMPACT_RETRY_ZERO;
    uint32_t index=MEM32(frame+28);
    uint32_t channel=fallback?0:MEM32(frame+44);
    if (fallback) g_ecx=index;
    else {
        g_ecx=channel;
        g_edx=index;
        impact_test(g_ebx,1);
    }
    MEM32(frame-4)=g_ebp;
    MEM32(frame-8)=channel;
    MEM32(frame-12)=index;
    behavior_call(fallback?0x42ba29:0x42b9d8,FC_ENTRY(fc_guest_impactpick),frame-16,3);
    MEM8(frame+40)=(uint8_t)g_eax;
    impact_test(g_eax,g_eax);
    if (!(g_eax&255)) return;
    impact_classify(frame,fallback?0x42ba3c:0x42b9eb);
    uint32_t effect=MEM32(frame+40);
    if (fallback) g_edx=effect;
    else g_eax=effect;
    impact_send(frame,fallback?0x42ba4c:0x42b9fb,effect,g_edi);
    if (!fallback) MEM8(frame+19)=1;
}

static FcImpactCursor impact_advance(void *context) {
    uint32_t frame=*(const uint32_t *)context;
    g_ebx=behavior_lo(g_ebx,(uint16_t)g_ebx>>1);
    g_eax=behavior_al(g_eax,MEM8(frame+44)+1);
    MEM8(frame+44)=(uint8_t)g_eax;
    return (FcImpactCursor){(uint16_t)g_ebx,(uint8_t)g_eax};
}

static int impact_had_id(void *context) {
    uint32_t frame=*(const uint32_t *)context;
    g_eax=behavior_al(g_eax,MEM8(frame+19));
    impact_test(g_eax,g_eax);
    return (uint8_t)g_eax!=0;
}

static void impact_channels(uint32_t frame) {
    const FcImpactChannels channels={&frame,impact_channel,impact_advance,impact_had_id};
    g_edi=MEM32(frame+36);
    g_ebp=MEM32(frame+20);
    g_ebx=behavior_lo(g_ebx,MEM16(frame+40));
    MEM8(frame+44)=0;
    fc_impact_channels((uint16_t)g_ebx,&channels);
}

void fc_guest_impactrequest(void) {
    uint32_t sp=g_esp,frame=sp-24;
    g_ecx=MEM32(sp+20);
    behavior_save(sp-8);
    g_esi=MEM32(sp+8);
    MEM8(frame+20)=g_ecx==FC_IMPACT_VARIANT_MODE;
    g_eax=behavior_word(g_esi+PC_ACTOR_FLAGS);
    MEM8(frame+19)=0;
    enum FcImpactRoute route=fc_impact_route(g_eax,g_ecx);
    if (route==FC_IMPACT_ACTOR_EFFECT) {
        player_flags(FK_TEST,g_eax,FC_IMPACT_EXPLICIT_ID,0);
        impact_classify(frame,0x42b93d);
        g_ecx=MEM32(sp+12);
        g_edx=behavior_al(g_edx,behavior_byte(g_esi+PC_IMPACT_SELECTOR));
        impact_send(frame,0x42b950,g_edx,g_ecx);
    } else {
        g_edi=pc_impact_aggregate(MEM32(sp+4));
        g_eax=behavior_word(g_edi);
        if (g_eax && route==FC_IMPACT_MASK) impact_channels(frame);
        else if (g_eax) {
            g_ecx=behavior_byte(g_eax+PC_IMPACT_ALTERNATE);
            if (g_ecx) {
                impact_test(g_ecx,g_ecx);
                impact_classify(frame,0x42b991);
                g_edx=behavior_word(g_edi);
                g_ecx=MEM32(sp+12);
                g_eax=behavior_al(g_eax,behavior_byte(g_edx+PC_IMPACT_ALTERNATE));
                impact_send(frame,0x42b9a6,g_eax,g_ecx);
            }
        }
    }
    behavior_return(sp-8);
    player_add(sp-8,8);
    g_esp=sp+4;
}

#include "math/native_vector.h"

/* An authored predicate can search from the projectile itself. The
   enemy scan requires the source and excludes a previous target.
   During reacquisition this precedes source generation validation. */
static uint32_t flight_select(uint32_t f,int companion) {
    g_eax=behavior_al(g_eax,behavior_byte(g_esi+PC_FLIGHT_SELECTOR));
    if ((g_eax&255)!=FC_FLIGHT_ENEMY_SCAN) {
        g_ecx=behavior_word(g_esi+PC_FLIGHT_SOURCE);
        if (!g_ecx) g_ecx=g_esi;
        uint32_t range=behavior_i16(g_esi+PC_FLIGHT_RANGE)<<8;
        g_edx=behavior_i16(g_esi+PC_FLIGHT_OPERAND);
        player_flags(FK_TEST,g_eax,255,0);
        g_eax&=255;
        BEHAVIOR_INVOKE(f,companion?0x423421:0x423246,FC_ENTRY(fc_guest_selectactor),
                        g_ecx,g_eax,g_edx,1,range,0xffff0000u,0);
        return g_eax;
    }
    g_eax=behavior_word(g_esi+PC_FLIGHT_SOURCE);
    if (!g_eax) return 0;
    if (behavior_byte(g_eax+PC_ACTOR_CLASS)==FC_CLASS_PLAYER_PROXY)
        g_eax=behavior_word(g_eax+PC_PROXY_OWNER);
    if (companion) {
        FcFlightCompanion child=fc_flight_companion(g_ebx);
        uint32_t previous=child.exclude_previous?MEM32(f+0x5c+4*g_ebx):g_esi;
        g_ecx=behavior_word(previous+PC_FLIGHT_TARGET);
        uint32_t range=behavior_i16(g_esi+PC_FLIGHT_RANGE);
        g_edx=range<<8;
        player_shift(g_edx,(range>>24)&1);
    } else {
        uint32_t range=behavior_i16(g_esi+PC_FLIGHT_RANGE);
        g_edx=behavior_word(g_esi+PC_FLIGHT_TARGET);
        g_ecx=range<<8;
        player_shift(g_ecx,(range>>24)&1);
    }
    BEHAVIOR_INVOKE(f,companion?0x42346b:0x42327b,FC_ENTRY(fc_guest_lock_scan),
                    g_eax,companion?g_ecx:g_edx,companion?g_edx:g_ecx,companion?40000u:~0u);
    return g_eax;
}

static void flight_acquire(uint32_t f) {
    unsigned mask=fc_impact_damage_mask(behavior_byte(g_esi+PC_ACTOR_DAMAGE_KIND));
    g_eax=behavior_al(g_eax,mask);
    g_edx=behavior_al(g_edx,behavior_byte(g_esi+PC_IMPACT_SELECTOR));
    g_ecx=behavior_lo(g_ecx,mask);
    player_flags(FK_NARROW(FK_TEST,16),0,0,0);
    BEHAVIOR_INVOKE(f,0x423206,FC_ENTRY(fc_guest_impactrequest),g_edx,g_esi,0,g_ecx,FC_IMPACT_VARIANT_MODE);
    if (!flight_select(f,0)) {
        behavior_store(g_esi+PC_FLIGHT_MODE,FC_GUIDANCE_STRAIGHT);
        return;
    }
    behavior_store16(g_esi+PC_FLIGHT_TIMER,FC_FLIGHT_GUIDANCE_TICKS);
    behavior_store(g_esi+PC_FLIGHT_MODE,FC_GUIDANCE_TRACK);
    g_ecx=behavior_word(g_eax+PC_ACTOR_ID);
    behavior_store(g_esi+PC_FLIGHT_TARGET_ID,g_ecx);
    behavior_store(g_esi+PC_FLIGHT_TARGET,g_eax);
    /* Reacquisition uses nominal directly. Acceleration uses it times 16. */
    g_edx=behavior_i16(g_esi+PC_FLIGHT_NOMINAL);
    behavior_store(g_esi+PC_FLIGHT_SPEED,g_edx);
}

static void flight_model(uint32_t f) {
    g_eax=behavior_word(g_esi+PC_ACTOR_MODEL);
    g_ebx=MEM32(f+0x98);
    MEM32(f+16)=g_edi=g_esi+PC_ACTOR_MODEL;
    if (g_eax && behavior_word(g_eax+PC_FLIGHT_MODEL_ANIM)) {
        uint32_t clip=behavior_word(g_esi+PC_FLIGHT_CLIP);
        g_ecx=behavior_byte(clip+PC_CLIP_KIND);
        uint32_t speed=g_ecx==2?behavior_word(g_esi+PC_FLIGHT_SPEED):0;
        g_eax=fc_flight_animation(g_ecx,speed,g_ebx);
        if (g_ecx==1 || g_ecx==2) player_flags(FK_DEC,1,1,0);
        else player_test(0);
        g_edx=g_esi+PC_FLIGHT_ANIM;
        BEHAVIOR_INVOKE(f,0x42330a,FC_ENTRY(fc_guest_clip_step),g_esi,g_edx,g_eax,0);
        g_eax=behavior_i16(g_esi+PC_FLIGHT_ANIM_FRAME);
        BEHAVIOR_INVOKE(f,0x42331b,FC_ENTRY(fc_guest_frame_bounds),g_edi,g_eax);
    }
    uint32_t owner=behavior_word(g_esi+PC_FLIGHT_SOURCE);
    if (owner) {
        uint32_t generation=behavior_word(g_esi+PC_FLIGHT_SOURCE_ID);
        if (generation!=behavior_word(owner+PC_ACTOR_ID)) behavior_store(g_esi+PC_FLIGHT_SOURCE,0);
    }
    MEM32(f+0x1c)=behavior_i16(g_esi+PC_FLIGHT_SPAWN_Y)<<8;
    MEM32(f+0x18)=behavior_i16(g_esi+PC_FLIGHT_SPAWN_X)<<8;
    uint32_t z=behavior_i16(g_esi+PC_FLIGHT_SPAWN_Z);
    MEM32(f+0x20)=g_ecx=z<<8;
    player_shift(g_ecx,(z>>24)&1);
    g_eax=g_esi+PC_ACTOR_X;
    g_edx=f+0x18;
    BEHAVIOR_INVOKE(f,0x423373,FC_ENTRY(fc_guest_separation),g_edx,g_eax);
    g_ecx=behavior_al(g_ecx,behavior_byte(g_esi+PC_FLIGHT_SUBTYPE));
    MEM32(f+20)=g_eax;
}

/* Build the three directions in order. The factory can reject one
   direction. A failed view test ends the whole group. */
static int flight_direction(uint32_t f) {
    MEM32(f+0x48)=behavior_word(g_esi+PC_ACTOR_X);
    uint32_t y=behavior_word(g_esi+PC_ACTOR_BOUND_CENTER+4);
    MEM32(f+0x4c)=behavior_word(g_esi+PC_ACTOR_Y);
    uint32_t x=behavior_word(g_esi+PC_ACTOR_BOUND_CENTER);
    MEM32(f+0x50)=behavior_word(g_esi+PC_ACTOR_Z);
    x=behavior_word(g_edi+PC_ACTOR_BOUND_CENTER)-x;
    uint32_t z=behavior_word(g_esi+PC_ACTOR_BOUND_CENTER+8);
    y=behavior_word(g_edi+PC_ACTOR_BOUND_CENTER+4)-y;
    z=behavior_word(g_edi+PC_ACTOR_BOUND_CENTER+8)-z;
    FcFlightSpread offset=fc_flight_spread(g_ebx,x,y,z);
    MEM32(f+0x24)=g_eax=offset.x;
    MEM32(f+0x28)=g_ebp=offset.y;
    MEM32(f+0x2c)=offset.z;
    g_edx=0;
    if (g_ebx==0) player_add(z,0x2000);
    else if (g_ebx==1) player_sub(z,0x2000);
    else player_add(y,0x2000);
    g_ecx=f+0x24;
    BEHAVIOR_INVOKE(f,0x42351a,FC_ENTRY(fc_guest_normalize),g_ecx);
    g_edx=f+0x24;
    g_eax=g_esi+PC_FLIGHT_FORWARD;
    BEHAVIOR_INVOKE(f,0x42352b,FC_ENTRY(fc_guest_dot),g_eax,g_edx);
    player_sub(g_eax,(uint32_t)FC_FLIGHT_VIEW_LIMIT);
    return (int32_t)g_eax>FC_FLIGHT_VIEW_LIMIT;
}

static void flight_companion(uint32_t f) {
    uint32_t options=behavior_word(g_esi+PC_FLIGHT_OPTIONS);
    uint32_t flags=behavior_word(g_esi+PC_ACTOR_FLAGS);
    uint32_t owner=behavior_word(g_esi+PC_FLIGHT_SOURCE);
    g_eax=MEM32(f+16);
    g_ecx=behavior_word(g_eax);
    g_edx=f+0x6c;
    BEHAVIOR_INVOKE(f,0x42356e,FC_ENTRY(fc_guest_shotrequest),g_edx,g_ecx,f+0x48,f+0x24,
                    owner,g_edi,flags,FC_PROJECTILE_CHILD,0,0,0,options);
    MEM32(f+0x60+4*g_ebx)=g_eax;
    if (g_eax) {
        g_ecx=behavior_al(g_ecx,behavior_byte(g_esi+PC_FLIGHT_CHILD_EFFECT));
        if (g_ecx&255) {
            impact_test(g_ecx,g_ecx);
            BEHAVIOR_INVOKE(f,0x42358d,FC_ENTRY(fc_guest_effectrequest),g_eax,g_ecx,0,1,0);
        }
    }
}

static void flight_split(uint32_t f) {
    g_eax=behavior_lo(g_eax,behavior_half(g_esi+PC_FLIGHT_NOMINAL));
    g_edx=behavior_lo(g_edx,behavior_half(g_esi+PC_ACTOR_CONTACT_DAMAGE));
    g_ecx=behavior_lo(g_ecx,behavior_half(g_esi+PC_FLIGHT_ACCELERATION));
    MEM16(f+0x72)=g_eax;
    g_eax=behavior_lo(g_eax,behavior_half(g_esi+PC_FLIGHT_RANGE)<<4);
    MEM16(f+0x6c)=g_edx;
    g_edx=behavior_lo(g_edx,fc_shift_signed(behavior_i16(g_esi+PC_FLIGHT_BLAST),4));
    MEM16(f+0x74)=g_ecx;
    g_ecx=behavior_al(g_ecx,behavior_byte(g_esi+PC_IMPACT_SELECTOR));
    MEM8(f+0x7e)=0;
    MEM16(f+0x76)=g_eax;
    MEM8(f+0x7a)=g_ecx;
    MEM16(f+0x6e)=g_edx;
    /* Previous-child references are live factory results. Preserve
       the original lookup even when that result was zero. */
    for (g_ebx=0;g_ebx<FC_FLIGHT_CHILDREN;g_ebx++) {
        g_edi=flight_select(f,1);
        if (!g_edi) {
            FcFlightCompanion child=fc_flight_companion(g_ebx);
            uint32_t fallback=child.fallback_previous?MEM32(f+0x5c+4*g_ebx):g_esi;
            g_edi=behavior_word(fallback+PC_FLIGHT_TARGET);
            if (!g_edi) break;
        }
        if (!flight_direction(f)) break;
        flight_companion(f);
    }
    g_ebx=MEM32(f+0x98);
    g_eax=MEM32(f+20);
    behavior_store8(g_esi+PC_FLIGHT_SUBTYPE,FC_PROJECTILE_CHILD);
}

static enum FcFlightStage flight_begin(uint32_t f) {
    if (behavior_word(g_esi+PC_FLIGHT_MODE)==FC_GUIDANCE_REACQUIRE) flight_acquire(f);
    flight_model(f);
    if (fc_flight_splits((uint8_t)g_ecx,g_eax)) flight_split(f);
    int16_t range=(int16_t)behavior_half(g_esi+PC_FLIGHT_RANGE);
    if (fc_flight_out_of_range(g_eax,range)) behavior_store16(g_esi+PC_ACTOR_HEALTH,UINT16_MAX);
    if ((int32_t)behavior_i16(g_esi+PC_ACTOR_HEALTH)<0) return FC_FLIGHT_ORIENT;
    behavior_store(g_esi+PC_FLIGHT_PREVIOUS,behavior_word(g_esi+PC_ACTOR_X));
    g_edx=behavior_word(g_esi+PC_ACTOR_Y);
    behavior_store(g_esi+PC_FLIGHT_PREVIOUS+4,g_edx);
    behavior_store(g_esi+PC_FLIGHT_PREVIOUS+8,behavior_word(g_esi+PC_ACTOR_Z));
    uint32_t acceleration=behavior_i16(g_esi+PC_FLIGHT_ACCELERATION);
    g_ecx=behavior_i16(g_esi+PC_FLIGHT_NOMINAL)<<4;
    if (acceleration) {
        uint32_t speed=behavior_word(g_esi+PC_FLIGHT_SPEED);
        if ((int32_t)speed<(int32_t)g_ecx) {
            FcFlightRate rate=fc_flight_rate(speed,g_ebx,acceleration,g_ecx);
            g_edx=rate.bias;
            behavior_store(g_esi+PC_FLIGHT_SPEED,rate.candidate);
            if (rate.capped) behavior_store(g_esi+PC_FLIGHT_SPEED,rate.limit);
        }
    }
    /* Snapshot the step before guidance can reduce the speed. */
    g_ebx*=behavior_word(g_esi+PC_FLIGHT_SPEED);
    g_eax=behavior_word(g_esi+PC_FLIGHT_MODE);
    g_edi=0;
    MEM32(f+20)=g_ebx;
    player_sub(g_eax,FC_GUIDANCE_BIASED);
    if (g_eax<=FC_GUIDANCE_BIASED) FC_SWITCH(PC_FLIGHT_BRANCHES+4*g_eax);
    return fc_flight_stage(g_eax);
}

/* Initial rise is a separate mode. Follow the target next tick once
   the projectile exceeds the rise threshold above its spawn point. */
static void flight_lift(uint32_t f) {
    g_eax=behavior_i16(g_esi+PC_FLIGHT_SPAWN_Y)<<8;
    g_ecx=behavior_word(g_esi+PC_ACTOR_Y)-g_eax;
    if ((int32_t)g_ecx>0x4000) behavior_store(g_esi+PC_FLIGHT_MODE,FC_GUIDANCE_TRACK);
    FcFlightLift lift=fc_flight_lift(behavior_word(g_esi+PC_FLIGHT_DIRECTION+4));
    g_ebp=g_esi+PC_FLIGHT_DIRECTION;
    g_edx=lift.bias;
    g_eax=lift.vertical;
    player_shift(g_eax,(lift.before_shift>>1)&1);
    behavior_store(g_esi+PC_FLIGHT_DIRECTION+4,g_eax);
    BEHAVIOR_INVOKE(f,0x42368b,FC_ENTRY(fc_guest_normalize),g_ebp);
    g_edx=g_esi+PC_FLIGHT_BANK;
    g_eax=g_esi+PC_ACTOR_BASIS;
    BEHAVIOR_INVOKE(f,0x42369f,FC_ENTRY(fc_guest_cross),g_ebp,g_eax,g_edx);
}

/* Expiry is strictly negative after the halfword store. Reload once.
   This tick still integrates the step computed before slowing down. */
static void flight_age(uint32_t f) {
    g_ebp=MEM32(f+0x98);
    uint32_t left=behavior_half(g_esi+PC_FLIGHT_TIMER)-g_ebp;
    behavior_store16(g_esi+PC_FLIGHT_TIMER,left);
    if ((int32_t)behavior_i16(g_esi+PC_FLIGHT_TIMER)>=0) return;
    g_eax=behavior_word(g_esi+PC_FLIGHT_SPEED);
    FcFlightDecay decay=fc_flight_decay(g_eax);
    g_edx=decay.sign;
    g_eax=decay.speed;
    behavior_store(g_esi+PC_FLIGHT_SPEED,g_eax);
    g_eax=decay.nominal;
    behavior_store16(g_esi+PC_FLIGHT_NOMINAL,g_eax);
    behavior_store16(g_esi+PC_FLIGHT_TIMER,behavior_half(g_esi+PC_FLIGHT_TIMER)+FC_FLIGHT_DECAY_TICKS);
    if ((int32_t)behavior_word(g_esi+PC_FLIGHT_SPEED)<16)
        behavior_store16(g_esi+PC_ACTOR_HEALTH,UINT16_MAX);
}

static void flight_aim(uint32_t f) {
    MEM32(f+0x30)=g_edx=behavior_word(g_edi+PC_ACTOR_BOUND_CENTER);
    MEM32(f+0x34)=g_ecx=behavior_word(g_edi+PC_ACTOR_BOUND_CENTER+4);
    MEM32(f+0x38)=g_eax=behavior_word(g_edi+PC_ACTOR_BOUND_CENTER+8);
    g_ebx=behavior_word(g_edi+PC_ACTOR_ID);
    uint32_t generation=behavior_word(g_esi+PC_ACTOR_ID);
    if (fc_flight_predict(g_ebx,generation)) {
        player_sub(g_ebx,generation);
        g_edx=behavior_word(g_edi+PC_MOTION_SPEED)*g_ebp;
        g_ecx=f+0x30;
        g_eax=g_edi+PC_MOTION_DIRECTION;
        BEHAVIOR_INVOKE(f,0x42375c,FC_ENTRY(fc_guest_advance_coarse),g_ecx,g_eax,g_edx,g_ecx);
        g_eax=MEM32(f+0x38);
        g_ecx=MEM32(f+0x34);
        g_edx=MEM32(f+0x30);
    }
    g_ebx=behavior_word(g_esi+PC_ACTOR_X);
    g_ebp=behavior_word(g_esi+PC_ACTOR_Z);
    MEM32(f+0x18)=g_edx-g_ebx;
    MEM32(f+0x20)=g_eax=g_eax-g_ebp;
    g_edx=behavior_word(g_esi+PC_ACTOR_Y);
    player_sub(g_ecx,g_edx);
    MEM32(f+0x1c)=g_ecx=g_ecx-g_edx;
    g_edx=f+0x18;
    BEHAVIOR_INVOKE(f,0x423790,FC_ENTRY(fc_guest_guidance),g_edx);
    /* Dropping guidance here still allows this tick to steer. */
    if ((int32_t)g_eax<FC_FLIGHT_PLAYER_DISTANCE) {
        uint32_t kind=behavior_byte(g_edi+PC_ACTOR_CLASS);
        g_ecx=behavior_al(g_ecx,kind);
        if (kind==FC_CLASS_PLAYER || kind==FC_CLASS_PLAYER_PROXY) {
            uint32_t base=g_edi;
            if (kind==FC_CLASS_PLAYER_PROXY) base=g_ecx=behavior_word(g_edi+PC_PROXY_OWNER);
            g_edx=behavior_word(base+PC_ACTOR_PLAYER);
            if ((int32_t)behavior_i16(g_edx+PC_FLIGHT_PLAYER_TIMER)>0)
                behavior_store(g_esi+PC_FLIGHT_MODE,FC_GUIDANCE_STRAIGHT);
        }
    }
    /* Bias the normalized direction, then replace the comparison
       distance with the result of the second normalization. */
    if (behavior_word(g_esi+PC_FLIGHT_MODE)==FC_GUIDANCE_BIASED) {
        uint32_t start=MEM32(f+0x1c);
        player_add(start,FC_FLIGHT_BIAS_Y);
        MEM32(f+0x1c)=g_ebx=start+FC_FLIGHT_BIAS_Y;
        g_eax=f+0x18;
        BEHAVIOR_INVOKE(f,0x4237f8,FC_ENTRY(fc_guest_guidance),g_eax);
    }
}

static void flight_bank(uint32_t f) {
    uint32_t x=behavior_word(g_esi+PC_FLIGHT_DIRECTION);
    uint32_t y=behavior_word(g_esi+PC_FLIGHT_DIRECTION+4);
    g_ebp=g_esi+PC_FLIGHT_DIRECTION;
    MEM32(f+0x3c)=MEM32(f+0x18)-x;
    g_eax=behavior_word(g_esi+PC_FLIGHT_DIRECTION+8);
    MEM32(f+0x40)=g_ecx=MEM32(f+0x1c)-y;
    g_edx=MEM32(f+0x20);
    player_sub(g_edx,g_eax);
    MEM32(f+0x44)=g_edx=g_edx-g_eax;
    g_eax=f+0x18;
    BEHAVIOR_INVOKE(f,0x42386b,FC_ENTRY(fc_guest_smooth_vector_history),g_eax,g_ebp);
    BEHAVIOR_INVOKE(f,0x423874,FC_ENTRY(fc_guest_normalize),g_ebp);
    g_ecx=f+0x3c;
    g_ebp=MEM32(f+0x40);
    player_add(g_ebp,0x2000);
    MEM32(f+0x40)=g_ebp=g_ebp+0x2000;
    BEHAVIOR_INVOKE(f,0x42388f,FC_ENTRY(fc_guest_normalize),g_ecx);
    g_edx=g_esi+PC_FLIGHT_BANK;
    g_eax=f+0x3c;
    BEHAVIOR_INVOKE(f,0x4238a3,FC_ENTRY(fc_guest_smooth_vector_history),g_eax,g_edx);
}

static void flight_track(uint32_t f) {
    flight_age(f);
    g_edi=behavior_word(g_esi+PC_FLIGHT_TARGET);
    if (!g_edi) {
        player_test(0);
        behavior_store(g_esi+PC_FLIGHT_MODE,FC_GUIDANCE_STRAIGHT);
        return;
    }
    g_ecx=behavior_word(g_edi+PC_ACTOR_ID);
    g_eax=behavior_word(g_esi+PC_FLIGHT_TARGET_ID);
    if (g_ecx!=g_eax) {
        player_test(g_edi=0);
        behavior_store(g_esi+PC_FLIGHT_MODE,FC_GUIDANCE_STRAIGHT);
        return;
    }
    flight_aim(f);
    g_ebx=MEM32(f+20);
    FcFlightAim aim=fc_flight_aim(g_ebx,g_eax);
    if (aim.steering==FC_FLIGHT_BLEND) {
        flight_bank(f);
        return;
    }
    player_sub(g_eax,FC_FLIGHT_RELEASE_DISTANCE);
    g_ebx=aim.step;
    if (aim.steering==FC_FLIGHT_RELEASE) {
        behavior_store(g_esi+PC_FLIGHT_MODE,FC_GUIDANCE_STRAIGHT);
        return;
    }
    g_edx=MEM32(f+0x18);
    g_eax=MEM32(f+0x1c);
    g_ecx=g_esi+PC_FLIGHT_DIRECTION;
    behavior_store(g_ecx,g_edx);
    g_edx=MEM32(f+0x20);
    behavior_store(g_ecx+4,g_eax);
    behavior_store(g_ecx+8,g_edx);
}

static void flight_clearance(uint32_t f) {
    g_eax=behavior_word(g_esi+PC_FLIGHT_MODE);
    g_ebx=FC_GUIDANCE_BIASED;
    if (g_eax==FC_GUIDANCE_BIASED) behavior_store(g_esi+PC_FLIGHT_MODE,FC_GUIDANCE_TRACK);
    player_test(g_edi);
    if (!g_edi) return;
    g_edx=f+0x30;
    BEHAVIOR_INVOKE(f,0x4238ea,FC_ENTRY(fc_guest_distancexz),g_ebp,g_edx);
    player_sub(g_eax,FC_FLIGHT_FIELD_NEAR);
    if ((int32_t)g_eax<=FC_FLIGHT_FIELD_NEAR) return;
    BEHAVIOR_INVOKE(f,0x4238fa,FC_ENTRY(fc_guest_flightheight),g_ebp);
    g_ecx=behavior_word(g_esi+PC_ACTOR_Y);
    FcFlightClearance clearance=fc_flight_clearance(g_ecx,g_eax);
    g_edx=clearance.gap;
    player_sub(g_edx,FC_FLIGHT_MIN_CLEARANCE);
    if (!clearance.raise) return;
    g_eax=behavior_word(g_esi+PC_FLIGHT_SPEED);
    FcFlightDecay decay=fc_flight_decay(g_eax);
    g_ecx=clearance.raised_y;
    g_edx=decay.sign;
    behavior_store(g_esi+PC_ACTOR_Y,g_ecx);
    uint32_t adjusted=g_eax-g_edx;
    g_eax=decay.speed;
    player_shift(g_eax,adjusted&1);
    behavior_store(g_esi+PC_FLIGHT_SPEED,g_eax);
    behavior_store(g_esi+PC_FLIGHT_MODE,g_ebx);
}

static void flight_advance(uint32_t f) {
    g_ebp=g_esi+PC_ACTOR_X;
    g_ecx=g_esi+PC_FLIGHT_DIRECTION;
    BEHAVIOR_INVOKE(f,0x4238b5,FC_ENTRY(fc_guest_advance_coarse),g_ebp,g_ecx,g_ebx,g_ebp);
    g_eax=behavior_al(g_eax,behavior_byte(g_esi+PC_FLIGHT_SUBTYPE));
    player_flags(FK_NARROW(FK_CMP,24),g_eax<<24,FC_PROJECTILE_FIELD<<24,(g_eax&255)<FC_PROJECTILE_FIELD);
    if ((g_eax&255)==FC_PROJECTILE_FIELD) flight_clearance(f);
    g_eax=f+0x54;
    g_edi=g_esi+PC_FLIGHT_PREVIOUS;
    BEHAVIOR_INVOKE(f,0x423942,FC_ENTRY(fc_guest_gridwalk),g_edi,g_ebp,g_eax,0,0);
    player_test(g_eax);
    if (g_eax) {
        g_ecx=MEM32(f+0x54);
        g_edx=MEM32(f+0x58);
        g_eax=MEM32(f+0x5c);
        behavior_store(g_ebp,g_ecx);
        behavior_store(g_ebp+4,g_edx);
        behavior_store16(g_esi+PC_ACTOR_HEALTH,UINT16_MAX);
        behavior_store(g_ebp+8,g_eax);
        return;
    }
    BEHAVIOR_INVOKE(f,0x423972,FC_ENTRY(fc_guest_floorquery),g_ebp,0,0,0);
    g_ecx=behavior_word(g_esi+PC_ACTOR_Y);
    if ((int32_t)g_ecx>=(int32_t)g_eax) return;
    /* The game halves the wrapped sum with a signed shift, rounding
       down at negative odd coordinates. */
    g_edx=behavior_word(g_edi);
    g_eax=behavior_word(g_esi+PC_ACTOR_X);
    uint32_t midpoint=fc_flight_midpoint(g_edx,g_eax);
    g_eax=behavior_word(g_esi+PC_FLIGHT_PREVIOUS+4);
    behavior_store(g_esi+PC_ACTOR_X,midpoint);
    g_edx=behavior_word(g_esi+PC_ACTOR_Z);
    g_eax=fc_flight_midpoint(g_eax,g_ecx);
    g_ecx=fc_flight_midpoint(behavior_word(g_esi+PC_FLIGHT_PREVIOUS+8),g_edx);
    behavior_store16(g_esi+PC_ACTOR_HEALTH,UINT16_MAX);
    behavior_store(g_esi+PC_ACTOR_Y,g_eax);
    behavior_store(g_esi+PC_ACTOR_Z,g_ecx);
}

static void flight_orient(uint32_t f) {
    g_eax=behavior_word(g_esi+PC_FLIGHT_BANK+4);
    g_edx=behavior_word(g_esi+PC_FLIGHT_BANK);
    g_ecx=behavior_word(g_esi+PC_FLIGHT_BANK+8);
    MEM32(f+0x28)=g_eax=g_eax+0x20000;
    g_eax=behavior_al(g_eax,behavior_byte(g_esi+PC_FLIGHT_OPTIONS));
    impact_test(g_eax,FC_FLIGHT_SPIN);
    MEM32(f+0x24)=g_edx;
    MEM32(f+0x2c)=g_ecx;
    g_edi=g_esi+PC_ACTOR_BASIS;
    if (g_eax&FC_FLIGHT_SPIN) {
        uint32_t elapsed=MEM32(f+0x98);
        uint32_t angle=behavior_half(g_esi+PC_FLIGHT_SPIN);
        uint32_t raw=fc_shift_signed(elapsed<<12,6);
        player_flags(FK_TEST,behavior_lo(raw,raw+angle),4095,0);
        g_edx=g_eax=fc_flight_spin(angle,elapsed);
        behavior_store16(g_esi+PC_FLIGHT_SPIN,g_eax);
        BEHAVIOR_INVOKE(f,0x423a09,FC_ENTRY(fc_guest_worldbasis),0,0,g_edx,g_edi);
        g_eax=f+0x6c;
        g_ecx=f+0x24;
        g_edx=g_esi+PC_FLIGHT_DIRECTION;
        BEHAVIOR_INVOKE(f,0x423a1f,FC_ENTRY(fc_guest_forward_up),g_edx,g_ecx,g_eax);
        g_eax=f+0x6c;
        BEHAVIOR_INVOKE(f,0x423a30,FC_ENTRY(fc_guest_transform_many),g_eax,g_edi,g_edi,3);
    } else {
        g_ecx=f+0x24;
        g_edx=g_esi+PC_FLIGHT_DIRECTION;
        BEHAVIOR_INVOKE(f,0x423a47,FC_ENTRY(fc_guest_forward_up),g_edx,g_ecx,g_edi);
    }
}

static void flight_publish_center(uint32_t f) {
    g_edx=MEM32(f+16);
    uint32_t index=behavior_i16(g_esi+PC_FLIGHT_FRAME);
    g_eax=behavior_word(g_edx);
    g_ecx=index*PC_FLIGHT_BOUND_STRIDE;
    player_shift(g_ecx,(index>>28)&1);
    g_edx=behavior_word(g_eax+PC_FLIGHT_MODEL_BOUNDS);
    g_eax=g_ecx+g_edx+PC_FLIGHT_BOUND_POINT;
    BEHAVIOR_INVOKE(f,0x423a69,FC_ENTRY(fc_guest_model_point),g_edi,g_eax,g_esi+PC_ACTOR_BOUND_CENTER);
    behavior_return(f+16);
    player_add(f+16,128);
    g_esp=f+148;
}

/* Resume inside the same simulation step. A contact, expired range
   or unknown mode can still require a new pose and bound center. */
static void flight_step(uint32_t f,enum FcFlightStage part) {
    if (part==FC_FLIGHT_LIFT) flight_lift(f);
    else if (part==FC_FLIGHT_TRACK) flight_track(f);
    if (part<=FC_FLIGHT_ADVANCE) flight_advance(f);
    if (part<=FC_FLIGHT_ORIENT) flight_orient(f);
    flight_publish_center(f);
}
void fc_guest_missilestep(void) {
    uint32_t f=g_esp-144;
    behavior_save(f+16);
    g_esi=MEM32(f+148);
    g_ebp=0;
    enum FcFlightStage part=flight_begin(f);
    flight_step(f,part);
}
void fc_guest_resume_missilestep_0(void) { flight_step(g_esp,FC_FLIGHT_LIFT); }
void fc_guest_resume_missilestep_1(void) { flight_step(g_esp,FC_FLIGHT_TRACK); }
void fc_guest_resume_missilestep_2(void) { flight_step(g_esp,FC_FLIGHT_ADVANCE); }
void fc_guest_resume_missilestep_3(void) { flight_step(g_esp,FC_FLIGHT_ORIENT); }
void fc_guest_resume_missilestep_4(void) { flight_step(g_esp,FC_FLIGHT_CENTER); }

/* Return the first row matching the equipped menu ID. A primary and
   its boost can route to completely different kinds of projectile. */
void fc_guest_firelookup(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    uint32_t count=behavior_word(PC_WEAPON_COUNT);
    if ((int32_t)count>0) {
        g_edx=behavior_al(g_edx,MEM8(sp+4));
        g_ecx=pc_weapon_definition(0);
        for (uint32_t i=0;i<count;i++,g_ecx+=PC_WEAPON_BYTES) {
            if (behavior_byte(g_ecx+PC_WEAPON_ID)!=(g_edx&255)) continue;
            g_eax=g_ecx;
            g_ecx=7*i;
            player_sub(8*i,i);
            g_esp=sp+4;
            return;
        }
    }
    player_test(g_eax=0);
    g_esp=sp+4;
}

void fc_guest_requestscan(void) {
    g_eax=behavior_word(MEM32(g_esp+4)+4);
    if (g_eax) {
        g_ecx=MEM32(g_esp+8);
        g_edx=behavior_al(g_edx,2);
        do {
            if (behavior_word(g_eax+8)==g_ecx) {
                unsigned flags=behavior_byte(g_eax+40);
                if (!(flags&2)) {
                    player_flags(FK_NARROW(FK_TEST,24),flags<<24,2u<<24,0);
                    g_esp+=4;
                    return;
                }
            }
            g_eax=behavior_word(g_eax);
        } while (g_eax);
    }
    player_test(0);
    g_esp+=4;
}

void fc_guest_shotflash(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    g_esi=MEM32(sp+4);
    BEHAVIOR_INVOKE(sp-8,0x44b577,FC_ENTRY(fc_guest_matches_player_impact),g_esi);
    g_edi=MEM32(sp+8);
    uint32_t related=g_eax;
    g_eax=behavior_al(g_eax,behavior_byte(g_edi+15));
    BEHAVIOR_INVOKE(sp-8,0x44b58d,FC_ENTRY(fc_guest_effectrequest),g_esi,g_eax,0,related,0);
    player_test(g_eax);
    if (g_eax) {
        g_eax=behavior_word(g_eax+32);
        unsigned type=behavior_byte(g_eax+4);
        player_flags(FK_NARROW(FK_CMP,24),type<<24,92u<<24,type<92);
        if (type==92) {
            g_ecx=behavior_lo(g_ecx,behavior_half(g_edi));
            behavior_store16(g_eax+46,g_ecx);
        }
    }
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

#include "native_field.h"
/* This burst creates a mine with the supplied scan radius and the raw
   lifetime. The ordinary mine request applies random jitter instead. */
void fc_guest_shellburst(void) {
    uint32_t sp=g_esp,p=sp-96;
    g_ecx=MEM32(sp+16);
    MEM32(p+8)=p+16;
    uint32_t number=behavior_half(g_ecx+PC_ACTOR_NUMBER);
    MEM32(p-4)=g_ebx;
    unsigned kind=behavior_byte(g_ecx+PC_ACTOR_CLASS);
    MEM32(p-8)=g_esi;
    MEM32(p)=pc_constructed_callback(FC_CLASS_MINE);
    MEM32(p+4)=MEM32(p+12)=0;
    MEM32(p+16)=fc_projectile_number(number,kind);
    MEM8(p+45)=behavior_byte(g_ecx+PC_ACTOR_GROUP);
    uint32_t owner=behavior_word(g_ecx+PC_ACTOR_FLAGS);
    MEM8(p+44)=behavior_byte(g_ecx+PC_ACTOR_TEAM);
    MEM32(p+36)=fc_field_flags(MEM32(sp+20),owner);
    MEM8(p+20)=FC_CLASS_MINE;
    MEM16(p+40)=1000;
    uint32_t spec=MEM32(sp+4);
    MEM16(p+42)=behavior_half(spec);
    MEM8(p+88)=behavior_byte(pc_shot_field(spec,PC_SHOT_BANDS));
    uint32_t scale=behavior_i16(pc_shot_field(spec,PC_SHOT_SPREAD));
    MEM32(p+72)=scale<<4;
    player_shift(scale<<4,(scale>>28)&1);
    MEM8(p+46)=MEM8(p+47)=0;
    MEM16(p+50)=0;
    uint32_t object=behavior_word(MEM32(sp+8));
    MEM32(p+68)=0x10000;
    object=behavior_word(object);
    g_ebx=behavior_al(g_ebx,behavior_byte(pc_shot_field(spec,PC_SHOT_CHANNEL)));
    MEM32(p+52)=object;
    g_esi=behavior_i16(pc_shot_field(spec,PC_SHOT_MINE_LIFETIME));
    MEM32(p+84)=g_ecx;
    MEM16(p+90)=behavior_half(pc_shot_field(spec,PC_SHOT_MINE_RADIUS));
    uint32_t origin=MEM32(sp+12);
    MEM32(p+76)=~0u;
    MEM8(p+49)=g_ebx;
    MEM32(p+24)=behavior_word(origin);
    MEM32(p+80)=g_esi;
    MEM8(p+48)=0;
    MEM32(p+28)=behavior_word(origin+4);
    g_edx=0;
    MEM32(p+56)=0;
    g_ecx=p;
    MEM32(p+32)=g_eax=behavior_word(origin+8);
    MEM32(p+60)=MEM32(p+64)=0;
    BEHAVIOR_INVOKE(p-8,0x44d7a9,FC_ENTRY(fc_guest_createactor),p);
    g_esi=MEM32(p-8);
    g_ebx=MEM32(p-4);
    player_add(p,96);
    g_esp=sp+4;
}

static uint32_t area_record(uint32_t f) {
    for (g_esi=0;g_esi<PC_PULSE_SLOT_COUNT;g_esi++) {
        uint32_t slot=PC_PULSE_SLOTS+4*g_esi;
        g_edx=behavior_word(slot);
        if (g_edx && behavior_word(g_edx+PC_PULSE_OWNER)==g_edi) {
            g_eax=slot;
            g_ecx=behavior_word(slot);
            if (g_ecx) return g_ecx;
            break;
        }
    }
    if (g_esi==PC_PULSE_SLOT_COUNT) g_eax=PC_PULSE_SLOT_END;
    player_test(g_ecx=0);
    BEHAVIOR_INVOKE(f,0x44c22b,FC_ENTRY(fc_guest_reservearea),g_edi,0);
    g_ecx=g_eax;
    if (!g_ecx) return 0;
    g_esi=MEM32(f+24);
    g_eax=behavior_lo(g_eax,behavior_half(g_esi+2));
    behavior_store16(g_ecx+PC_PULSE_GOAL,g_eax);
    g_edx=behavior_lo(g_edx,behavior_half(g_esi+4));
    behavior_store16(g_ecx+PC_PULSE_BOX_LIMIT,g_edx);
    if ((int16_t)g_edx<(int16_t)g_eax) {
        FcAreaLimit limit=fc_area_limit((uint16_t)g_eax);
        g_edx=limit.value;
        g_eax=limit.correction;
        behavior_store16(g_ecx+PC_PULSE_BOX_LIMIT,g_edx);
    }
    g_edx=behavior_lo(g_edx,behavior_half(g_esi));
    behavior_store16(g_ecx+PC_PULSE_AMOUNT,g_edx);
    return g_ecx;
}

static void configure_player_pulse(uint32_t f) {
    uint32_t drain_interval=behavior_i16(g_esi+10);
    uint32_t index=behavior_word(g_ecx+PC_PULSE_WEAPON_SLOT);
    behavior_store(g_ecx+PC_PULSE_INTERVAL,drain_interval);
    uint32_t data=behavior_word(g_edi+PC_ACTOR_PLAYER);
    int boosted=fc_ready_bank((int16_t)behavior_i16(pc_ammo(data,index,FC_AMMO_BOOST)));
    /* The two flags share a bit number, but live in different
       records. A boost enables links and removes the forward gate. */
    g_eax=behavior_word(g_ecx+PC_PULSE_DOME);
    if (boosted)
        behavior_store8(g_ecx+PC_PULSE_FLAGS,behavior_byte(g_ecx+PC_PULSE_FLAGS)|PC_PULSE_LINKS);
    else
        behavior_store16(g_ecx+PC_PULSE_FLAGS,behavior_half(g_ecx+PC_PULSE_FLAGS)&~PC_PULSE_LINKS);
    uint32_t mask=behavior_byte(g_eax+PC_DOME_FLAGS);
    behavior_store8(g_eax+PC_DOME_FLAGS,
                    boosted?mask&~FC_DOME_FORWARD:mask|FC_DOME_FORWARD);
    g_edx=behavior_lo(index,behavior_half(g_esi+14));
    behavior_store16(g_ecx+PC_PULSE_GOAL,g_edx);
    g_eax=behavior_lo(g_eax,behavior_half(g_esi+16));
    player_flags(FK_NARROW(FK_CMP,16),g_eax<<16,g_edx<<16,(uint16_t)g_eax<(uint16_t)g_edx);
    behavior_store16(g_ecx+PC_PULSE_BOX_LIMIT,g_eax);
    if ((int16_t)g_eax<(int16_t)g_edx) {
        FcAreaLimit limit=fc_area_limit((uint16_t)g_edx);
        player_add(limit.before_adjustment,limit.correction);
        g_edx=limit.value;
        g_eax=limit.correction;
        behavior_store16(g_ecx+PC_PULSE_BOX_LIMIT,g_edx);
    }
    g_edx=behavior_lo(g_edx,behavior_half(g_esi+12));
    MEM8(f+15)=1;
    behavior_store16(g_ecx+PC_PULSE_AMOUNT,g_edx);
    g_eax=behavior_al(g_eax,1);
}

static void area_refresh(uint32_t f) {
    uint32_t kind=behavior_byte(g_edi+PC_ACTOR_CLASS);
    g_eax=behavior_al(g_eax,kind);
    g_ebx=1;
    if (kind!=FC_CLASS_PLAYER || !(g_esi=MEM32(f+28))) {
        uint32_t expiry=behavior_word(PC_MISSION_CLOCK)+120;
        uint32_t state=behavior_half(g_ecx+PC_PULSE_FLAGS)|PC_PULSE_ACTIVE;
        player_flags(FK_NARROW(FK_TEST,16),state<<16,state<<16,0);
        behavior_store16(g_ecx+PC_PULSE_FLAGS,state);
        behavior_store(g_ecx+PC_PULSE_DEADLINE,expiry);
        g_eax=behavior_al(expiry,0);
        return;
    }
    g_eax=behavior_word(PC_MISSION_CLOCK);
    if (fc_area_available(g_eax,behavior_word(g_ecx+PC_PULSE_DEADLINE))) {
        g_eax=behavior_lo(g_eax,behavior_half(g_ecx+PC_PULSE_FLAGS));
        /* Switching off clears the upper half too. */
        g_eax=(g_eax&PC_PULSE_ACTIVE) ? g_eax&(uint16_t)~PC_PULSE_ACTIVE
                                      : g_eax|PC_PULSE_ACTIVE;
        behavior_store16(g_ecx+PC_PULSE_FLAGS,g_eax);
    }
    g_edx=behavior_word(PC_MISSION_CLOCK)+60;
    g_eax=behavior_al(g_eax,behavior_byte(g_ecx+PC_PULSE_FLAGS));
    player_flags(FK_NARROW(FK_TEST,24),(uint32_t)PC_PULSE_ACTIVE<<24,g_eax<<24,0);
    behavior_store(g_ecx+PC_PULSE_DEADLINE,g_edx);
    if (g_eax&PC_PULSE_ACTIVE) configure_player_pulse(f);
    else g_eax=behavior_al(g_eax,0);
}

void fc_guest_areaeffect(void) {
    uint32_t f=g_esp-16;
    MEM32(f+12)=g_ecx;
    MEM32(f+8)=g_ebx;
    MEM32(f+4)=g_esi;
    MEM32(f)=g_edi;
    g_edi=MEM32(f+20);
    MEM8(f+15)=0;
    if (area_record(f)) area_refresh(f);
    else player_flags(FK_NARROW(FK_TEST,24),0,0,0);
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    g_ecx=MEM32(f+12);
    g_esp=f+20;
}

static void shot_transform(uint32_t f) {
    g_eax=MEM32(f+0x74);
    player_test(g_eax);
    if (!g_eax) {
        behavior_copy(f+0x38,g_edi+4,9);
        g_edi=f+0x5c;
        g_esi=MEM32(f+0x6c);
        g_ecx=0;
        return;
    }
    uint32_t rate=behavior_i16(g_ebx+6);
    if ((int32_t)rate>0) {
        uint32_t speed=behavior_word(g_eax+0x84);
        uint32_t direction=g_eax+0x78;
        uint32_t position=g_eax+0x5c;
        g_edx=f+0x10;
        uint32_t spread=behavior_i16(g_ebx+10)<<4;
        g_ecx=rate<<4;
        player_shift(g_ecx,(rate>>28)&1);
        g_eax=f+0x2c;
        BEHAVIOR_INVOKE(f,0x44b674,FC_ENTRY(fc_guest_leadpoint),g_eax,g_edx,g_ecx,spread,
                        position,direction,speed);
    } else {
        uint32_t x=behavior_word(g_eax+0x5c);
        g_edi=MEM32(f+0x34);
        g_edx=behavior_word(g_eax+0x60);
        g_eax=behavior_word(g_eax+0x64);
        MEM32(f+16)=x-MEM32(f+0x2c);
        MEM32(f+20)=g_edx=g_edx-MEM32(f+0x30);
        g_ecx=f+16;
        player_sub(g_eax,g_edi);
        MEM32(f+24)=g_eax=g_eax-g_edi;
        BEHAVIOR_INVOKE(f,0x44b6aa,FC_ENTRY(fc_guest_normalize),g_ecx);
    }
    g_edx=f+0x38;
    g_eax=f+0x10;
    BEHAVIOR_INVOKE(f,0x44b6bc,FC_ENTRY(fc_guest_forward),g_eax,g_edx);
}

/* Both slot changes perform their own lookup. The first can change
   the value seen by the second and must remain visible to the bus. */
static void shot_slot(uint32_t f) {
    BEHAVIOR_INVOKE(f,0x44b6d9,FC_ENTRY(fc_guest_matches_player_impact),g_esi);
    g_ecx=behavior_byte(g_ebx+15);
    g_eax=PC_FX_MODES+fc_effect_bank_offset(g_eax,g_ecx);
    uint32_t flags=behavior_byte(g_eax);
    g_ecx=flags&~4u;
    player_flags(FK_NARROW(FK_TEST,24),flags<<24,251u<<24,0);
    behavior_store8(g_eax,g_ecx);
    BEHAVIOR_INVOKE(f,0x44b6ff,FC_ENTRY(fc_guest_matches_player_impact),g_esi);
    uint32_t id=behavior_byte(g_ebx+15);
    uint32_t slot=PC_FX_MODES+fc_effect_bank_offset(g_eax,id);
    behavior_store8(slot,behavior_byte(slot)|1);
    g_ecx=g_ebp+0x20;
    behavior_store(g_ebp+0x24,0x44b7b0);
    behavior_store(g_ecx,g_ebp);
    uint32_t token=g_ecx;
    uint32_t related=g_eax;
    g_ecx=behavior_al(g_ecx,behavior_byte(g_ebx+15));
    uint32_t mask=MEM8(f+0x65)?~0u:0;
    g_eax=f+0x1c;
    player_flags(FK_TEST,mask,g_eax,0);
    g_edx=mask&g_eax;
    BEHAVIOR_INVOKE(f,0x44b749,FC_ENTRY(fc_guest_effectrequest),0,g_ecx,g_edx,related,token);
}

static int shot_open(uint32_t f) {
    g_edi=MEM32(f+0x78);
    MEM8(f+0x65)=12;
    if (!g_edi) return 0;
    g_ebx=behavior_al(g_ebx,MEM8(f+0x7c));
    if (g_ebx&128) return 0;
    player_flags(FK_NARROW(FK_TEST,24),g_ebx<<24,g_ebx<<24,0);
    BEHAVIOR_INVOKE(f,0x44b5f5,FC_ENTRY(fc_guest_recordtake),0x4a2c50);
    g_ebp=g_eax;
    if (!g_ebp) return 0;
    player_test(g_ebp);
    g_ecx=g_ebx&255;
    g_eax=f+0x2c;
    BEHAVIOR_INVOKE(f,0x44b611,FC_ENTRY(fc_guest_frame_socket),g_edi,g_ecx,g_eax);
    g_ebx=MEM32(f+0x80);
    g_edx=g_ebp+0x2c;
    behavior_store(g_edx,MEM32(f+0x2c));
    g_ecx=MEM32(f+0x30);
    behavior_store(g_edx+4,g_ecx);
    behavior_store(g_edx+8,MEM32(f+0x34));
    shot_transform(f);
    shot_slot(f);
    if (!g_eax) {
        behavior_store8(g_ebp+40,1);
        return 0;
    }
    g_edx=behavior_al(g_edx,behavior_byte(g_ebx+19));
    behavior_store8(g_ebp+43,g_edx);
    behavior_store16(g_ebp+28,behavior_half(g_ebx));
    behavior_store(g_ebp+8,g_esi);
    g_ecx=behavior_al(g_ecx,behavior_byte(g_ebx+14));
    behavior_store8(g_ebp+40,0);
    behavior_store8(g_ebp+30,g_ecx);
    behavior_store8(g_ebp+42,0);
    if (g_esi) {
        g_edx=behavior_word(g_esi+8);
        behavior_store(g_ebp+20,g_edx);
    }
    behavior_store8(g_ebp+41,0);
    return 1;
}

void fc_guest_shotqueue(void) {
    uint32_t sp=g_esp,f=sp-104;
    player_sub(sp,88);
    behavior_save(sp-88);
    g_esi=MEM32(sp+4);
    BEHAVIOR_INVOKE(f,0x44b5c1,FC_ENTRY(fc_guest_requestscan),0x4a2c50,g_esi);
    g_ebp=g_eax;
    if (g_ebp || shot_open(f)) {
        g_eax=MEM32(f+0x74);
        behavior_store(g_ebp+24,150);
        behavior_store(g_ebp+4,g_eax);
        if (g_eax) {
            g_eax=behavior_word(g_eax+8);
            behavior_store(g_ebp+16,g_eax);
        }
    }
    behavior_return(sp-88);
    player_add(sp-88,88);
    g_esp=sp+4;
}

/* The selector has 14 live continuation addresses. Keep partial
   calls (notably the five arguments already pushed at 4593EC)
   distinct from complete request entries. */
static void request_leave(uint32_t f) {
    behavior_return(f+16);
    player_add(f+16,132);
    g_esp=f+152;
}

static void request_flash(uint32_t f) {
    behavior_call(0x4593ec,FC_ENTRY(fc_guest_effectrequest),f-24,5);
    g_eax=behavior_al(g_eax,1);
    request_leave(f);
}

static void request_finish(uint32_t f) {
    g_edi=MEM32(f+16);
    if (g_edi && (behavior_byte(g_esi+PC_VARIANT_FLAGS)&4)) {
        uint32_t data=MEM32(f+20);
        behavior_store(data+PC_WEAPON_PENDING,g_edi);
        behavior_store(data+PC_WEAPON_GENERATION,behavior_word(g_edi+PC_ACTOR_ID));
    }
    g_edx=behavior_word(g_ebp+PC_ACTOR_PROXY);
    g_ecx=MEM32(f+0x34);
    g_eax=f+0x1c;
    player_add(g_edx,PC_ACTOR_MODEL);
    g_edx+=PC_ACTOR_MODEL;
    BEHAVIOR_INVOKE(f,0x459390,FC_ENTRY(fc_guest_frame_socket),g_edx,g_ecx,g_eax);
    g_eax=behavior_al(g_eax,behavior_byte(g_esi+PC_SHOT_SOURCE_EFFECT));
    if (!(g_eax&255)) {
        g_eax=behavior_al(g_eax,1);
        request_leave(f);
        return;
    }
    player_test(g_edi);
    MEM32(f-4)=0;
    MEM32(f-8)=1;
    if (g_edi) MEM32(f-12)=0;
    else {
        MEM32(f+0x58)=MEM32(f+0x1c);
        MEM32(f+0x5c)=MEM32(f+0x20);
        MEM32(f+0x60)=MEM32(f+0x24);
        g_edx=MEM32(f+0x38);
        MEM32(f+0x8c)=g_edx;
        MEM8(f+0x90)=0;
        MEM8(f+0x91)=100;
        MEM32(f-12)=g_ecx=f+0x48;
    }
    MEM32(f-16)=g_eax;
    MEM32(f-20)=g_edi;
    request_flash(f);
}

static void request_publish(uint32_t f) {
    uint32_t options=g_eax,target=g_edx;
    uint32_t effect=MEM32(f+16);
    uint32_t source=behavior_word(g_ebp+PC_ACTOR_PROXY);
    g_edx=f+0x1c;
    g_eax=g_esi+PC_SHOT_AMOUNT;
    BEHAVIOR_INVOKE(f,0x45934f,FC_ENTRY(fc_guest_shotrequest),g_eax,g_ecx,g_edx,f+0x3c,source,
                    target,g_ebx,g_edi,255,0,effect,options);
    MEM32(f+16)=g_eax;
    request_finish(f);
}

static void request_options(uint32_t f) {
    g_eax=fc_request_options(behavior_byte(g_esi+PC_VARIANT_FLAGS));
    g_ecx=behavior_word(MEM32(f+24)+PC_WEAPON_DESCRIPTOR_A);
    player_test(g_ecx);
    if (g_ecx) g_ecx=behavior_word(g_ecx);
    request_publish(f);
}

static void request_effect(uint32_t f) {
    MEM32(f+16)=behavior_byte(g_esi+PC_SHOT_SOURCE_EFFECT);
    request_options(f);
}

static void request_moving(uint32_t f) {
    uint32_t data=MEM32(f+20);
    if (g_edi==2) {
        uint32_t target=behavior_word(data+PC_PLAYER_TARGET);
        uint32_t speed=behavior_word(target+PC_MOTION_SPEED);
        uint32_t spread=behavior_i16(g_esi+PC_SHOT_REACH);
        g_ecx=behavior_i16(g_esi+PC_SHOT_PREDICTION_RATE);
        player_shift(spread<<4,(spread>>28)&1);
        g_edx=f+0x3c;
        g_eax=f+0x1c;
        BEHAVIOR_INVOKE(f,0x4592c1,FC_ENTRY(fc_guest_leadpoint),g_eax,g_edx,g_ecx,spread<<4,
                        f+40,target+PC_MOTION_DIRECTION,speed);
        g_ecx=MEM32(f+20);
        MEM32(f+16)=0;
        /* Prediction used the earlier target. Publish the live one. */
        g_edx=behavior_word(g_ecx+PC_PLAYER_TARGET);
        request_options(f);
    } else {
        g_edx=fc_request_uses_target(g_edi)?behavior_word(data+PC_PLAYER_TARGET):0;
        request_effect(f);
    }
}

static void request_drop(uint32_t f,int arc) {
    uint32_t source;
    if (arc) {
        uint32_t scale=behavior_i16(g_esi+PC_SHOT_REACH)<<4;
        g_edx=f+0x1c;
        uint32_t rate=behavior_i16(g_esi+PC_SHOT_PREDICTION_RATE);
        g_ecx=rate<<4;
        g_eax=f+0x3c;
        player_shift(g_ecx,(rate>>28)&1);
        BEHAVIOR_INVOKE(f,0x459451,FC_ENTRY(fc_guest_higharc),g_ecx,g_eax,g_edx,f+0x28,scale);
        source=behavior_word(g_ebp+PC_ACTOR_PROXY);
        g_ecx=f+0x1c;
    } else source=behavior_word(g_ebp+PC_ACTOR_PROXY);
    uint32_t spec=MEM32(f+24);
    player_add(spec,PC_WEAPON_DESCRIPTOR_A);
    g_eax=arc?g_esi+PC_SHOT_AMOUNT:f+0x1c;
    g_edx=arc?spec+PC_WEAPON_DESCRIPTOR_A:g_esi+PC_SHOT_AMOUNT;
    g_ecx=arc?f+0x1c:spec+PC_WEAPON_DESCRIPTOR_A;
    BEHAVIOR_INVOKE(f,arc?0x459479:0x459421,FC_ENTRY(fc_guest_minerequest),
                    g_esi+PC_SHOT_AMOUNT,spec+PC_WEAPON_DESCRIPTOR_A,f+0x1c,source,f+0x3c,(unsigned)arc,g_ebx);
}

static void request_route(uint32_t f,FcRequest kind) {
    uint32_t target,source,spec;
    switch (kind) {
    case FC_REQUEST_MOVING:request_moving(f);return;
    case FC_REQUEST_DROP:case FC_REQUEST_ARC:
        request_drop(f,kind==FC_REQUEST_ARC);
        break;
    case FC_REQUEST_ALTERNATE: {
        uint32_t effect=behavior_byte(g_esi+PC_SHOT_SOURCE_EFFECT);
        target=behavior_word(MEM32(f+20)+PC_PLAYER_TARGET);
        source=behavior_word(g_ebp+PC_ACTOR_PROXY);
        spec=MEM32(f+24);
        player_add(spec,PC_WEAPON_DESCRIPTOR_A);
        g_edx=g_esi+PC_SHOT_AMOUNT;
        g_eax=f+0x1c;
        g_ecx=spec+PC_WEAPON_DESCRIPTOR_A;
        BEHAVIOR_INVOKE(f,0x4594b7,FC_ENTRY(fc_guest_splitrequest),g_edi,g_edx,g_ecx,g_eax,source,
                        target,f+0x28,g_ebx,effect);
        break;
    }
    case FC_REQUEST_BURST:
        source=behavior_word(g_ebp+PC_ACTOR_PROXY);
        g_edx=MEM32(f+24);
        player_add(g_edx,PC_WEAPON_DESCRIPTOR_A);
        g_edx+=PC_WEAPON_DESCRIPTOR_A;
        g_ecx=f+0x1c;
        g_eax=g_esi+PC_SHOT_AMOUNT;
        BEHAVIOR_INVOKE(f,0x4594e1,FC_ENTRY(fc_guest_shellburst),g_eax,g_edx,g_ecx,source,g_ebx);
        break;
    case FC_REQUEST_TIMED:
        target=behavior_word(MEM32(f+20)+PC_PLAYER_TARGET);
        source=behavior_word(g_ebp+PC_ACTOR_PROXY);
        g_eax=MEM32(f+24);
        player_add(g_eax,PC_WEAPON_DESCRIPTOR_A);
        g_eax+=PC_WEAPON_DESCRIPTOR_A;
        g_edx=f+0x1c;
        g_ecx=g_esi+PC_SHOT_AMOUNT;
        BEHAVIOR_INVOKE(f,0x459518,FC_ENTRY(fc_guest_spawnclassseven),g_ecx,g_eax,g_edx,source,target,f+0x28,g_ebx);
        break;
    case FC_REQUEST_FLASH:
        player_add(g_esi,PC_SHOT_AMOUNT);
        g_esi+=PC_SHOT_AMOUNT;
        BEHAVIOR_INVOKE(f,0x45952e,FC_ENTRY(fc_guest_shotflash),g_ebp,g_esi);
        g_eax=behavior_al(g_eax,1);
        request_leave(f);
        return;
    case FC_REQUEST_QUEUE:
        g_eax=behavior_word(g_ebp+PC_ACTOR_PLAYER);
        g_edx=MEM32(f+0x38);
        player_add(g_esi,PC_SHOT_AMOUNT);
        g_esi+=PC_SHOT_AMOUNT;
        g_ecx=behavior_word(g_eax+PC_PLAYER_TARGET);
        BEHAVIOR_INVOKE(f,0x45955a,FC_ENTRY(fc_guest_shotqueue),g_ebp,g_ebp,g_ecx,g_edx,0,g_esi);
        g_eax=behavior_al(g_eax,1);
        request_leave(f);
        return;
    case FC_REQUEST_AREA:
        spec=g_esi;
        player_add(g_esi,PC_SHOT_AMOUNT);
        g_esi+=PC_SHOT_AMOUNT;
        BEHAVIOR_INVOKE(f,0x459575,FC_ENTRY(fc_guest_areaeffect),g_ebp,g_esi,spec);
        request_leave(f);
        return;
    case FC_REQUEST_DEFAULT:
        request_finish(f);
        return;
    }
    MEM32(f+16)=g_eax;
    request_finish(f);
}

/* Socket parity uses the positive boost count or the low byte of
   primary ammo. Read the bank again after resolving the socket and ID. */
static void request_origin(uint32_t f) {
    g_ebp=MEM32(f+0x98);
    g_esi=MEM32(f+0x9c);
    MEM32(f+20)=g_ebx=behavior_word(g_ebp+PC_ACTOR_PLAYER);
    uint32_t side=behavior_half(pc_ammo(g_ebx,g_esi,FC_AMMO_BOOST));
    g_edi=behavior_lo(g_edi,side);
    if (fc_ready_bank((int16_t)side)==FC_AMMO_PRIMARY)
        g_edi=behavior_al(g_ecx,behavior_byte(pc_ammo(g_ebx,g_esi,FC_AMMO_PRIMARY)));
    player_flags(FK_TEST,g_edi,1,0);
    MEM32(f+0x34)=g_edi=g_edi&1;
    g_edx=9*g_edi;
    g_ecx=f+0x1c;
    MEM32(f+0x38)=g_eax=g_ebx+PC_SHOT_PLAYER_MODEL+PC_SHOT_PLAYER_MODEL_BYTES*g_edi;
    BEHAVIOR_INVOKE(f,0x459158,FC_ENTRY(fc_guest_frame_socket),g_eax,0,g_ecx);
    g_edx=behavior_al(g_edx,behavior_byte(pc_weapon_id(g_ebx,g_esi)));
    BEHAVIOR_INVOKE(f,0x459168,FC_ENTRY(fc_guest_firelookup),g_edx);
    MEM32(f+24)=g_eax;
    if (g_esi==FC_WEAPON_HEAVY) behavior_store16(g_ebx+PC_WEAPON_HEAVY_TIMER+2*g_edi,132);
    g_ecx=behavior_word(g_ebx+PC_PLAYER_TARGET);
    if (g_ecx) {
        MEM32(f+40)=behavior_word(g_ecx+PC_ACTOR_BOUND_CENTER);
        MEM32(f+44)=g_edx=behavior_word(g_ecx+PC_ACTOR_BOUND_CENTER+4);
        MEM32(f+48)=behavior_word(g_ecx+PC_ACTOR_BOUND_CENTER+8);
    } else {
        uint32_t x=behavior_word(g_ebp+PC_MOTION_FACING_X);
        uint32_t y=behavior_word(g_ebp+PC_MOTION_FACING_Y);
        MEM32(f+40)=x+MEM32(f+28);
        MEM32(f+44)=y+MEM32(f+32);
        MEM32(f+48)=g_edx=behavior_word(g_ebp+PC_MOTION_FACING_Z)+MEM32(f+36);
    }
    int16_t boost=(int16_t)behavior_i16(pc_ammo(g_ebx,g_esi,FC_AMMO_BOOST));
    g_esi=pc_variant(g_eax,fc_ready_bank(boost));
    player_test(0);
    g_ecx=behavior_byte(g_esi+PC_VARIANT_SOUND);
    g_edi=g_eax=behavior_byte(g_esi+PC_VARIANT_KIND);
    BEHAVIOR_INVOKE(f,0x4591f1,FC_ENTRY(fc_guest_soundevent),g_ecx,g_ebp);
    /* Keep the aim snapshot from before sound. A lost target turns kind 2
       into a directional shot. A replacement can still supply prediction. */
    if (g_edi==2 && !behavior_word(g_ebx+PC_PLAYER_TARGET)) g_edi=1;
}

void fc_guest_fireselect(void) {
    uint32_t f=g_esp-148;
    g_eax=behavior_word(PC_CADENCE_CAPACITY);
    g_edx=behavior_word(PC_ACTIVE_COUNT);
    behavior_save(f+16);
    g_eax-=g_edx;
    MEM32(f+16)=0;
    if ((int32_t)g_eax<10) {
        g_eax=behavior_al(g_eax,0);
        request_leave(f);
        return;
    }
    request_origin(f);
    if (fc_request_uses_direction(g_edi)) {
        MEM32(f+60)=MEM32(f+40)-MEM32(f+28);
        g_ecx=MEM32(f+48)-MEM32(f+36);
        g_ebx=MEM32(f+32);
        g_edx=f+60;
        g_eax=MEM32(f+44);
        player_sub(g_eax,g_ebx);
        MEM32(f+64)=g_eax=g_eax-g_ebx;
        MEM32(f+68)=g_ecx;
        BEHAVIOR_INVOKE(f,0x459257,FC_ENTRY(fc_guest_normalize),g_edx);
    }
    g_ebx=(behavior_byte(g_esi+PC_VARIANT_FLAGS)&1)?0x80201:0x201;
    g_eax=g_edi-1;
    player_sub(g_eax,20);
    if (g_eax>20) {
        request_finish(f);
        return;
    }
    player_test(0);
    g_ecx=fc_request_selector(g_edi);
    FC_SWITCH(0x459588+4*g_ecx);
    request_route(f,fc_request_route(g_ecx));
}

void fc_guest_resume_fireselect_0(void) { request_moving(g_esp); }
void fc_guest_resume_fireselect_1(void) { request_effect(g_esp); }
void fc_guest_resume_fireselect_2(void) { request_options(g_esp); }
void fc_guest_resume_fireselect_3(void) { request_publish(g_esp); }
void fc_guest_resume_fireselect_4(void) { request_finish(g_esp); }
void fc_guest_resume_fireselect_5(void) { request_flash(g_esp+20); }
void fc_guest_resume_fireselect_6(void) { request_route(g_esp,FC_REQUEST_DROP); }
void fc_guest_resume_fireselect_7(void) { request_route(g_esp,FC_REQUEST_ARC); }
void fc_guest_resume_fireselect_8(void) { request_route(g_esp,FC_REQUEST_ALTERNATE); }
void fc_guest_resume_fireselect_9(void) { request_route(g_esp,FC_REQUEST_BURST); }
void fc_guest_resume_fireselect_10(void) { request_route(g_esp,FC_REQUEST_TIMED); }
void fc_guest_resume_fireselect_11(void) { request_route(g_esp,FC_REQUEST_FLASH); }
void fc_guest_resume_fireselect_12(void) { request_route(g_esp,FC_REQUEST_QUEUE); }
void fc_guest_resume_fireselect_13(void) { request_route(g_esp,FC_REQUEST_AREA); }

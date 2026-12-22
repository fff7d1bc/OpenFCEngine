/* Transport for the PC effect registry, callbacks and actor
   admission. Register and frame updates are retained at every nested
   call, including transient pointers into the caller's own workspace. */
#include "native_generation.h"
#include "native_effectsvc.h"
#include "rendering/models/native_modelsvc.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/actors/actor_callbacks.h"
#include "rewrite_effect_layout.h"
#include "gameplay/weapons/rewrite_pulse_layout.h"
#include "rewrite_dome_layout.h"
#include "native_cloud.h"
#include "rewrite_generation_frame.h"

#ifndef FC_CLASSIFIER
#define FC_CLASSIFIER(address) ((void)0)
#endif

enum {
    GEN_MODE=0x511fb8,
    GEN_FRAGMENT_FREE=0x4a2904, GEN_FRAGMENT_COUNT=0x50e8d8,
    GEN_CLOCK=0x511ee4
};

enum {
    GEN_CREATE=0, GEN_REFRESH=1, GEN_RELEASE=10,
    GEN_DEF_DURATION=0x20, GEN_FX_DURATION=0x16,
    GEN_POSE_TRANSLATION=36, GEN_POSE_BYTES=48
};

/* The descriptor duration and the active countdown are two distinct
   halfwords. Several generators take over timing after creation. */
static inline void gen_set_lifetime(uint32_t owner,uint16_t ticks) {
    generation_store16(owner+PC_FX_FINAL_TIMER,ticks);
    generation_store16(owner+GEN_FX_DURATION,ticks);
}

static inline void gen_fill(uint32_t dst,uint32_t value,unsigned n) {
    for (unsigned i=0;i<n;++i) generation_store(dst+4*i,value);
    g_edi=dst+4*n;
    g_ecx=0;
}

static inline void gen_random(uint32_t frame,uint32_t site) {
    generation_call(site,FC_ENTRY(fc_guest_rng_draw_primary),frame-4,0);
}

enum GenCloud { CLOUD_ORIGIN, CLOUD_SEED, CLOUD_REFRESH, CLOUD_RELEASE, CLOUD_IDLE, CLOUD_DEFAULT };

static void gen_cloud(uint32_t sp,enum GenCloud method) {
    uint32_t f=sp-16;
    if (method==CLOUD_ORIGIN) {
        uint32_t attached=generation_word(g_esi+0x1c);
        uint32_t model=attached?generation_word(attached+0x34):0;
        uint32_t src=(model?model:attached)+0x28;
        player_add(model?model:attached,0x28);
        g_edx=g_esi+0x28;
        generation_store(g_edx,generation_word(src));
        uint32_t y=generation_word(src+4);
        generation_store(g_edx+4,y);
        uint32_t z=generation_word(src+8);
        generation_store(g_edx+8,z);
        g_eax=model?y:z;
        method=CLOUD_SEED;
    }
    if (method==CLOUD_REFRESH) {
        MEM32(f-4)=g_esi+0xe;
        g_edx=generation_word(g_esi+0x1c);
        g_ecx=g_esi+0x34;
        MEM32(f-8)=g_esi+0x12;
        g_eax=generation_word(g_esi+0x20);
        MEM32(f-12)=g_ecx;
        MEM32(f-16)=0;
        MEM32(f-20)=g_edx;
        MEM32(f-24)=0;
        MEM32(f-28)=g_eax;
        generation_call(0x42b29f,FC_ENTRY(fc_guest_socketrefresh),f-32,7);
    }
    if (method==CLOUD_SEED || method==CLOUD_REFRESH) {
        g_ecx=generation_word(g_esi+0xa8);
        if (method==CLOUD_SEED) {
            GENERATION_INVOKE(f,0x42b269,FC_ENTRY(fc_guest_cloudemit),g_esi,g_ecx,1);
            gen_set_lifetime(g_esi,0);
        } else GENERATION_INVOKE(f,0x42b2b1,FC_ENTRY(fc_guest_cloudemit),g_esi,g_ecx,0);
        g_eax=1;
    } else if (method==CLOUD_DEFAULT) {
        GENERATION_INVOKE(f,0x42b2de,FC_ENTRY(fc_guest_effectcommon),g_edi,g_esi,g_ebp,g_ebx);
    } else {
        if (method==CLOUD_RELEASE) GENERATION_INVOKE(f,0x42b2c4,FC_ENTRY(fc_guest_cloudfree),g_esi);
        player_test(g_eax=0);
    }
    fc_frame_return(sp);
}

void fc_guest_cloudcallback(void) {
    uint32_t sp=g_esp;
    fc_frame_save(sp);
    g_ebx=MEM32(sp+16);
    g_ebp=MEM32(sp+12);
    g_esi=MEM32(sp+8);
    g_edi=MEM32(sp+4);
    GENERATION_INVOKE(sp-16,0x42b1f8,FC_ENTRY(fc_guest_effectprefix),g_edi,g_esi,g_ebp,g_ebx);
    if (g_eax) {
        gen_cloud(sp,CLOUD_IDLE);
        return;
    }
    player_sub(g_edi,10);
    enum GenCloud method=CLOUD_DEFAULT;
    if (g_edi<=10) {
        player_test(0);
        switch (g_edi) {
        case 0: method=CLOUD_ORIGIN; g_eax=0; break;
        case 1: method=CLOUD_REFRESH; g_eax=1; break;
        case 7: method=CLOUD_IDLE; g_eax=2; break;
        case 10: method=CLOUD_RELEASE; g_eax=3; break;
        default: g_eax=4; break;
        }
        FC_CLASSIFIER(0x42b300+g_edi);
        FC_SWITCH(0x42b2ec+g_eax*4);
    }
    gen_cloud(sp,method);
}
void fc_guest_resume_cloudcallback_0(void) { gen_cloud(g_esp+16,CLOUD_ORIGIN); }
void fc_guest_resume_cloudcallback_1(void) { gen_cloud(g_esp+16,CLOUD_SEED); }
void fc_guest_resume_cloudcallback_2(void) { gen_cloud(g_esp+16,CLOUD_REFRESH); }
void fc_guest_resume_cloudcallback_3(void) { gen_cloud(g_esp+16,CLOUD_RELEASE); }
void fc_guest_resume_cloudcallback_4(void) { gen_cloud(g_esp+16,CLOUD_IDLE); }
void fc_guest_resume_cloudcallback_5(void) { gen_cloud(g_esp+16,CLOUD_DEFAULT); }

void fc_guest_effectcontrol(void) {
    uint32_t sp=g_esp,bank=MEM32(sp+8)<<8;
    g_ecx=MEM32(sp+4)&255;
    player_add(bank,g_ecx);
    g_eax=PC_FX_MODES+4*(bank+g_ecx);
    g_esp=sp+4;
}

void fc_guest_effectpublish(void) {
    uint32_t sp=g_esp;
    g_eax=generation_word(PC_FX_BANK);
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-8)=g_eax;
    g_ecx=fc_frame_low8(g_ecx,generation_byte(g_esi+PC_FX_DEF_ID));
    MEM32(sp-12)=g_ecx;
    generation_call(0x42c2af,FC_ENTRY(fc_guest_effectcontrol),sp-16,2);
    generation_store8(g_eax,0);
    g_ecx=generation_word(PC_FX_BANK);
    g_edx=fc_effect_slot_index(g_ecx,generation_byte(g_esi+PC_FX_DEF_ID));
    g_eax=generation_word(PC_FX_DEFINITIONS+4*g_edx);
    player_test(g_eax);
    if (g_eax) {
        GENERATION_INVOKE(sp-4,0x42c2d8,FC_ENTRY(fc_guest_poolfree),g_eax);
        g_ecx=generation_word(PC_FX_BANK);
    }
    if (generation_half(g_esi+PC_FX_DEF_REPEATS)==1) {
        generation_store16(g_esi+PC_FX_DEF_PERIOD,0);
        g_ecx=generation_word(PC_FX_BANK);
    }
    if ((int16_t)generation_half(g_esi+PC_FX_DEF_PERIOD)<=0) {
        generation_store16(g_esi+PC_FX_DEF_PERIOD,0);
        generation_store16(g_esi+PC_FX_DEF_REPEATS,0xffff);
        g_ecx=generation_word(PC_FX_BANK);
    }
    g_edx=generation_byte(g_esi+PC_FX_DEF_ID);
    player_add(g_ecx<<8,g_edx);
    g_ecx=fc_effect_slot_index(g_ecx,g_edx);
    generation_store(PC_FX_DEFINITIONS+4*g_ecx,g_esi);
    fc_frame_return_esi(sp);
}

static void gen_start_effect(uint32_t instance) {
    uint32_t definition=generation_word(instance+PC_FX_DEFINITION);
    uint32_t duration=fc_effect_duration(generation_word(definition+GEN_DEF_DURATION));
    generation_store16(instance+GEN_FX_DURATION,duration);
    g_edx=fc_effect_duration(generation_word(definition+PC_FX_DEF_DELAY));
    generation_store16(instance+PC_FX_DELAY,g_edx);
    /* Reload the stored halfword, preserving the high half of the delay. */
    g_edx=fc_frame_low16(g_edx,generation_half(instance+GEN_FX_DURATION));
    g_ecx=fc_effect_interval((int16_t)generation_half(definition+PC_FX_DEF_PERIOD));
    generation_store16(instance+PC_FX_FINAL_TIMER,g_edx);
    generation_store8(instance+PC_FX_FLAGS,0);
    generation_store16(instance+PC_FX_REPEAT_TIMER,g_ecx);
}

/* Mirror the two counts acquired when the effect was bound. The first
   store can change either the mode or the link itself. */
static void gen_release_effect_link(uint32_t instance) {
    g_ecx=instance;
    uint32_t source=generation_word(instance+PC_FX_ATTACHMENT);
    if (!source) return;
    generation_store16(source+PC_FX_LINK_COUNT,generation_half(source+PC_FX_LINK_COUNT)-1);
    if (generation_byte(instance+PC_FX_MODE)&FC_FX_MODE_STOP) return;
    g_ecx=generation_word(instance+PC_FX_ATTACHMENT);
    generation_store16(g_ecx+PC_FX_LINK_RETAINED,generation_half(g_ecx+PC_FX_LINK_RETAINED)-1);
}

void fc_guest_effectprefix(void) {
    uint32_t sp=g_esp;
    switch (MEM32(sp+4)) {
    case GEN_CREATE: gen_start_effect(MEM32(sp+8)); break;
    case GEN_REFRESH: {
        uint32_t instance=MEM32(sp+8);
        unsigned keep=FC_FX_REMOVE|FC_FX_DELAY_DONE|FC_FX_DEFER;
        g_ecx=fc_frame_low8(g_ecx,generation_byte(instance+PC_FX_FLAGS)&keep);
        generation_store8(instance+PC_FX_FLAGS,g_ecx);
        break;
    }
    case GEN_RELEASE: gen_release_effect_link(MEM32(sp+8)); break;
    }
    player_test(g_eax=0);
    g_esp=sp+4;
}

void fc_guest_aggregatequeue(void) {
    uint32_t sp=g_esp;
    g_eax=generation_word(PC_FX_AGGREGATE_POOL);
    MEM32(sp-4)=g_esi;
    player_test(g_eax);
    int queue=g_eax!=0;
    if (queue) {
        g_eax=generation_word(GEN_MODE);
        if (g_eax==4 || g_eax==13) {
            player_sub(g_eax,g_eax);
            queue=0;
        } else player_sub(g_eax,13);
    }
    if (!queue) {
        g_edx=MEM32(sp+4);
        GENERATION_INVOKE(sp-4,0x42e193,FC_ENTRY(fc_guest_triggerstart),g_edx);
    } else {
        g_esi=MEM32(sp+4);
        GENERATION_INVOKE(sp-4,0x42e15e,FC_ENTRY(fc_guest_effectslot),g_esi);
        fc_frame_test8(g_eax,g_eax);
        if ((uint8_t)g_eax) {
            g_eax=generation_word(PC_FX_AGGREGATE_POOL);
            GENERATION_INVOKE(sp-4,0x42e170,FC_ENTRY(fc_guest_pooltake),g_eax);
            player_test(g_eax);
            if (g_eax) {
                generation_store(g_eax+4,g_esi);
                g_ecx=generation_word(PC_FX_AGGREGATE_QUEUE);
                generation_store(g_eax,g_ecx);
                generation_store(PC_FX_AGGREGATE_QUEUE,g_eax);
            }
        }
    }
    fc_frame_return_esi(sp);
}

void fc_guest_aggregatedrain(void) {
    uint32_t sp=g_esp,f=sp-4;
    MEM32(f)=g_esi;
    g_esi=generation_word(PC_FX_AGGREGATE_QUEUE);
    GENERATION_INVOKE(f,0x42e1a9,FC_ENTRY(fc_guest_effectclassify),0);
    GENERATION_INVOKE(f,0x42e1b3,FC_ENTRY(fc_guest_effectclassify),1);
    player_test(g_esi);
    while (g_esi) {
        g_eax=generation_word(g_esi+4);
        GENERATION_INVOKE(f,0x42e1c3,FC_ENTRY(fc_guest_triggerstart),g_eax);
        g_esi=generation_word(g_esi);
        player_test(g_esi);
    }
    g_ecx=generation_word(PC_FX_AGGREGATE_POOL);
    GENERATION_INVOKE(f,0x42e1d8,FC_ENTRY(fc_guest_poolrelease),g_ecx);
    generation_store(PC_FX_AGGREGATE_POOL,0);
    generation_store(PC_FX_AGGREGATE_QUEUE,0);
    fc_frame_return_esi(sp);
}

void fc_guest_effectmark(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+8);
    g_ecx=MEM32(sp+4);
    GENERATION_INVOKE(sp,0x42e3aa,FC_ENTRY(fc_guest_effectcontrol),g_ecx,g_eax);
    g_edx=fc_frame_low8(g_edx,MEM8(sp+12));
    g_ecx=fc_frame_low8(g_ecx,generation_byte(g_eax)|g_edx);
    generation_store8(g_eax,g_ecx);
    g_esp=sp+4;
}

void fc_guest_effectcycle(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    g_ebx=fc_frame_low8(g_ebx,MEM8(sp+8));
    g_ebp=MEM32(sp+12)<<8;
    g_edi=MEM32(sp+4);
    /* The walk deliberately replaces the low byte of its first
       argument. This is visible in the parent's outgoing packet. */
    do {
        g_ecx=MEM32(sp+12);
        player_add(g_edi&255,g_ebp);
        g_edi=(g_edi&255)+g_ebp;
        MEM32(f-4)=4;
        MEM32(f-8)=g_ecx;
        g_esi=generation_word(PC_FX_DEFINITIONS+4*g_edi);
        g_eax=fc_frame_low8(g_eax,generation_byte(g_esi+0x15));
        MEM8(sp+4)=(uint8_t)g_eax;
        g_edi=MEM32(sp+4);
        MEM32(f-12)=g_edi;
        generation_call(0x42e3f5,FC_ENTRY(fc_guest_effectmark),f-16,3);
        g_eax=fc_frame_low8(g_eax,generation_byte(g_esi+0x14));
    } while ((uint8_t)g_eax!=(uint8_t)g_ebx);
    fc_frame_cmp8(g_eax,g_ebx);
    fc_frame_return(sp);
}

/* The visit array holds the first root ID, not a boolean. Re-entering
   this root's chain marks the cycle. Other roots can share successors. */
enum GenChainPhase {
    CHAIN_ROOT, CHAIN_NODE, CHAIN_INTERVAL, CHAIN_ALWAYS, CHAIN_SKIP,
    CHAIN_DURATION, CHAIN_MARK, CHAIN_ADVANCE
};

static void gen_classify_chain(uint32_t f,enum GenChainPhase phase) {
    for (;;) {
        if (phase==CHAIN_NODE) {
            g_edi=MEM32(f+0x14);
            uint32_t slot=g_edi&255;
            g_edx=slot+g_ebp;
            g_esi=generation_word(PC_FX_DEFINITIONS+4*g_edx);
            if (!g_esi) return;
            uint32_t visit=f+0x1c+2*slot;
            if (!MEM16(visit)) generation_store16(visit,g_ebx);
            phase=CHAIN_SKIP;
            if (!generation_half(g_esi+PC_FX_DEF_REPEATS)) {
                uint32_t interval=generation_half(g_esi+PC_FX_DEF_PERIOD);
                if ((int16_t)interval>0) {
                    fc_frame_cmp16(interval,0);
                    phase=CHAIN_MARK;
                }
            }
            if (phase!=CHAIN_MARK) {
                unsigned family=generation_byte(g_esi+PC_FX_DEF_KIND);
                g_eax=family-FC_EFFECT_RIBBON;
                if (g_eax<=FC_EFFECT_LAST_SLOT) FC_SWITCH(0x42e380+4*g_eax);
                switch (fc_effect_route(family).timing) {
                case FC_EFFECT_INTERVAL: phase=CHAIN_INTERVAL; break;
                case FC_EFFECT_DURATION: phase=CHAIN_ALWAYS; break;
                default: break;
                }
            }
        }
        if (phase==CHAIN_INTERVAL) {
            g_eax=generation_half(g_esi+0x48)==0;
            phase=CHAIN_DURATION;
        } else if (phase==CHAIN_ALWAYS || phase==CHAIN_SKIP) {
            g_eax=fc_frame_low8(g_eax,phase==CHAIN_ALWAYS);
            phase=CHAIN_DURATION;
        }
        if (phase==CHAIN_DURATION && (uint8_t)g_eax) {
            g_eax=generation_word(g_esi+GEN_DEF_DURATION);
            if (!g_eax) {
                player_test(g_eax);
                phase=CHAIN_MARK;
            }
        }
        if (phase==CHAIN_MARK) {
            g_eax=MEM32(f+0x220);
            GENERATION_INVOKE(f,0x42e2f6,FC_ENTRY(fc_guest_effectmark),g_edi,g_eax,4);
        }
        g_ecx=fc_frame_low8(g_ecx,generation_byte(g_esi+0x15));
        unsigned next=g_ecx&255;
        if (next) {
            g_edx=next+g_ebp;
            g_esi=generation_word(PC_FX_DEFINITIONS+4*g_edx);
            if (!g_esi) { g_eax=next; return; }
            g_eax=(uint32_t)(int16_t)MEM16(f+0x1c+2*next);
            if (g_eax==g_ebx) {
                g_edx=MEM32(f+0x220);
                fc_frame_test32(g_edi,255);
                g_ecx=g_edi&255;
                MEM32(f-4)=g_edx;
                MEM32(f-8)=g_edi;
                MEM32(f-12)=g_ebx;
                MEM16(f+0x1c+2*g_ecx)=0;
                generation_call(0x42e34a,FC_ENTRY(fc_guest_effectcycle),f-16,3);
                return;
            }
        }
        MEM8(f+0x14)=(uint8_t)next;
        if (!next) return;
        phase=CHAIN_NODE;
    }
}

static void gen_classify_root(uint32_t f) {
    if (!generation_word(g_eax)) return;
    g_ecx=MEM32(f+0x10);
    if (generation_half(g_ecx)) return;
    fc_frame_cmp16(0,0);
    MEM32(f-4)=g_ebp;
    MEM32(f-8)=g_ebx;
    MEM8(f+0x14)=(uint8_t)g_ebx;
    generation_call(0x42e25f,FC_ENTRY(fc_guest_effectcontrol),f-12,2);
    g_ecx=fc_frame_low8(g_ecx,generation_byte(g_eax));
    if ((g_ecx&4) || !(uint8_t)g_ebx) return;
    g_ebp<<=8;
    gen_classify_chain(f,CHAIN_NODE);
}

static void gen_classify(uint32_t f,enum GenChainPhase phase) {
    if (phase==CHAIN_ROOT) {
        g_ebp=MEM32(f+0x220);
        gen_classify_root(f);
    } else if (phase!=CHAIN_ADVANCE) gen_classify_chain(f,phase);
    for (;;) {
        g_eax=MEM32(f+0x18)+4;
        g_edx=MEM32(f+0x10)+2;
        ++g_ebx;
        MEM32(f+0x18)=g_eax;
        MEM32(f+0x10)=g_edx;
        if ((int32_t)g_ebx>=256) break;
        g_ebp=MEM32(f+0x220);
        gen_classify_root(f);
    }
    fc_frame_return(f+16);
    player_add(f+16,0x20c);
    g_esp+=0x20c;
}

void fc_guest_effectclassify(void) {
    uint32_t sp=g_esp,f=sp-540;
    fc_frame_save(f+16);
    g_ebp=MEM32(sp+4);
    gen_fill(f+0x1c,0,128);
    g_ebx=1;
    MEM32(f+0x10)=f+0x1e;
    g_eax=PC_FX_DEFINITIONS+4+(g_ebp<<10);
    MEM32(f+0x18)=g_eax;
    gen_classify_root(f);
    gen_classify(f,CHAIN_ADVANCE);
}
void fc_guest_resume_effectclassify_0(void) { gen_classify(g_esp,CHAIN_ROOT); }
void fc_guest_resume_effectclassify_1(void) { gen_classify(g_esp,CHAIN_NODE); }
void fc_guest_resume_effectclassify_2(void) { gen_classify(g_esp,CHAIN_INTERVAL); }
void fc_guest_resume_effectclassify_3(void) { gen_classify(g_esp,CHAIN_ALWAYS); }
void fc_guest_resume_effectclassify_4(void) { gen_classify(g_esp,CHAIN_SKIP); }
void fc_guest_resume_effectclassify_5(void) { gen_classify(g_esp,CHAIN_DURATION); }
void fc_guest_resume_effectclassify_6(void) { gen_classify(g_esp,CHAIN_MARK); }
void fc_guest_resume_effectclassify_7(void) { gen_classify(g_esp,CHAIN_ADVANCE); }

void fc_guest_uvpair(void) {
    uint32_t sp=g_esp;
    g_ecx=MEM32(sp+4);
    g_eax=g_ecx|((uint32_t)MEM8(sp+8)<<8);
    player_test(g_eax);
    generation_store16(0x4a0750,g_eax);
    g_esp=sp+4;
}

/* A breakup actor borrows the model's component descriptors. Its own
   motion array uses the same stride with a different layout. */
enum {
    BREAKUP_SELECTOR=0xa0, BREAKUP_LIVE=0xa1, BREAKUP_COUNT=0xa2,
    BREAKUP_FLOOR=0xa4, BREAKUP_MASK=0xa8, BREAKUP_MOTION=0xc8,
    BREAKUP_BYTES=0xcc, BREAKUP_MOTION_BYTES=20,
    GEN_MODEL_COMPONENTS=0x14, GEN_MODEL_CHANNELS=0x18, GEN_MODEL_VERTICES=0x1c,
    GEN_MODEL_NORMALS=0x20, GEN_MODEL_COMMANDS=0x24, GEN_MODEL_MATERIALS=0x28,
    COMPONENT_BYTES=20, COMPONENT_FIRST=3, COMPONENT_COUNT=4,
    COMPONENT_FLAGS=7, COMPONENT_LAST=128,
    COMMAND_BYTES=12, COMMAND_VERTICES=4, COMMAND_NORMAL=8
};
_Static_assert(BREAKUP_MASK+32==BREAKUP_MOTION,"command mask ends before motion pointer");

/* The nine signed halfwords are followed by two signed byte rates. */
static inline uint32_t gen_piece_field(uint32_t piece,enum FcPieceLane lane) {
    if (lane==FC_PIECE_YAW_RATE) return piece+19;
    return piece+2*lane;
}
static inline void gen_piece_write(uint32_t piece,enum FcPieceLane lane,uint16_t value) {
    uint32_t field=gen_piece_field(piece,lane);
    if (lane>=FC_PIECE_PITCH_RATE) generation_store8(field,value);
    else generation_store16(field,value);
}

void fc_guest_breakupcreate(void) {
    uint32_t sp=g_esp,packet=sp-32;
    /* The selector occupies a single byte. Preserve its three neighbors. */
    MEM8(packet+12)=MEM8(sp+8);
    MEM32(packet+20)=0;
    MEM32(packet+28)=0;
    MEM32(packet)=MEM32(sp+4);
    g_ecx=MEM32(sp+16);
    MEM32(packet+24)=packet;
    g_eax=MEM32(sp+12);
    g_edx=packet+16;
    MEM32(packet-4)=g_edx;
    /* A piece uses an owner and a fragment selector in place of a
       mission descriptor. gen_piece_owner fills in the class later. */
    MEM32(packet+16)=pc_constructed_callback(FC_CLASS_BREAKUP);
    MEM32(packet+4)=g_eax;
    MEM32(packet+8)=g_ecx;
    player_test(0);
    generation_call(0x429902,FC_ENTRY(fc_guest_assignidentity),packet-8,1);
    player_add(packet,32);
    g_esp=sp+4;
}

enum GenBreakup { PIECE_BYTES, PIECE_INIT, PIECE_UPDATE, PIECE_DRAW,
                  PIECE_FREE, PIECE_READY, PIECE_SKIP };

static void gen_draw_pieces(uint32_t f) {
    g_esi=MEM32(f+12);
    g_eax=fc_frame_low8(g_eax,generation_byte(g_esi+0x92));
    if ((uint8_t)g_eax || generation_byte(g_esi+0x93)) {
        fc_frame_test32(g_eax,255);
        g_eax&=255;
        g_ecx=generation_byte(g_esi+0x93);
        GENERATION_INVOKE(f,0x429987,FC_ENTRY(fc_guest_uvpair),g_eax,g_ecx);
    }
    g_eax=generation_word(g_esi+BREAKUP_MOTION);
    player_test(0);
    MEM32(f-4)=g_esi+BREAKUP_MASK;
    g_ecx=generation_byte(g_esi+BREAKUP_SELECTOR);
    g_edx=g_esi+PC_ACTOR_MODEL;
    MEM32(f-8)=g_eax;
    MEM32(f-12)=g_ecx;
    MEM32(f-16)=g_edx;
    generation_call(0x4299aa,FC_ENTRY(fc_guest_piecedraw),f-20,4);
    g_eax=fc_frame_low8(g_eax,generation_byte(g_esi+0x92));
    if (!(uint8_t)g_eax) g_eax=fc_frame_low8(g_eax,generation_byte(g_esi+0x93));
    if ((uint8_t)g_eax) {
        fc_frame_test8(g_eax,g_eax);
        GENERATION_INVOKE(f,0x4299ca,FC_ENTRY(fc_guest_uvpair),0,0);
    }
}

static void gen_breakup_dispatch(uint32_t f,enum GenBreakup mode) {
    switch (mode) {
    case PIECE_BYTES: g_eax=BREAKUP_BYTES; break;
    case PIECE_READY: g_eax=1; break;
    case PIECE_INIT:
        g_eax=MEM32(f+20);
        g_edx=MEM32(f+16);
        MEM32(f-4)=g_eax;
        g_eax=MEM32(f+12);
        MEM32(f-8)=g_edx;
        MEM32(f-12)=g_eax;
        MEM32(f-16)=g_ecx;
        generation_call(0x42993f,FC_ENTRY(fc_guest_breakupinit),f-20,4);
        break;
    case PIECE_UPDATE:
        g_edx=MEM32(f+16);
        g_eax=MEM32(f+12);
        GENERATION_INVOKE(f,0x429954,FC_ENTRY(fc_guest_breakupstep),g_ecx,g_eax,g_edx);
        player_test(g_eax=0);
        break;
    case PIECE_DRAW:
        gen_draw_pieces(f);
        player_test(g_eax=0);
        break;
    case PIECE_FREE:
        g_eax=generation_word(MEM32(f+12)+BREAKUP_MOTION);
        player_test(g_eax);
        if (g_eax) GENERATION_INVOKE(f,0x4299e5,FC_ENTRY(fc_guest_poolfree),g_eax);
        player_test(g_eax=0);
        break;
    case PIECE_SKIP: player_test(g_eax=0); break;
    }
    fc_frame_return_esi(f+4);
}

void fc_guest_model_breakup_method(void) {
    uint32_t sp=g_esp;
    g_ecx=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    g_eax=g_ecx-1;
    player_sub(g_eax,15);
    if (g_eax<16) FC_SWITCH(0x4299fc+4*g_eax);
    enum GenBreakup mode=PIECE_SKIP;
    switch (g_ecx) {
    case 1: mode=PIECE_BYTES; break;
    case 2: mode=PIECE_INIT; break;
    case 3: mode=PIECE_DRAW; break;
    case 5: mode=PIECE_FREE; break;
    case 6: mode=PIECE_UPDATE; break;
    case 16: mode=PIECE_READY; break;
    }
    gen_breakup_dispatch(sp-4,mode);
}
void fc_guest_resume_model_breakup_method_0(void) { gen_breakup_dispatch(g_esp,PIECE_BYTES); }
void fc_guest_resume_model_breakup_method_1(void) { gen_breakup_dispatch(g_esp,PIECE_INIT); }
void fc_guest_resume_model_breakup_method_2(void) { gen_breakup_dispatch(g_esp,PIECE_UPDATE); }
void fc_guest_resume_model_breakup_method_3(void) { gen_breakup_dispatch(g_esp,PIECE_DRAW); }
void fc_guest_resume_model_breakup_method_4(void) { gen_breakup_dispatch(g_esp,PIECE_FREE); }
void fc_guest_resume_model_breakup_method_5(void) { gen_breakup_dispatch(g_esp,PIECE_READY); }
void fc_guest_resume_model_breakup_method_6(void) { gen_breakup_dispatch(g_esp,PIECE_SKIP); }

static inline void gen_return_three(uint32_t sp) {
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_breakupcomponent(void) {
    uint32_t sp=g_esp;
    g_edx=MEM32(sp+4);
    fc_frame_save_ebx_esi_edi(sp);
    uint32_t vertex=MEM32(sp+8);
    for (;;) {
        g_ecx=vertex-generation_byte(g_edx+COMPONENT_FIRST);
        if ((int32_t)g_ecx>=0) {
            uint32_t count=generation_byte(g_edx+COMPONENT_COUNT);
            if (g_ecx<count) {
                player_sub(g_ecx,count);
                g_eax=g_edx;
                break;
            }
        }
        uint32_t flags=generation_byte(g_edx+COMPONENT_FLAGS);
        if (flags&COMPONENT_LAST) {
            fc_frame_test8(flags,COMPONENT_LAST);
            g_eax=0;
            break;
        }
        g_edx+=COMPONENT_BYTES;
    }
    gen_return_three(sp);
}

static int16_t gen_piece_read(uint32_t piece,enum FcPieceLane lane) {
    uint32_t field=gen_piece_field(piece,lane);
    if (lane>=FC_PIECE_PITCH_RATE) return (int8_t)generation_byte(field);
    return (int16_t)generation_half(field);
}
static int16_t gen_piece_floor(uint32_t owner) {
    return (int16_t)generation_half(owner+BREAKUP_FLOOR);
}
static const FcPieceFields gen_piece_fields={gen_piece_read,gen_piece_write,gen_piece_floor};

/* The signed comparison decides landing. Its unsigned borrow survives
   the byte decrement and reaches the intersection child. */
static void gen_piece_landed(uint32_t f,FcPieceStep step) {
    g_eax=fc_frame_low16(g_eax,step.height);
    uint32_t live=generation_byte(g_edi+BREAKUP_LIVE);
    player_flags(FK_NARROW(FK_DEC,24),live<<24,1u<<24,(uint16_t)step.height<(uint16_t)step.floor);
    MEM32(f-4)=g_ebx;
    generation_store8(g_edi+BREAKUP_LIVE,live-1);
    g_ecx=generation_word(g_edi+PC_ACTOR_MODEL);
    MEM32(f-8)=g_ecx;
    MEM32(f-12)=g_edi;
    generation_call(0x429f94,FC_ENTRY(fc_guest_breakupintersect),f-16,3);
}

void fc_guest_breakupstep(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    g_edi=MEM32(sp+8);
    g_ebx=0;
    g_eax=fc_frame_low8(g_eax,generation_byte(g_edi+BREAKUP_COUNT));
    g_esi=generation_word(g_edi+BREAKUP_MOTION);
    if ((int8_t)g_eax>0) {
        g_ebp=MEM32(sp+12);
        do {
            FcPieceStep step=fc_piece_step(&gen_piece_fields,g_edi,g_esi,g_ebp);
            if (step.state==FC_PIECE_LANDED) gen_piece_landed(f,step);
            else if (step.state==FC_PIECE_MOVING) {
                g_eax=step.pitch;
                g_edx=step.yaw;
            }
            /* Intersection may have changed the signed component count. */
            g_ecx=generation_i8(g_edi+BREAKUP_COUNT);
            g_esi+=BREAKUP_MOTION_BYTES;
        } while ((int32_t)++g_ebx<(int32_t)g_ecx);
    }
    g_eax=fc_frame_low8(g_eax,generation_byte(g_edi+BREAKUP_LIVE));
    fc_frame_test8(g_eax,g_eax);
    if ((int8_t)g_eax<=0) GENERATION_INVOKE(f,0x42a016,FC_ENTRY(fc_guest_retireactor),g_edi);
    fc_frame_return(sp);
}

/* Both passes stop at the first out-of-range vertex. The initial pass
   also saves the upper bound after its first read and fetches the fourth
   vertex even for a triangle. Intersection reads it only on a quad. */
enum GenMaskPass { GEN_MASK_BUILD, GEN_MASK_INTERSECT };
static int gen_piece_match(uint32_t cmd,uint32_t first,uint32_t last,
                           enum GenMaskPass pass,uint32_t bound_slot) {
    for (unsigned i=0;i<3;i++) {
        uint32_t vertex=generation_byte(cmd+COMMAND_VERTICES+i);
        if (pass==GEN_MASK_INTERSECT) g_ecx=vertex;
        else if (!i) MEM32(bound_slot)=last;
        if (!fc_piece_contains(vertex,first,last)) return 0;
    }
    uint32_t shape=fc_model_command(generation_word(cmd)).shape;
    if (pass==GEN_MASK_INTERSECT) {
        g_ecx=shape<<8;
        if (shape!=FC_MODEL_QUAD) return 1;
    } else g_edx=shape<<8;
    uint32_t fourth=generation_byte(cmd+COMMAND_VERTICES+3);
    if (pass==GEN_MASK_INTERSECT) g_ecx=fourth;
    return shape!=FC_MODEL_QUAD || fc_piece_contains(fourth,first,last);
}

void fc_guest_breakupintersect(void) {
    uint32_t sp=g_esp,piece=MEM32(sp+12);
    g_ecx=MEM32(sp+8);
    fc_frame_save_ebx_esi_edi(sp);
    uint32_t range=generation_word(g_ecx+GEN_MODEL_COMPONENTS)+COMPONENT_BYTES*piece;
    uint32_t first=generation_byte(range+COMPONENT_FIRST);
    MEM32(sp+12)=first;
    g_edx=generation_byte(range+COMPONENT_COUNT);
    uint32_t last=first+g_edx-1;
    MEM32(sp+8)=last;
    g_eax=generation_word(g_ecx+GEN_MODEL_COMMANDS);
    g_esi=generation_word(g_eax);
    g_edi=g_eax+4;
    if ((int32_t)g_esi>0) {
        MEM32(sp-16)=g_ebp;
        do {
            FcModelPiece bit=fc_model_piece(g_esi);
            g_ebp=MEM32(sp+4)+BREAKUP_MASK+4*bit.word;
            g_ecx=bit.bit;
            g_edx=generation_word(g_ebp);
            g_eax=bit.mask;
            if ((g_eax&g_edx) && !gen_piece_match(g_edi,first,last,GEN_MASK_INTERSECT,0)) {
                g_eax=~g_eax;
                g_edx&=g_eax;
                generation_store(g_ebp,g_edx);
            }
            g_edi+=COMMAND_BYTES;
        } while (--g_esi);
        g_ebp=MEM32(sp-16);
    }
    player_test(g_esi);
    gen_return_three(sp);
}

/* The transform chain and the launch packet both borrow stack slots.
   The command pass later overwrites the channel pointer with its bound. */
enum {
    PIECES_COUNT=0x10, PIECES_PACKET=0x14, PIECES_MODEL=0x18, PIECES_SPIN=0x1e,
    PIECES_CHANNELS=0x20, PIECES_BOUND=PIECES_CHANNELS, PIECES_ANGLE_Z=0x24,
    PIECES_INHERIT=0x28, PIECES_FLAGS=0x2c, PIECES_GRAVITY=0x30, PIECES_FRAME=0x34,
    PIECES_SECOND_SPIN=0x3a, PIECES_PARENT=0x3c, PIECES_CENTER=0x40, PIECES_SPEED=0x4c,
    PIECES_MOTION=0x58, PIECES_LOCAL=0x64, PIECES_CHAIN=0x94,
    PIECES_STACK=436, PIECES_OWNER=PIECES_STACK+8, PIECES_LOCALS=PIECES_STACK-16
};
_Static_assert(PIECES_LOCAL+GEN_POSE_BYTES==PIECES_CHAIN,"first accumulated pose");

/* The piece records are borrowed from the parent model. The new actor
   owns its motion records, a copy of the model state and a command mask. */
static void gen_piece_owner(uint32_t actor,uint32_t source,uint32_t packet) {
    generation_store(actor+BREAKUP_MOTION,g_eax);
    generation_copy(actor+PC_ACTOR_MODEL,source+PC_ACTOR_MODEL,19);
    g_edi=actor+0x74;
    uint32_t selector=generation_byte(packet+12);
    generation_store8(actor+PC_ACTOR_BANDS,0);
    generation_store8(actor+BREAKUP_SELECTOR,selector);
    generation_store8(actor+PC_ACTOR_CHANNEL,0);
    generation_store8(actor+PC_ACTOR_CHANNEL_HANDLE,255);
    generation_store8(actor+PC_ACTOR_BYTE_35,0);
    generation_store(actor+PC_ACTOR_FLAGS,generation_word(source+PC_ACTOR_FLAGS));
    generation_store8(actor+0x72,generation_byte(actor+0x72)&~16u);
    uint32_t state=generation_half(source+PC_ACTOR_NUMBER)|0x800;
    generation_store8(actor+PC_ACTOR_CLASS,FC_CLASS_BREAKUP);
    generation_store16(actor+PC_ACTOR_NUMBER,state);
    generation_store8(actor+PC_ACTOR_ROUTE_FIRST,generation_byte(source+PC_ACTOR_ROUTE_FIRST));
    uint32_t flags=generation_word(actor+PC_ACTOR_FLAGS);
    generation_store8(actor+PC_ACTOR_ROUTE_SECOND,generation_byte(source+PC_ACTOR_ROUTE_SECOND));
    generation_store(actor+PC_ACTOR_FLAGS,(flags&0xffbfdfffu)|0x120001d);
    for (unsigned i=0;i<3;i++) generation_store(actor+0x94+4*i,0);
    generation_store(actor+0x84,0);
    for (unsigned i=0;i<4;i++) generation_store8(actor+PC_ACTOR_INBOX+2*i,0);
}

static void gen_piece_reset(uint32_t motion) {
    gen_piece_write(motion,FC_PIECE_X,0);
    gen_piece_write(motion,FC_PIECE_Y,0);
    gen_piece_write(motion,FC_PIECE_Z,0);
    gen_piece_write(motion,FC_PIECE_PITCH,0);
    gen_piece_write(motion,FC_PIECE_YAW,0);
}

static void gen_random_piece(uint32_t f,unsigned first) {
    gen_piece_reset(g_ebp);
    if (first) gen_random(f,0x429d43);
    else gen_random(f,0x429db1);
    fc_frame_test32(g_eax,63);
    g_eax&=63;
    gen_piece_write(g_ebp,FC_PIECE_VX,g_eax);
    if (first) gen_random(f,0x429d4f);
    else gen_random(f,0x429dbd);
    player_add(g_eax&255,256);
    g_eax=(g_eax&255)+256;
    gen_piece_write(g_ebp,FC_PIECE_VY,g_eax);
    if (first) gen_random(f,0x429d62);
    else gen_random(f,0x429dd0);
    fc_frame_test32(g_eax,63);
    g_eax&=63;
    gen_piece_write(g_ebp,FC_PIECE_GRAVITY,0xff00);
    gen_piece_write(g_ebp,FC_PIECE_VZ,g_eax);
    if (first) gen_random(f,0x429d74);
    else gen_random(f,0x429de2);
    gen_piece_write(g_ebp,FC_PIECE_PITCH_RATE,g_eax);
    if (first) gen_random(f,0x429d7c);
    else gen_random(f,0x429dea);
    gen_piece_write(g_ebp,FC_PIECE_YAW_RATE,g_eax);
}

static void gen_random_pieces(uint32_t f) {
    MEM32(f+PIECES_COUNT)=1;
    gen_random_piece(f,1);
    g_ebx+=COMPONENT_FLAGS;
    uint32_t flags=generation_byte(g_ebx);
    if (!(flags&COMPONENT_LAST)) {
        g_edi=g_ebx;
        do {
            g_edi+=COMPONENT_BYTES;
            g_ebp+=BREAKUP_MOTION_BYTES;
            uint32_t count=MEM32(f+PIECES_COUNT);
            player_flags(FK_INC,count,1,g_ebp<BREAKUP_MOTION_BYTES);
            MEM32(f+PIECES_COUNT)=g_edx=count+1;
            gen_random_piece(f,0);
            flags=generation_byte(g_edi);
            g_eax=fc_frame_low8(g_eax,flags);
        } while (!(flags&COMPONENT_LAST));
    }
    fc_frame_test8(flags,COMPONENT_LAST);
}

enum GenPiecePhase { PIECE_BEGIN, PIECE_ANGLE_Y, PIECE_ANGLE_X, PIECE_OFFSET_Y };

static uint32_t gen_piece_channel(unsigned offset,unsigned literal) {
    uint32_t value=generation_i16(g_ebx+offset);
    return literal?value:generation_i16(g_esi+2*(value+g_edi));
}

static void gen_piece_transform(uint32_t f,enum GenPiecePhase phase) {
    if (phase==PIECE_BEGIN) {
        uint32_t count=MEM32(f+PIECES_COUNT);
        gen_piece_reset(g_ebp);
        MEM32(f+PIECES_PARENT)=generation_byte(g_ebx);
        g_eax=generation_byte(g_ebx+COMPONENT_FLAGS);
        MEM32(f+PIECES_COUNT)=count+1;
        MEM32(f+PIECES_FLAGS)=g_eax;
        g_ecx=gen_piece_channel(18,g_eax&1);
        phase=PIECE_ANGLE_Y;
    }
    if (phase==PIECE_ANGLE_Y) {
        MEM32(f+PIECES_ANGLE_Z)=g_ecx;
        g_ecx=gen_piece_channel(16,g_eax&2);
        phase=PIECE_ANGLE_X;
    }
    if (phase==PIECE_ANGLE_X) {
        uint32_t flags=g_eax;
        uint32_t angle=generation_i16(g_ebx+14);
        if (flags&4) {
            fc_frame_test8(flags,4);
            g_eax=angle;
        } else {
            player_add(angle,g_edi);
            g_eax=generation_i16(g_esi+2*(angle+g_edi));
        }
        g_edx=MEM32(f+PIECES_ANGLE_Z);
        GENERATION_INVOKE(f,0x429be4,FC_ENTRY(fc_guest_localbasis),g_eax,g_ecx,g_edx,f+PIECES_LOCAL);
        g_ecx=fc_frame_low8(g_ecx,MEM8(f+PIECES_FLAGS));
        MEM32(f+PIECES_LOCAL+GEN_POSE_TRANSLATION)=gen_piece_channel(8,g_ecx&0x20)<<4;
        g_eax=gen_piece_channel(10,g_ecx&0x10);
    }
    MEM32(f+PIECES_LOCAL+GEN_POSE_TRANSLATION+4)=g_eax<<4;
    MEM32(f+PIECES_LOCAL+GEN_POSE_TRANSLATION+8)=gen_piece_channel(12,g_ecx&8)<<4;
    g_eax=MEM32(f+PIECES_PARENT);
    g_edx=f+PIECES_LOCAL;
    g_ecx=g_eax*GEN_POSE_BYTES;
    player_shift(g_ecx,(g_eax*3>>28)&1);
    g_esi=f+PIECES_CHAIN+g_ecx;
    g_edi=g_esi-GEN_POSE_BYTES;
    GENERATION_INVOKE(f,0x429c5e,FC_ENTRY(fc_guest_transform_many),g_edi,g_edx,g_esi,4);
}

/* Accumulate translation into the transformed pose. Reread X before
   publishing Z, then borrow the translated center for the launch. */
static void gen_piece_place(uint32_t f) {
    uint32_t parent=g_edi+GEN_POSE_TRANSLATION,point=g_esi+GEN_POSE_TRANSLATION;
    uint32_t x=generation_word(parent);
    x+=generation_word(point);
    uint32_t y=generation_word(point+4);
    generation_store(point,x);
    y+=generation_word(parent+4);
    generation_store(point+4,y);
    uint32_t parent_z=generation_word(parent+8);
    g_edi=generation_word(point+8);
    x=generation_word(point);
    player_add(g_edi,parent_z);
    g_edi+=parent_z;
    generation_store(point+8,g_edi);
    MEM32(f+PIECES_CENTER)=x;
    MEM32(f+PIECES_CENTER+4)=generation_word(point+4);
    MEM32(f+PIECES_CENTER+8)=generation_word(point+8);
}

static void gen_piece_launch(uint32_t f) {
    MEM32(f-4)=f+PIECES_SPEED;
    MEM32(f-8)=f+PIECES_GRAVITY;
    MEM32(f-12)=f+PIECES_SECOND_SPIN;
    MEM32(f-16)=f+PIECES_SPIN;
    MEM32(f-20)=MEM32(f+PIECES_INHERIT);
    g_ecx=MEM32(f+PIECES_PACKET);
    MEM32(f-24)=f+PIECES_MOTION;
    g_eax=f+PIECES_CENTER;
    g_edx=generation_word(g_ecx+4);
    MEM32(f-28)=g_eax;
    MEM32(f-32)=g_edx;
    generation_call(0x429cc7,FC_ENTRY(fc_guest_piecespeed),f-36,8);
    /* Both rates use the first spin. Keep the second output slot alive
       for the child even though it does not contribute to movement. */
    gen_piece_write(g_ebp,FC_PIECE_VX,fc_piece_from_world(MEM32(f+PIECES_SPEED)));
    g_eax=fc_piece_from_world(MEM32(f+PIECES_GRAVITY));
    gen_piece_write(g_ebp,FC_PIECE_GRAVITY,g_eax);
    uint32_t spin=fc_piece_from_world(fc_frame_signed16(MEM16(f+PIECES_SPIN)));
    g_eax=fc_frame_low16(g_eax,spin);
    gen_piece_write(g_ebp,FC_PIECE_VY,fc_piece_from_world(MEM32(f+PIECES_SPEED+4)));
    g_edx=fc_piece_from_world(MEM32(f+PIECES_SPEED+8));
    gen_piece_write(g_ebp,FC_PIECE_VZ,g_edx);
    gen_piece_write(g_ebp,FC_PIECE_PITCH_RATE,spin);
    gen_piece_write(g_ebp,FC_PIECE_YAW_RATE,spin);
}

static void gen_driven_pieces(uint32_t f,enum GenPiecePhase phase) {
    for (;;) {
        gen_piece_transform(f,phase);
        gen_piece_place(f);
        gen_piece_launch(f);
        if (generation_byte(g_ebx+COMPONENT_FLAGS)&COMPONENT_LAST) break;
        g_edi=MEM32(f+PIECES_FRAME);
        g_esi=MEM32(f+PIECES_CHANNELS);
        g_ebx+=COMPONENT_BYTES;
        g_ebp+=BREAKUP_MOTION_BYTES;
        phase=PIECE_BEGIN;
    }
    g_esi=0;
    player_test(0);
}

/* Keep only faces entirely inside a single component. The model's
   persistent mask counts backwards, unlike loose fragment selection. */
static void gen_piece_mask(uint32_t f) {
    gen_fill(g_ebp+BREAKUP_MASK,0,8);
    uint32_t list=generation_word(g_edx+GEN_MODEL_COMMANDS);
    g_ebx=generation_word(list);
    g_edi=list+4;
    for (;(int32_t)g_ebx>0;--g_ebx,g_edi+=COMMAND_BYTES) {
        g_ecx=MEM32(f+PIECES_MODEL);
        player_test(0);
        g_eax=generation_byte(g_edi+COMMAND_VERTICES);
        g_edx=generation_word(g_ecx+GEN_MODEL_COMPONENTS);
        GENERATION_INVOKE(f,0x429e62,FC_ENTRY(fc_guest_breakupcomponent),g_edx,g_eax);
        g_ecx=generation_byte(g_eax+COMPONENT_FIRST);
        g_edx=generation_byte(g_eax+COMPONENT_COUNT)+g_ecx-1;
        if (!gen_piece_match(g_edi,g_ecx,g_edx,GEN_MASK_BUILD,f+PIECES_BOUND)) continue;
        FcModelPiece bit=fc_model_piece(g_ebx);
        g_ecx=bit.bit;
        g_edx=bit.mask;
        uint32_t mask=g_ebp+BREAKUP_MASK+4*bit.word;
        generation_store(mask,generation_word(mask)|g_edx);
    }
}

static void gen_piece_finish(uint32_t f) {
    g_ebp=MEM32(f+PIECES_OWNER);
    g_ecx=g_ebp+PC_ACTOR_BOUND_CENTER;
    GENERATION_INVOKE(f,0x429e0a,FC_ENTRY(fc_guest_floorquery),g_ecx,0,0,0);
    uint32_t relative=g_eax-generation_word(g_ebp+PC_ACTOR_BOUND_CENTER+4);
    g_edx=MEM32(f+PIECES_MODEL);
    generation_store16(g_ebp+BREAKUP_FLOOR,fc_asr32(relative,3));
    uint32_t count=MEM8(f+PIECES_COUNT);
    generation_store8(g_ebp+BREAKUP_COUNT,count);
    generation_store8(g_ebp+BREAKUP_LIVE,count);
    gen_piece_mask(f);
    g_eax=0;
    fc_frame_return(f+16);
    player_add(f+16,PIECES_LOCALS);
    g_esp+=PIECES_LOCALS;
}

void fc_guest_breakupinit(void) {
    uint32_t sp=g_esp,f=sp-PIECES_STACK;
    g_eax=MEM32(sp+12);
    fc_frame_save(f+16);
    g_ebp=generation_word(g_eax+8);
    MEM32(f-4)=3;
    MEM32(f-8)=12*BREAKUP_MOTION_BYTES;
    g_ebx=generation_word(g_ebp);
    MEM32(f+PIECES_PACKET)=g_ebp;
    player_sub(sp,PIECES_LOCALS);
    generation_call(0x429a62,FC_ENTRY(fc_guest_poolalloc),f-12,2);
    g_edx=MEM32(sp+8);
    gen_piece_owner(g_edx,g_ebx,g_ebp);
    uint32_t model=generation_word(g_edx+PC_ACTOR_MODEL);
    g_ecx=MEM32(f+PIECES_PACKET);
    g_ebp=generation_word(g_edx+BREAKUP_MOTION);
    MEM32(f+PIECES_MODEL)=model;
    g_ebx=generation_word(model+GEN_MODEL_COMPONENTS);
    g_eax=generation_word(g_ecx+4);
    g_esi=0;
    MEM32(f+PIECES_COUNT)=0;
    player_sub(g_eax,0);
    if (g_eax) {
        generation_copy(f+PIECES_CHAIN,0x48c158,12);
        g_edi=generation_i16(g_edx+0x70);
        g_esi=generation_word(model+GEN_MODEL_CHANNELS);
        g_ecx=MEM32(f+PIECES_PACKET);
        MEM32(f+PIECES_CHANNELS)=g_esi;
        MEM32(f-4)=f+PIECES_MOTION;
        g_edx=generation_word(g_ecx+8);
        MEM32(f-8)=g_edx;
        MEM32(f-12)=g_eax;
        MEM32(f+PIECES_FRAME)=g_edi;
        generation_call(0x429b64,FC_ENTRY(fc_guest_fragmentbase),f-16,3);
        MEM8(f+PIECES_INHERIT)=(uint8_t)g_eax;
        gen_driven_pieces(f,PIECE_BEGIN);
    } else gen_random_pieces(f);
    gen_piece_finish(f);
}

static void gen_continue_pieces(enum GenPiecePhase phase) {
    uint32_t f=g_esp;
    gen_driven_pieces(f,phase);
    gen_piece_finish(f);
}
void fc_guest_resume_breakupinit_0(void) { gen_continue_pieces(PIECE_BEGIN); }
void fc_guest_resume_breakupinit_1(void) { gen_continue_pieces(PIECE_ANGLE_Y); }
void fc_guest_resume_breakupinit_2(void) { gen_continue_pieces(PIECE_ANGLE_X); }
void fc_guest_resume_breakupinit_3(void) { gen_continue_pieces(PIECE_OFFSET_Y); }

/* Fragment owners share one slot between an allocated whole-model
   state and a borrowed material table. The other slot heads the list
   of emitted faces, including those with an attached effect. */
enum {
    GEN_FX_ORIGIN=PC_FX_POSE+GEN_POSE_TRANSLATION,
    GEN_FX_CHILD=0x65, GEN_FX_QUOTA=0x7a, GEN_FX_FRAGMENT_FLAGS=0x7b, GEN_FX_MAXIMUM=0x7d,
    GEN_FX_MODEL_STATE=0x80, GEN_FX_MATERIALS=GEN_FX_MODEL_STATE, GEN_FX_HEAD=0x84,
    GEN_LINK_POSITION=0x28, GEN_LINK_RADIUS=0x3c,
    GEN_SOURCE_MOTION=4, GEN_SOURCE_MAGNITUDE=0x40, GEN_SOURCE_FLAGS=0x49
};
/* An attached face stores a reference in the first position word. */
enum {
    PART_NORMAL=0x20, PART_KIND=0x28, PART_STYLE=0x29, PART_MATERIAL=0x2a,
    PART_PITCH=0x2c, PART_YAW=0x2e, PART_PITCH_RATE=0x30, PART_YAW_RATE=0x32,
    PART_VELOCITY=0x34, PART_GRAVITY=0x40, PART_LIFETIME=0x44, PART_RADIUS=0x46,
    PART_NEXT=0x48, PART_POSITION=0x4c, PART_LINK=PART_POSITION
};
_Static_assert(PART_POSITION+12==88,"position ends at the next free-list node");

static void gen_fragment_motion(uint32_t sp) {
    if ((uint16_t)g_eax) {
        /* Source and destination can overlap. Fetch each axis only
           after the previous store, including on an interior arrival. */
        uint32_t first=generation_word(g_ecx+GEN_SOURCE_MOTION);
        g_edx=MEM32(sp+12);
        g_eax=(uint32_t)(int16_t)g_eax;
        generation_store(g_edx,fc_effect_axis(first,g_eax).value);
        uint32_t second=generation_word(g_ecx+GEN_SOURCE_MOTION+4);
        generation_store(g_edx+4,fc_effect_axis(second,g_eax).value);
        FcEffectAxis last=fc_effect_axis(generation_word(g_ecx+GEN_SOURCE_MOTION+8),g_eax);
        g_ecx=last.value;
        player_shift(g_ecx,last.carry);
        generation_store(g_edx+8,g_ecx);
        g_eax=fc_frame_low8(g_eax,1);
    } else {
        g_eax=fc_frame_low8(g_eax,0);
        fc_frame_test8(0,0);
    }
    fc_frame_return_esi(sp);
}

void fc_guest_fragmentbase(void) {
    uint32_t sp=g_esp;
    g_ecx=MEM32(sp+8);
    MEM32(sp-4)=g_esi;
    if (!g_ecx || !(generation_byte(g_ecx+GEN_SOURCE_FLAGS)&2)) {
        g_eax=fc_frame_low8(g_eax,0);
        fc_frame_test8(0,0);
        fc_frame_return_esi(sp);
        return;
    }
    g_edx=MEM32(sp+4);
    g_edx=fc_frame_low16(g_edx,generation_half(g_edx+PC_FX_POLICY));
    uint16_t magnitude=(g_edx&FC_FRAGMENT_NO_MOTION)?0:generation_half(g_ecx+GEN_SOURCE_MAGNITUDE);
    g_eax=fc_fragment_scale(g_edx,magnitude);
    gen_fragment_motion(sp);
}
void fc_guest_resume_fragmentbase_0(void) { gen_fragment_motion(g_esp+4); }

/* The released reference can alias its own count. Resolve it again
   before flagging the link. Geometry survives until the next take. */
static void gen_detach_fragment(uint32_t part) {
    g_ecx=generation_word(part+PART_LINK);
    generation_store16(g_ecx+PC_FX_LINK_COUNT,generation_half(g_ecx+PC_FX_LINK_COUNT)-1);
    g_eax=generation_word(part+PART_LINK);
    uint32_t flags=generation_byte(g_eax+PC_FX_LINK_FLAGS)|1;
    fc_frame_test8(flags,flags);
    generation_store8(g_eax+PC_FX_LINK_FLAGS,flags);
}

void fc_guest_fragmentrecycle(void) {
    uint32_t sp=g_esp;
    g_ecx=MEM32(sp+8);
    g_edx=MEM32(sp+4);
    g_eax=MEM32(sp+12);
    MEM32(sp-4)=g_esi;
    uint32_t next=generation_word(g_eax+PART_NEXT);
    generation_store(g_ecx?g_ecx+PART_NEXT:g_edx+GEN_FX_HEAD,next);
    g_ecx=generation_word(GEN_FRAGMENT_FREE);
    generation_store(g_eax+PART_NEXT,g_ecx);
    generation_store(GEN_FRAGMENT_FREE,g_eax);
    uint32_t kind=generation_byte(g_eax+PART_KIND);
    fc_frame_test8(kind,FC_FRAGMENT_ATTACHED);
    if (kind&FC_FRAGMENT_ATTACHED) gen_detach_fragment(g_eax);
    g_eax=generation_word(g_edx+GEN_FX_HEAD);
    fc_frame_return_esi(sp);
}

static void gen_release_fragments(uint32_t f) {
    uint32_t flags=generation_byte(g_ebx+GEN_FX_FRAGMENT_FLAGS);
    if (flags&FC_FRAGMENT_MODEL) {
        fc_frame_test8(flags,FC_FRAGMENT_MODEL);
        g_eax=generation_word(g_ebx+GEN_FX_MODEL_STATE);
        GENERATION_INVOKE(f,0x438518,FC_ENTRY(fc_guest_poolfree),g_eax);
    }
    g_eax=generation_word(g_ebx+GEN_FX_HEAD);
    player_test(g_eax);
    while (g_eax) {
        uint32_t count=generation_word(GEN_FRAGMENT_COUNT);
        /* Recycling replaces NEXT with the free-list link. Continue
           with the saved successor only while the owner still has faces. */
        g_esi=generation_word(g_eax+PART_NEXT);
        MEM32(f-4)=g_eax;
        player_flags(FK_DEC,count,1,0);
        g_edx=count-1;
        MEM32(f-8)=0;
        MEM32(f-12)=g_ebx;
        generation_store(GEN_FRAGMENT_COUNT,g_edx);
        generation_call(0x43853e,FC_ENTRY(fc_guest_fragmentrecycle),f-16,3);
        player_test(g_eax);
        if (!g_eax) break;
        g_eax=g_esi;
        player_test(g_esi);
    }
    GENERATION_INVOKE(f,0x438551,FC_ENTRY(fc_guest_poolfree),g_ebx);
    player_test(g_eax=0);
}

static int gen_try_breakup(uint32_t f) {
    if (!g_edx) return 0;
    g_edx=generation_word(g_edx);
    if (!fc_model_fixed_frame(generation_word(g_edx+12))) return 0;
    g_edx=fc_frame_low8(g_edx,generation_byte(g_ecx+PC_FX_LINK_KIND));
    if ((uint8_t)g_edx) return 0;
    generation_store(g_ebx+GEN_FX_HEAD,0);
    uint32_t actor=generation_word(g_ecx+PC_FX_LINK_OWNER);
    player_add(actor,PC_ACTOR_BASIS);
    MEM32(f-4)=g_ebp;
    generation_copy(actor+PC_ACTOR_BASIS,0x48c158,9);
    g_edi=actor+PC_ACTOR_X;
    g_esi=0x48c17c;
    g_eax=generation_word(g_ebx+PC_FX_ATTACHMENT);
    MEM32(f-8)=g_ebx;
    MEM32(f-12)=UINT32_MAX;
    g_ecx=generation_word(g_eax+PC_FX_LINK_OWNER);
    MEM32(f-16)=g_ecx;
    generation_call(0x4385d1,FC_ENTRY(fc_guest_breakupcreate),f-20,4);
    uint32_t lifetime=generation_half(g_ebx+GEN_FX_DURATION);
    fc_frame_cmp16(lifetime,0);
    if (!lifetime) gen_set_lifetime(g_ebx,FC_FRAGMENT_DEFAULT_TICKS);
    g_eax=1;
    return 1;
}

static void gen_create_fragments(uint32_t f) {
    g_ecx=generation_word(g_ebx+PC_FX_ATTACHMENT);
    g_edx=g_ecx?generation_word(g_ecx+PC_FX_LINK_SOURCE):0;
    g_eax=generation_byte(g_ebx+GEN_FX_FRAGMENT_FLAGS);
    enum FcFragmentPath path=fc_fragment_path(g_eax);
    if (path==FC_FRAGMENT_WHOLE) {
        fc_frame_test8(g_eax,FC_FRAGMENT_MODEL);
        GENERATION_INVOKE(f,0x43857e,FC_ENTRY(fc_guest_pieceburst),g_ebx,g_ebp);
    } else {
        fc_frame_test8(g_eax,FC_FRAGMENT_BREAKUP);
        if (path==FC_FRAGMENT_COMPONENTS) {
            if (gen_try_breakup(f)) return;
            unsigned keep=UINT8_MAX^(FC_FRAGMENT_MODEL|FC_FRAGMENT_BREAKUP);
            fc_frame_test8(g_eax,keep);
            g_eax&=keep;
            generation_store8(g_ebx+GEN_FX_FRAGMENT_FLAGS,g_eax);
        }
        GENERATION_INVOKE(f,0x4385fe,FC_ENTRY(fc_guest_fragmentemit),g_ebx,g_ebp);
    }
    fc_frame_test32(g_eax,255);
    g_eax&=255;
}

void fc_guest_fragmentcallback(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    g_ebx=MEM32(sp+8);
    g_ebp=MEM32(sp+12);
    g_esi=MEM32(sp+4);
    g_edi=MEM32(sp+16);
    GENERATION_INVOKE(f,0x4384d8,FC_ENTRY(fc_guest_effectprefix),g_esi,g_ebx,g_ebp,g_edi);
    if (g_eax || g_esi==GEN_REFRESH) player_test(g_eax=0);
    else if (g_esi==GEN_CREATE) gen_create_fragments(f);
    else if (g_esi==GEN_RELEASE) gen_release_fragments(f);
    else {
        player_sub(g_esi-1,9);
        g_eax=g_esi-10;
        GENERATION_INVOKE(f,0x4384fe,FC_ENTRY(fc_guest_effectcommon),g_esi,g_ebx,g_ebp,g_edi);
    }
    fc_frame_return(sp);
}

void fc_guest_fragmenttake(void) {
    /* Keep a terminal free-list sentinel, even at full pressure. */
    g_eax=generation_word(GEN_FRAGMENT_FREE);
    g_ecx=generation_word(g_eax+PART_NEXT);
    player_test(g_ecx);
    if (g_ecx) generation_store(GEN_FRAGMENT_FREE,g_ecx);
    else g_eax=0;
    g_esp+=4;
}

void fc_guest_fragmentlink(void) {
    g_eax=MEM32(g_esp+4);
    g_ecx=MEM32(g_esp+8);
    g_edx=generation_word(g_eax+GEN_FX_HEAD);
    generation_store(g_ecx+PART_NEXT,g_edx);
    generation_store(g_eax+GEN_FX_HEAD,g_ecx);
    g_esp+=4;
}

void fc_guest_vectorestimate(void) {
    uint32_t src=MEM32(g_esp+4);
    int16_t x=(int16_t)generation_half(src);
    int16_t y=(int16_t)generation_half(src+2);
    int16_t z=(int16_t)generation_half(src+4);
    FcVectorEstimate result=fc_vector_estimate(x,y,z);
    g_eax=result.length;
    g_edx=result.side;
    g_ecx=result.other;
    player_shift(g_eax,0);
    g_esp+=4;
}

/* Keep the command masks and borrowed geometry in the caller's frame.
   The model and mode slots change roles as soon as setup finishes. */
enum {
    EMIT_REQUEST=0x10, EMIT_MODEL=0x14, EMIT_ORDINAL=EMIT_MODEL,
    EMIT_QUOTA=0x18, EMIT_MASK=0x1c, EMIT_MODE=0x20, EMIT_CORNERS_LEFT=EMIT_MODE,
    EMIT_COMMAND=0x24, EMIT_CENTER=0x28, EMIT_POSE=0x34, EMIT_GEOMETRY=0x38,
    EMIT_CORNERS=0x3c, EMIT_INHERIT=0x40, EMIT_CENTER_Z=0x48,
    EMIT_AVAILABLE=0x4c, EMIT_MOTION=0x6c, EMIT_SELECTED=0x78, EMIT_FRAME=152,
    EMIT_OWNER=EMIT_FRAME+4, EMIT_SOURCE=EMIT_FRAME+8
};
_Static_assert(EMIT_AVAILABLE+4*FC_FRAGMENT_WORDS==EMIT_MOTION,"mask tail at 256 commands");
_Static_assert(EMIT_SELECTED+4*FC_FRAGMENT_WORDS==EMIT_FRAME,"selection ends at return slot");
/* The model can be missing at either level. Clear the list even in
   that case. No mode or random call precedes a valid command table. */
static int gen_fragment_geometry(uint32_t f) {
    uint32_t owner=g_ecx;
    uint32_t model=g_eax?generation_word(g_eax+PC_FX_LINK_SOURCE):0;
    MEM32(f+EMIT_MODEL)=model;
    generation_store(owner+GEN_FX_HEAD,0);
    g_eax=model;
    if (!model) return 0;
    g_eax=generation_word(model);
    MEM32(f+EMIT_GEOMETRY)=g_eax;
    if (!g_eax) return 0;
    g_edx=generation_word(g_eax+GEN_MODEL_MATERIALS);
    generation_store(owner+GEN_FX_MATERIALS,g_edx);
    g_eax=generation_word(g_eax+GEN_MODEL_COMMANDS);
    g_ebx=generation_word(g_eax);
    return 1;
}

/* Preserve the request writes on both sides of the live count read.
   Even a zero budget reaches the mode query. Only a nonzero result
   after reduction proceeds to mask selection and the first draw. */
static int gen_fragment_limits(uint32_t f) {
    g_eax=fc_frame_low8(g_eax,generation_byte(g_ecx+GEN_FX_MAXIMUM));
    FcFragmentRequest request=fc_fragment_request(g_ebx,(int8_t)g_eax);
    MEM32(f+EMIT_REQUEST)=g_ebp=g_ebx;
    if (request.bounded) g_eax&=255;
    if (request.count!=g_ebx) MEM32(f+EMIT_REQUEST)=g_ebp=request.count;
    g_ecx=generation_word(GEN_FRAGMENT_COUNT);
    FcFragmentBudget budget=fc_fragment_budget(g_ebp,g_ecx);
    g_edx=budget.total;
    player_sub(g_edx,FC_FRAGMENT_CAPACITY);
    if (budget.clipped) {
        player_sub(FC_FRAGMENT_CAPACITY,g_ecx);
        MEM32(f+EMIT_REQUEST)=g_ebp=g_eax=budget.allowed;
    }
    generation_call(0x438929,FC_ENTRY(fc_guest_poolpressure),f-4,0);
    uint32_t mode=g_eax;
    MEM32(f+EMIT_MODE)=mode;
    --g_eax;
    if (mode==FC_FRAGMENT_HALF_MODE) MEM32(f+EMIT_REQUEST)=g_ebp=fc_fragment_quantity(g_ebp,mode);
    return g_ebp!=0;
}

typedef struct { uint32_t frame; int include; } GenFragmentMask;

static uint32_t gen_fragment_available(void *context,FcFragmentCursor cursor,uint32_t word) {
    const GenFragmentMask *mask=context;
    uint32_t address=mask->frame+EMIT_AVAILABLE+4*word;
    g_esi=cursor.index;
    g_ebp=cursor.remaining;
    g_edi=mask->include?MEM32(address):generation_word(address);
    return g_edi;
}

/* Preserve the two distinct write and random-call boundaries. The
   selected pass exposes its new word in ESI, the other exposes its index. */
static uint32_t gen_fragment_commit(void *context,FcFragmentBit bit,uint32_t unpicked) {
    const GenFragmentMask *mask=context;
    uint32_t f=mask->frame,available=f+EMIT_AVAILABLE+4*bit.word;
    if (mask->include) {
        uint32_t selected=f+EMIT_SELECTED+4*bit.word;
        g_edx=bit.mask;
        g_ecx=unpicked;
        g_esi=MEM32(selected)|bit.mask;
        player_test(g_esi);
        MEM32(available)=g_ecx;
        g_eax=selected;
        generation_store(g_eax,g_esi);
        gen_random(f,0x438a0a);
    } else {
        g_edx=available;
        g_ecx=bit.shift;
        g_eax=unpicked;
        player_test(g_eax);
        generation_store(g_edx,g_eax);
        gen_random(f,0x438a78);
    }
    return g_eax;
}

static void gen_fragment_mask(uint32_t f) {
    uint32_t available=f+EMIT_AVAILABLE,selected=f+EMIT_SELECTED;
    FcFragmentMask layout=fc_fragment_mask(g_ebx);
    g_edx=layout.full_words;
    if ((int32_t)g_edx>0) gen_fill(available,UINT32_MAX,g_edx);
    if (layout.empty_words) gen_fill(available+4*(g_edx+1),0,layout.empty_words);
    g_ecx=layout.shift;
    g_eax=layout.tail;
    if (g_ecx==32) player_test(UINT32_MAX);
    else player_shift(g_eax,0);
    MEM32(available+4*g_edx)=g_eax;
    /* Even a full selection draws once. Reopen the saved request only
       for the complement, after that call has returned. */
    gen_random(f,0x43898b);
    int include=fc_fragment_include(g_ebx,g_ebp);
    uint32_t requested=include?g_ebp:MEM32(f+EMIT_REQUEST);
    if (include) gen_fill(selected,0,FC_FRAGMENT_WORDS);
    GenFragmentMask mask={f,include};
    FcFragmentSampler sampler={&mask,gen_fragment_available,gen_fragment_commit};
    FcFragmentCursor cursor=fc_fragment_sample(g_ebx,requested,include,g_eax,&sampler);
    g_esi=cursor.index;
    g_ebp=cursor.remaining;
    player_test(g_ebp);
    if (!include) g_ecx=available;
    MEM32(f+EMIT_MASK)=g_ebx=include?selected:available;
}

static void gen_fragment_setup(uint32_t f) {
    g_eax=MEM32(f+EMIT_SOURCE);
    g_ebp=MEM32(f+EMIT_OWNER);
    g_edx=f+EMIT_MOTION;
    GENERATION_INVOKE(f,0x438ac3,FC_ENTRY(fc_guest_fragmentbase),g_ebp,g_eax,g_edx);
    uint32_t model=MEM32(f+EMIT_MODEL);
    MEM8(f+EMIT_INHERIT)=(uint8_t)g_eax;
    uint8_t limit=generation_byte(g_ebp+GEN_FX_QUOTA);
    MEM32(f+EMIT_POSE)=g_ebp+PC_FX_POSE;
    generation_copy(g_ebp+PC_FX_POSE,model+4,12);
    uint32_t requested=0;
    if (limit==FC_FRAGMENT_ALL) requested=g_edx=MEM32(f+EMIT_REQUEST);
    MEM32(f+EMIT_QUOTA)=fc_fragment_attachment_limit(limit,requested,MEM32(f+EMIT_MODE));
    MEM32(f+EMIT_ORDINAL)=0;
    g_esi=UINT32_MAX;
}

/* Choose an optional attachment before copying vertices. The original
   command byte and palette remain independent of the attachment bit. */
static void gen_fragment_source(uint32_t f) {
    g_eax=MEM32(f+EMIT_OWNER);
    int attach=generation_byte(g_eax+GEN_FX_CHILD)!=0;
    if (attach) {
        g_ecx=MEM32(f+EMIT_QUOTA);
        g_eax=MEM32(f+EMIT_ORDINAL);
        attach=fc_fragment_in_quota(g_eax,g_ecx);
    }
    if (attach) {
        player_sub(g_eax,g_ecx);
        GENERATION_INVOKE(f,0x438bbc,FC_ENTRY(fc_guest_effectattach),0,0,0,0,0,0);
        generation_store(g_esi+PART_LINK,g_eax);
        generation_store16(g_eax+PC_FX_LINK_COUNT,generation_half(g_eax+PC_FX_LINK_COUNT)+1);
    }
    uint8_t kind=fc_fragment_kind(generation_word(g_edi),attach);
    generation_store8(g_esi+PART_KIND,kind);
}

static void gen_fragment_vertices(uint32_t f) {
    uint32_t vertices=generation_word(g_ebp+GEN_MODEL_VERTICES);
    uint32_t normals=generation_word(g_ebp+GEN_MODEL_NORMALS);
    vertices=generation_word(vertices+4)+4;
    uint32_t cmd=generation_word(g_edi);
    normals=generation_word(normals+4)+4;
    generation_store16(g_esi+PART_MATERIAL,cmd>>16);
    generation_store8(g_esi+PART_STYLE,generation_byte(g_edi));
    for (unsigned i=0;i<4;i++) {
        unsigned index=i;
        if (i==3) {
            FcFragmentFace face=fc_fragment_face(generation_byte(g_esi+PART_KIND));
            MEM8(f+EMIT_CORNERS)=face.corners;
            if (!face.supported) break;
            index=face.fourth;
        }
        uint32_t source=vertices+8*generation_byte(g_edi+COMMAND_VERTICES+index);
        g_ebx=generation_word(source);
        generation_store(g_esi+8*i,g_ebx);
        generation_store(g_esi+8*i+4,generation_word(source+4));
    }
    player_test(0);
    MEM32(f-4)=5;
    uint32_t normal=normals+8*generation_byte(g_edi+COMMAND_NORMAL);
    MEM32(f-8)=g_esi;
    MEM32(f-12)=g_esi;
    g_eax=generation_word(normal);
    generation_store(g_esi+PART_NORMAL,g_eax);
    g_ecx=generation_word(normal+4);
    g_edx=MEM32(f+EMIT_POSE);
    MEM32(f-16)=g_edx;
    generation_store(g_esi+PART_NORMAL+4,g_ecx);
    generation_call(0x438c82,FC_ENTRY(fc_guest_model_vector),f-20,4);
}

static void gen_fragment_recenter(uint32_t f) {
    uint32_t x=0,y=0,z=0;
    for (unsigned i=0;i<4;i++) {
        uint32_t v=g_esi+8*i;
        x+=generation_half(v);
        y+=generation_half(v+2);
        z+=generation_half(v+4);
    }
    FcPieceCenter c=fc_fragment_center(x,y,z);
    g_ebp=fc_frame_low16(g_ebp,c.x);
    g_ebx=fc_frame_low16(g_ebx,c.y);
    g_ecx=fc_frame_low16(g_ecx,c.z);
    g_edx=0;
    uint32_t corners=MEM32(f+EMIT_CORNERS)&255;
    MEM16(f+EMIT_CENTER_Z)=(uint16_t)c.z;
    if (corners) {
        g_edi=g_esi+8*(corners-1)+4;
        MEM32(f+EMIT_CORNERS_LEFT)=corners;
        do {
            generation_store16(g_edi-4,generation_half(g_edi-4)-g_ebp);
            generation_store16(g_edi-2,generation_half(g_edi-2)-g_ebx);
            uint32_t height=generation_half(g_edi);
            fc_frame_cmp16(height,g_ecx);
            generation_store16(g_edi,height-g_ecx);
            g_eax=g_edi-4;
            GENERATION_INVOKE(f,0x438ce3,FC_ENTRY(fc_guest_vectorestimate),g_eax);
            /* Descending corners overwrite one radius. The first
               vertex wins. The target may change on every estimate. */
            g_ecx=fc_frame_low8(g_ecx,generation_byte(g_esi+PART_KIND));
            uint32_t radius=fc_piece_from_world(g_eax);
            if (g_ecx&FC_FRAGMENT_ATTACHED) {
                g_ecx=generation_word(g_esi+PART_LINK);
                generation_store16(g_ecx+GEN_LINK_RADIUS,radius);
            } else generation_store16(g_esi+PART_RADIUS,radius);
            corners=MEM32(f+EMIT_CORNERS_LEFT);
            g_ecx=fc_frame_low16(g_ecx,MEM16(f+EMIT_CENTER_Z));
            g_edi-=8;
            MEM32(f+EMIT_CORNERS_LEFT)=--corners;
        } while (corners);
    }
    MEM32(f+EMIT_CENTER)=c.x<<4;
    MEM32(f+EMIT_CENTER+4)=c.y<<4;
    MEM32(f+EMIT_CENTER+8)=c.z<<4;
}

/* Choose the storage class once. Each coordinate rereads the origin
   and, for attached faces, the link after the preceding position store. */
static void gen_fragment_place(uint32_t f) {
    int attach=(generation_byte(g_esi+PART_KIND)&FC_FRAGMENT_ATTACHED)!=0;
    g_edi=MEM32(f+EMIT_OWNER);
    for (unsigned i=0;i<3;i++) {
        uint32_t position=generation_word(g_edi+GEN_FX_ORIGIN+4*i)+MEM32(f+EMIT_CENTER+4*i);
        uint32_t target=attach?generation_word(g_esi+PART_LINK)+GEN_LINK_POSITION:g_esi+PART_POSITION;
        generation_store(target+4*i,position);
    }
}

static void gen_fragment_launch(uint32_t f) {
    g_eax=MEM32(f+EMIT_INHERIT);
    g_ecx=f+EMIT_MOTION;
    g_edx=f+EMIT_CENTER;
    g_ebx=0;
    player_test(0);
    MEM32(f-4)=g_esi+PART_VELOCITY;
    MEM32(f-8)=g_esi+PART_GRAVITY;
    MEM32(f-12)=g_esi+PART_YAW_RATE;
    MEM32(f-16)=g_esi+PART_PITCH_RATE;
    MEM32(f-20)=g_eax;
    MEM32(f-24)=g_ecx;
    MEM32(f-28)=g_edx;
    MEM32(f-32)=g_edi;
    generation_store16(g_esi+PART_PITCH,0);
    generation_store16(g_esi+PART_YAW,0);
    generation_call(0x438dc2,FC_ENTRY(fc_guest_piecespeed),f-36,8);
}

static uint16_t gen_fragment_lifetime(void *context) {
    (void)context;
    return generation_half(g_edi+GEN_FX_DURATION);
}
static uint32_t gen_fragment_extra(void *context,uint16_t initial) {
    fc_frame_cmp16(initial,0);
    gen_random(*(const uint32_t *)context,0x438dd0);
    return g_eax;
}

static void gen_fragment_publish(uint32_t f) {
    static const FcFragmentClock timer={gen_fragment_lifetime,gen_fragment_extra};
    FcFragmentTime lifetime=fc_fragment_time(&timer,&f);
    generation_store16(g_esi+PART_LIFETIME,lifetime.ticks);
    uint32_t count=generation_word(GEN_FRAGMENT_COUNT);
    MEM32(f-4)=g_esi;
    g_eax=count+1;
    player_flags(FK_INC,count,1,lifetime.carry);
    MEM32(f-8)=g_edi;
    generation_store(GEN_FRAGMENT_COUNT,g_eax);
    generation_call(0x438df5,FC_ENTRY(fc_guest_fragmentlink),f-12,2);
    /* Recheck the live quota and owner after the link call. */
    g_eax=MEM32(f+EMIT_QUOTA);
    g_ecx=MEM32(f+EMIT_ORDINAL);
    if (fc_fragment_in_quota(g_ecx,g_eax)) {
        g_ecx=MEM32(f+EMIT_OWNER);
        g_eax=fc_frame_low8(g_eax,generation_byte(g_ecx+GEN_FX_CHILD));
        if ((uint8_t)g_eax) {
            g_ecx=fc_frame_low8(g_ecx,generation_byte(g_ecx+PC_FX_MODE))>>1;
            g_edx=generation_word(g_esi+PART_LINK);
            fc_frame_test32(g_ecx,1);
            g_ecx&=1;
            GENERATION_INVOKE(f,0x438e2b,FC_ENTRY(fc_guest_effectbirth),g_edx,0,g_eax,0,g_ecx);
        }
    }
    g_ebx=MEM32(f+EMIT_MASK);
    g_esi=MEM32(f+EMIT_COMMAND);
}

static int gen_fragment_next(uint32_t f) {
    MEM32(f+EMIT_COMMAND)=++g_esi;
    for (;;) {
        FcFragmentBit bit=fc_fragment_bit(g_esi);
        if (generation_word(g_ebx+4*bit.word)&bit.mask) break;
        ++g_esi;
    }
    MEM32(f+EMIT_COMMAND)=g_esi;
    g_ebp=MEM32(f+EMIT_GEOMETRY);
    g_ecx=3*g_esi;
    g_edx=generation_word(g_ebp+GEN_MODEL_COMMANDS);
    g_edi=g_edx+4*g_ecx+4;
    /* Unsupported commands consume their selection, even though no piece
       is taken. Exhaustion of the free list stops the entire emission. */
    uint8_t kind=fc_fragment_kind(generation_word(g_edi),0);
    g_eax=(uint32_t)kind<<8;
    if (!fc_fragment_face(kind).supported) return 1;
    player_sub(g_eax,g_eax);
    generation_call(0x438b87,FC_ENTRY(fc_guest_fragmenttake),f-4,0);
    g_esi=g_eax;
    if (!g_esi) return 0;
    gen_fragment_source(f);
    gen_fragment_vertices(f);
    gen_fragment_recenter(f);
    gen_fragment_place(f);
    gen_fragment_launch(f);
    gen_fragment_publish(f);
    return 1;
}

void fc_guest_fragmentemit(void) {
    uint32_t sp=g_esp,f=sp-EMIT_FRAME;
    g_ecx=MEM32(sp+4);
    g_eax=generation_word(g_ecx+PC_FX_ATTACHMENT);
    fc_frame_save(f+16);
    g_esi=0;
    if (gen_fragment_geometry(f) && gen_fragment_limits(f)) {
        gen_fragment_mask(f);
        gen_fragment_setup(f);
        while (fc_fragment_in_quota(MEM32(f+EMIT_ORDINAL),MEM32(f+EMIT_REQUEST))) {
            if (!gen_fragment_next(f)) break;
            MEM32(f+EMIT_ORDINAL)++;
        }
        g_ebp=MEM32(sp+4);
        g_ecx=generation_word(g_ebp+GEN_FX_HEAD);
        gen_set_lifetime(g_ebp,0);
        if (!g_ecx) generation_store8(g_ebp+PC_FX_FLAGS,generation_byte(g_ebp+PC_FX_FLAGS)|FC_FX_REMOVE);
        g_eax=g_ecx!=0;
    } else g_eax=fc_frame_low8(g_eax,0);
    fc_frame_return(f+16);
    player_add(f+16,136);
    g_esp+=136;
}

static void gen_endpoint_failure(uint32_t f) {
    g_eax=MEM32(f+0x14);
    player_sub(g_eax,g_ebp);
    if (g_eax!=g_ebp) GENERATION_INVOKE(f,0x43f0d3,FC_ENTRY(fc_guest_endpointfree),g_eax);
    g_eax=MEM32(f+0x18);
    player_sub(g_eax,g_ebp);
    if (g_eax!=g_ebp) GENERATION_INVOKE(f,0x43f0e4,FC_ENTRY(fc_guest_endpointfree),g_eax);
    player_test(g_eax=0);
    fc_frame_return(f+16);
}

static void gen_strand_style(uint32_t f) {
    g_ecx=MEM32(f+0x18);
    generation_store(g_esi+4,MEM32(f+0x14));
    uint32_t style=MEM32(f+0x48);
    generation_store(g_esi+8,g_ecx);
    g_edi=MEM32(f+0x20);
    g_ebx=MEM32(f+0x28);
    generation_store16(g_esi+0x14,MEM16(f+0x38));
    generation_store16(g_esi+0xe,style|((style&1)<<13));
    g_edx=fc_frame_low16(style,MEM16(f+0x34));
    generation_store16(g_esi+0x28,MEM16(f+0x3c));
    generation_store16(g_esi+0x24,MEM16(f+0x44));
    g_ecx=fc_frame_low16(g_ecx,MEM16(f+0x30));
    generation_store16(g_esi+0x16,g_edx);
    g_edx=fc_frame_low8(g_edx,MEM8(f+0x2c));
    generation_store8(g_esi+0x26,MEM8(f+0x40));
    uint32_t colors[]={MEM32(f+0x24)&255,g_ebx&255,g_edx&255};
    generation_store(g_esi,0);
    generation_store16(g_esi+12,g_edi);
    for (unsigned i=0;i<3;i++) generation_store8(g_esi+0x1a+i,colors[i]);
    if ((int16_t)g_ecx>=16) {
        g_ecx&=65535;
        for (unsigned i=0;i<3;i++) {
            uint32_t scaled=colors[i]<<12;
            generation_store16(g_esi+0x1e +2*i,scaled/g_ecx);
            g_edx=scaled%g_ecx;
        }
    } else for (unsigned i=0;i<3;i++) generation_store16(g_esi+0x1e +2*i,0);
}

static int gen_strand_arrays(uint32_t f) {
    /* Each active row has N+1 points, with optional halfword velocities.
       Initialize all pointers first so a partial failure can unwind. */
    g_eax=generation_word(g_esi+4);
    if (g_eax && !generation_word(g_eax))
        generation_store16(g_esi+14,generation_half(g_esi+14)&~8u);
    if ((int32_t)g_edi<=0) return 1;
    g_ecx=0;
    for (uint32_t i=0;i<g_edi;i++) {
        generation_store(generation_word(g_esi+16)+16*i+4,0);
        g_edx=generation_word(g_esi+16);
        generation_store(g_edx+16*i,0);
    }
    g_ebx=MEM32(f+0x1c);
    g_edi=0;
    uint32_t lanes=(g_ebx+1)*3;
    do {
        if (generation_half(g_esi+0x14)) {
            g_eax=lanes<<1;
            player_shift(g_eax,lanes>>31);
            GENERATION_INVOKE(f,0x43efe7,FC_ENTRY(fc_guest_poolalloc),g_eax,1);
            g_ecx=generation_word(g_esi+16);
            generation_store(g_edi+g_ecx+4,g_eax);
            g_edx=generation_word(g_esi+16);
            g_eax=generation_word(g_edi+g_edx+4);
            if (!g_eax) return 0;
        }
        g_eax=lanes<<2;
        player_shift(g_eax,(lanes>>30)&1);
        GENERATION_INVOKE(f,0x43f00d,FC_ENTRY(fc_guest_poolalloc),g_eax,1);
        g_ecx=generation_word(g_esi+16);
        generation_store(g_edi+g_ecx,g_eax);
        g_edx=generation_word(g_esi+16);
        g_eax=g_edi+g_edx;
        g_ecx=generation_word(g_eax);
        if (!g_ecx) return 0;
        generation_store16(g_eax+8,g_ebx);
        g_eax=MEM32(f+0x20);
        g_edi+=16;
    } while ((int32_t)++g_ebp<(int32_t)g_eax);
    g_ebp=0;
    return 1;
}

static void gen_strand_unwind(uint32_t f) {
    /* Include the failing row since its velocity block may already exist. */
    player_test(g_ebp);
    if ((int32_t)g_ebp>=0) {
        g_edi=0;
        ++g_ebp;
        do {
            g_eax=generation_word(g_esi+16);
            g_eax=generation_word(g_edi+g_eax+4);
            player_test(g_eax);
            if (g_eax) GENERATION_INVOKE(f,0x43f092,FC_ENTRY(fc_guest_poolfree),g_eax);
            g_ecx=generation_word(g_esi+16);
            g_eax=generation_word(g_edi+g_ecx);
            player_test(g_eax);
            if (g_eax) GENERATION_INVOKE(f,0x43f0a5,FC_ENTRY(fc_guest_poolfree),g_eax);
            g_edi+=16;
            player_flags(FK_DEC,g_ebp,1,g_edi<16);
        } while (--g_ebp);
    }
    g_edx=generation_word(g_esi+16);
    GENERATION_INVOKE(f,0x43f0b7,FC_ENTRY(fc_guest_poolfree),g_edx);
    GENERATION_INVOKE(f,0x43f0c0,FC_ENTRY(fc_guest_poolfree),g_esi);
    g_ebp=0;
}

static void gen_strand_publish(uint32_t f) {
    g_eax=fc_frame_low16(g_eax,generation_half(g_esi+0x28));
    g_edi=0;
    uint32_t rows=generation_half(g_esi+12);
    fc_frame_cmp16(rows,0);
    generation_store16(g_esi+0x18,g_eax);
    if ((int16_t)rows>0) {
        g_ebx=0;
        do {
            g_ebp=generation_word(g_esi+16);
            g_ecx=g_ebx+g_ebp;
            player_add(g_ebx,g_ebp);
            GENERATION_INVOKE(f,0x43f057,FC_ENTRY(fc_guest_strandadvance),g_esi,g_ecx,1);
            g_edx=generation_i16(g_esi+12);
            ++g_edi;
            g_ebx+=16;
            player_sub(g_edi,g_edx);
        } while ((int32_t)g_edi<(int32_t)g_edx);
    }
    generation_store(g_esi,generation_word(0x4a2ab0));
    generation_store(0x4a2ab0,g_esi);
    g_eax=g_esi;
    fc_frame_return(f+16);
}

void fc_guest_strandbuild(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    GENERATION_INVOKE(f,0x43eea8,FC_ENTRY(fc_guest_poolalloc),44,1);
    g_esi=g_eax;
    g_ebp=0;
    if (g_esi) {
        gen_strand_style(f);
        g_eax=g_edi<<4;
        player_shift(g_eax,(g_edi>>28)&1);
        GENERATION_INVOKE(f,0x43ef7d,FC_ENTRY(fc_guest_poolalloc),g_eax,1);
        generation_store(g_esi+16,g_eax);
        if (!g_eax) {
            player_sub(g_eax,0);
            GENERATION_INVOKE(f,0x43ef8d,FC_ENTRY(fc_guest_poolfree),g_esi);
        } else if (gen_strand_arrays(f)) {
            gen_strand_publish(f);
            return;
        } else gen_strand_unwind(f);
    }
    gen_endpoint_failure(f);
}
void fc_guest_resume_strandbuild_0(void) { gen_endpoint_failure(g_esp); }

void fc_guest_strandretire(void) {
    g_eax=MEM32(g_esp+4);
    uint32_t flags=generation_byte(g_eax+15)|16;
    fc_frame_test8(flags,flags);
    generation_store8(g_eax+15,flags);
    g_esp+=4;
}

enum GenStrandPhase {
    STRAND_CREATE,STRAND_SETTINGS,STRAND_ATTACHED,STRAND_ACTOR_PAIR,STRAND_FIXED_PAIR,
    STRAND_PAIR,STRAND_PARTIAL,STRAND_COPY,STRAND_RELEASE,STRAND_STOP,STRAND_ENABLED,
    STRAND_IGNORE,STRAND_DEFAULT
};

static void gen_strand_radius(uint32_t settings) {
    if (settings&8) player_test(g_eax=0);
    else {
        fc_frame_test8(settings,8);
        g_eax=generation_i16(g_edi+0x48);
    }
}

static void gen_actor_pair(uint32_t f) {
    g_ecx=MEM32(f+0x14);
    MEM32(f-4)=g_ebp;
    MEM32(f-8)=g_eax;
    MEM32(f-12)=g_ecx;
    g_eax=generation_i8(g_esi+14);
    MEM32(f-16)=g_eax;
    MEM32(f-20)=g_edx;
    MEM32(f-24)=g_ebx;
    generation_call(0x43f286,FC_ENTRY(fc_guest_endpointactor),f-28,6);
    uint32_t flags=MEM32(f+0x20);
    g_edx=fc_frame_low16(g_edx,generation_half(g_edi+0x48));
    g_ebp=g_eax;
    g_eax=generation_i8(g_esi+14);
    g_ecx=MEM32(f+0x18);
    GENERATION_INVOKE(f,0x43f2a7,FC_ENTRY(fc_guest_endpointactor),g_ebx,g_ecx,g_eax,0,g_edx,flags);
    g_ebx=g_eax;
}

static void gen_strand_endpoints(uint32_t f,enum GenStrandPhase phase) {
    if (phase==STRAND_CREATE) {
        g_ecx=generation_word(g_esi+0x1c);
        g_edx=g_ecx?generation_word(g_ecx+0x34):0;
        MEM32(f+0x18)=g_edx;
        phase=STRAND_SETTINGS;
    }
    if (phase==STRAND_SETTINGS) {
        g_edi=generation_word(g_esi+0x20);
        MEM16(f+0x14)=generation_half(g_esi+0x12);
        g_eax=fc_frame_low16(g_eax,generation_half(g_edi+0x4a));
        FcStrandFlags flags=fc_strand_flags(g_eax,generation_byte(g_edi+0x32));
        g_ebp=flags.first;
        g_ebx=flags.style;
        MEM32(f+0x20)=flags.second;
        MEM32(f+0x1c)=flags.style;
        if (g_edx) {
            g_ebx=g_ecx && !generation_byte(g_ecx+0x38)?generation_word(g_ecx+4):0;
            phase=STRAND_ATTACHED;
        } else {
            player_test(0);
            g_edx=MEM32(f+0x20);
            g_ecx=fc_frame_low16(g_ecx,generation_half(g_edi+0x48));
            g_eax=g_esi+0x58;
            GENERATION_INVOKE(f,0x43f2c3,FC_ENTRY(fc_guest_endpointfixed),g_eax,0,g_ecx,g_edx);
            g_ebx=g_eax;
            gen_strand_radius(generation_byte(g_edi+0x4a));
            phase=STRAND_FIXED_PAIR;
        }
    }
    if (phase==STRAND_ATTACHED) {
        if (generation_byte(g_esi+0x1b)&1) MEM32(f+0x1c)|=8;
        gen_strand_radius(g_eax);
        phase=STRAND_ACTOR_PAIR;
    }
    if (phase==STRAND_ACTOR_PAIR) gen_actor_pair(f);
    if (phase==STRAND_FIXED_PAIR) {
        uint32_t radius=g_eax;
        g_edx=MEM32(f+0x14);
        g_eax=g_esi+0x58;
        GENERATION_INVOKE(f,0x43f2e7,FC_ENTRY(fc_guest_endpointfixed),g_eax,g_edx,radius,g_ebp);
        g_ebp=g_eax;
    }
}

static void gen_strand_replace(uint32_t f) {
    g_eax=generation_word(g_esi+0x64);
    player_test(g_eax);
    if (g_eax) GENERATION_INVOKE(f,0x43f31f,FC_ENTRY(fc_guest_strandretire),g_eax);
    /* Preserve prior high lanes while assembling the fourteen-word
       creation packet. Some fields are only signed halfwords or bytes. */
    g_eax=MEM32(f+0x1c);
    g_ecx=fc_frame_low16(g_ecx,generation_half(g_edi+0x2e));
    g_edx=fc_frame_low16(g_edx,generation_half(g_edi+0x44));
    MEM32(f-4)=g_eax;
    g_eax=fc_frame_low16(g_eax,generation_half(g_edi+0x42));
    MEM32(f-8)=g_ecx;
    g_ecx=fc_frame_low16(g_ecx,generation_half(g_edi+0x40));
    MEM32(f-12)=0;
    MEM32(f-16)=g_edx;
    g_edx=fc_frame_low16(g_edx,generation_half(g_edi+0x3e));
    MEM32(f-20)=g_eax;
    g_eax=fc_frame_low8(g_eax,generation_byte(g_edi+0x3d));
    MEM32(f-24)=g_ecx;
    g_ecx=fc_frame_low8(g_ecx,generation_byte(g_edi+0x3c));
    MEM32(f-28)=g_edx;
    g_edx=fc_frame_low8(g_edx,generation_byte(g_edi+0x3b));
    MEM32(f-32)=g_eax;
    MEM32(f-36)=g_ecx;
    g_eax=generation_i16(g_edi+0x38);
    g_ecx=generation_i16(g_edi+0x36);
    MEM32(f-40)=g_edx;
    MEM32(f-44)=g_eax;
    MEM32(f-48)=g_ecx;
    MEM32(f-52)=g_ebp;
    MEM32(f-56)=g_ebx;
    generation_call(0x43f35f,FC_ENTRY(fc_guest_strandbuild),f-60,14);
    player_test(g_eax);
    g_edx=g_eax!=0;
    generation_store(g_esi+0x64,g_eax);
    g_eax=g_edx;
}

static void gen_strand_dispatch(uint32_t f,enum GenStrandPhase phase) {
    switch (phase) {
    case STRAND_COPY:
        GENERATION_INVOKE(f,0x43f37c,FC_ENTRY(fc_guest_poolalloc),104,1);
        player_test(g_eax);
        if (g_eax) {
            generation_copy(g_eax,g_esi,26);
            g_ecx=0;
        }
        break;
    case STRAND_RELEASE:
        g_eax=generation_word(g_esi+0x64);
        player_test(g_eax);
        if (g_eax) GENERATION_INVOKE(f,0x43f3a3,FC_ENTRY(fc_guest_strandretire),g_eax);
        GENERATION_INVOKE(f,0x43f3ac,FC_ENTRY(fc_guest_poolfree),g_esi);
        player_test(g_eax=0);
        break;
    case STRAND_STOP: {
        g_ecx=generation_word(g_esi+0x20);
        g_eax=1;
        uint32_t mode=generation_byte(g_ecx+0x4a);
        fc_frame_test8(mode,16);
        if (mode&16) {
            uint32_t flags=generation_byte(g_esi+15)|1;
            fc_frame_test8(flags,flags);
            generation_store8(g_esi+15,flags);
        }
        break;
    }
    case STRAND_ENABLED:
        g_edx=generation_word(g_esi+0x20);
        g_eax=generation_byte(g_edx+0x4a)>>4;
        fc_frame_test32(g_eax,1);
        g_eax&=1;
        break;
    case STRAND_IGNORE:
        player_test(g_eax=0);
        break;
    case STRAND_DEFAULT:
        GENERATION_INVOKE(f,0x43f3ef,FC_ENTRY(fc_guest_effectcommon),g_edi,g_esi,g_ebp,g_ebx);
        break;
    default:
        if (phase!=STRAND_PARTIAL) {
            gen_strand_endpoints(f,phase);
            if (g_ebx && g_ebp) {
                gen_strand_replace(f);
                break;
            }
            player_test(g_ebp);
            if (g_ebx || g_ebp) {
                MEM32(f-4)=g_ebp?g_ebp:g_ebx;
                phase=STRAND_PARTIAL;
            }
        }
        if (phase==STRAND_PARTIAL) generation_call(0x43f301,FC_ENTRY(fc_guest_endpointfree),f-8,1);
        generation_store(g_esi+0x64,0);
        player_test(g_eax=0);
        break;
    }
    fc_frame_return(f+16);
}

void fc_guest_strandcallback(void) {
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    g_ebx=MEM32(sp+16);
    g_ebp=MEM32(sp+12);
    g_esi=MEM32(sp+8);
    g_edi=MEM32(sp+4);
    GENERATION_INVOKE(f,0x43f1b8,FC_ENTRY(fc_guest_effectprefix),g_edi,g_esi,g_ebp,g_ebx);
    enum GenStrandPhase phase=STRAND_IGNORE;
    if (!g_eax) {
        static const enum GenStrandPhase methods[]={
            STRAND_CREATE,STRAND_IGNORE,STRAND_COPY,STRAND_IGNORE,STRAND_IGNORE,STRAND_DEFAULT,
            STRAND_ENABLED,STRAND_STOP,STRAND_DEFAULT,STRAND_IGNORE,STRAND_RELEASE
        };
        player_sub(g_edi,10);
        if (g_edi<=10) {
            FC_SWITCH(0x43f3fc+4*g_edi);
            phase=methods[g_edi];
        } else phase=STRAND_DEFAULT;
    }
    gen_strand_dispatch(f,phase);
}
void fc_guest_resume_strandcallback_0(void) { gen_strand_dispatch(g_esp,STRAND_CREATE); }
void fc_guest_resume_strandcallback_1(void) { gen_strand_dispatch(g_esp,STRAND_SETTINGS); }
void fc_guest_resume_strandcallback_2(void) { gen_strand_dispatch(g_esp,STRAND_ATTACHED); }
void fc_guest_resume_strandcallback_3(void) { gen_strand_dispatch(g_esp,STRAND_ACTOR_PAIR); }
void fc_guest_resume_strandcallback_4(void) { gen_strand_dispatch(g_esp,STRAND_FIXED_PAIR); }
void fc_guest_resume_strandcallback_5(void) { gen_strand_dispatch(g_esp,STRAND_PAIR); }
void fc_guest_resume_strandcallback_6(void) { gen_strand_dispatch(g_esp+4,STRAND_PARTIAL); }
void fc_guest_resume_strandcallback_7(void) { gen_strand_dispatch(g_esp,STRAND_COPY); }
void fc_guest_resume_strandcallback_8(void) { gen_strand_dispatch(g_esp,STRAND_RELEASE); }
void fc_guest_resume_strandcallback_9(void) { gen_strand_dispatch(g_esp,STRAND_STOP); }
void fc_guest_resume_strandcallback_10(void) { gen_strand_dispatch(g_esp,STRAND_ENABLED); }
void fc_guest_resume_strandcallback_11(void) { gen_strand_dispatch(g_esp,STRAND_IGNORE); }
void fc_guest_resume_strandcallback_12(void) { gen_strand_dispatch(g_esp,STRAND_DEFAULT); }

/* The two ends use the same local direction and radius at different
   times. The intermediate rotation belongs to the live area record. */
static void gen_area_direction(uint32_t f,unsigned second,uint32_t deadline) {
    uint32_t x=generation_word(g_esi+PC_ENDPOINT_DX);
    if (!second) generation_store(g_esi+PC_ENDPOINT_DEADLINE,deadline);
    uint32_t y=second?0:generation_word(g_esi+PC_ENDPOINT_DY);
    uint32_t radius=generation_i16(g_edi+PC_PULSE_RADIUS);
    if (second) y=generation_word(g_esi+PC_ENDPOINT_DY);
    MEM32(f+0x10)=fc_effect_axis(x,radius).value;
    uint32_t z=generation_word(g_esi+PC_ENDPOINT_DZ);
    MEM32(f+0x14)=fc_effect_axis(y,radius).value;
    FcEffectAxis last=fc_effect_axis(z,radius);
    MEM32(f+0x18)=last.value;
    player_shift(last.value,last.carry);
    g_eax=g_edi+PC_PULSE_BASIS;
    g_ecx=f+0x10;
    g_edx=second?last.value:g_ecx;
    MEM32(f-8)=g_ecx;
    MEM32(f-12)=g_ecx;
    MEM32(f-16)=g_eax;
    if (second) generation_call(0x44ccd8,FC_ENTRY(fc_guest_transform_many),f-20,4);
    else generation_call(0x44cb6b,FC_ENTRY(fc_guest_transform_many),f-20,4);
}

static void gen_area_endpoint(uint32_t f,unsigned second) {
    uint32_t x=generation_word(g_edi+PC_PULSE_X);
    uint32_t y=0,z=0;
    if (second) {
        z=generation_word(g_edi+PC_PULSE_Z);
        MEM32(f+0x10)+=x;
        y=generation_word(g_edi+PC_PULSE_Y);
        MEM32(f+0x18)+=z;
    } else {
        y=generation_word(g_edi+PC_PULSE_Y);
        MEM32(f+0x10)+=x;
        MEM32(f+0x14)+=y;
        z=generation_word(g_edi+PC_PULSE_Z);
    }
    g_eax=y;
    g_ecx=z;
    g_edx=f+0x10;
    uint32_t dest=second?f+0x14:f+0x18;
    g_ebp=MEM32(dest);
    player_add(g_ebp,second?y:z);
    g_ebp+=second?y:z;
    MEM32(f-4)=0;
    MEM32(f-8)=16;
    MEM32(f-12)=0;
    MEM32(f-16)=g_edx;
    MEM32(dest)=g_ebp;
    if (second) generation_call(0x44cd12,FC_ENTRY(fc_guest_endpointfixed),f-20,4);
    else generation_call(0x44cba5,FC_ENTRY(fc_guest_endpointfixed),f-20,4);
}

static void gen_area_reflect(uint32_t cell,uint32_t limit) {
    g_ecx=fc_frame_low16(g_ecx,generation_half(cell));
    uint32_t diff=limit-g_ecx;
    if ((int16_t)diff<0) {
        player_add(diff,limit);
        generation_store16(cell,diff+limit);
    } else {
        uint32_t sum=limit+g_ecx;
        fc_frame_test16(sum,sum);
        if ((int16_t)sum<0) {
            player_sub(0u-limit,sum);
            g_ecx=0u-limit-sum;
            generation_store16(cell,g_ecx);
        }
    }
}

static void gen_area_turn(uint32_t f) {
    g_ebp=(uint32_t)(int8_t)g_ebx;
    gen_random(f,0x44cbb4);
    g_ecx=generation_i8(g_esi+PC_ENDPOINT_TURN);
    g_eax=(uint32_t)((int32_t)g_eax>>22);
    uint32_t old=generation_half(g_esi+2*g_ebp+PC_ENDPOINT_ANGLE_Y);
    uint32_t sum=(uint16_t)g_eax+old;
    player_flags(FK_NARROW(FK_ADD,16),g_eax<<16,old<<16,sum>65535);
    g_eax=fc_frame_low16(g_eax,sum);
    generation_store16(g_esi+2*g_ecx+PC_ENDPOINT_ANGLE_Y,g_eax);
    gen_random(f,0x44cbca);
    uint32_t index=generation_i8(g_esi+PC_ENDPOINT_TURN);
    uint32_t angle=generation_half(g_esi+2*g_ebp+PC_ENDPOINT_ANGLE_X);
    generation_store16(g_esi+2*index+PC_ENDPOINT_ANGLE_X,angle+((int32_t)g_eax>>22));
    uint32_t dome=generation_word(g_edi+PC_PULSE_DOME);
    if (generation_byte(dome+PC_DOME_FLAGS)&FC_DOME_FORWARD) {
        g_ecx=generation_i8(g_esi+PC_ENDPOINT_TURN);
        gen_area_reflect(g_esi+2*g_ecx+PC_ENDPOINT_ANGLE_Y,0x400);
    }
    dome=generation_word(g_edi+PC_PULSE_DOME);
    uint32_t mode=generation_byte(dome+PC_DOME_FLAGS);
    fc_frame_test8(mode,FC_DOME_HALF_COLUMN_STEPS);
    if (mode&FC_DOME_HALF_COLUMN_STEPS) {
        uint32_t slot=generation_i8(g_esi+PC_ENDPOINT_TURN);
        gen_area_reflect(g_esi+2*slot+PC_ENDPOINT_ANGLE_X,0x200);
    }
    g_eax=generation_i8(g_esi+PC_ENDPOINT_TURN);
    g_ecx=generation_i16(g_esi+2*g_eax+PC_ENDPOINT_ANGLE_X);
    MEM32(f-4)=f+0x1c;
    MEM32(f-8)=0;
    g_edx=generation_i16(g_esi+2*g_eax+PC_ENDPOINT_ANGLE_Y);
    MEM32(f-12)=g_ecx;
    MEM32(f-16)=g_edx;
    generation_call(0x44cc77,FC_ENTRY(fc_guest_worldbasis),f-20,4);
}

void fc_guest_areapulse(void) {
    uint32_t sp=g_esp,f=sp-64;
    g_eax=generation_word(GEN_CLOCK);
    fc_frame_save(f+16);
    g_esi=MEM32(sp+8);
    if ((int32_t)g_eax>(int32_t)generation_word(g_esi+PC_ENDPOINT_DEADLINE)) {
        g_ebx=fc_frame_low8(g_ebx,generation_byte(g_esi+PC_ENDPOINT_TURN)^1);
        fc_frame_test8(g_ebx,g_ebx);
        gen_random(f,0x44cb0f);
        uint32_t deadline=generation_word(GEN_CLOCK)+(g_eax&127)+63;
        g_edi=MEM32(sp+4);
        MEM32(f-4)=1;
        gen_area_direction(f,0,deadline);
        gen_area_endpoint(f,0);
        MEM32(sp+8)=g_eax;
        gen_area_turn(f);
        generation_store(g_esi+PC_ENDPOINT_DX,MEM32(f+0x34));
        MEM32(f-4)=1;
        generation_store(g_esi+PC_ENDPOINT_DY,MEM32(f+0x38));
        generation_store(g_esi+PC_ENDPOINT_DZ,MEM32(f+0x3c));
        gen_area_direction(f,1,0);
        gen_area_endpoint(f,1);
        uint32_t second=g_eax;
        g_eax=MEM32(sp+8);
        GENERATION_INVOKE(f,0x44cd3e,FC_ENTRY(fc_guest_strandbuild),g_eax,second,8,1,48,48,64,512,0x3000,0,0,0,0,1);
        generation_store8(g_esi+PC_ENDPOINT_TURN,g_ebx);
        gen_random(f,0x44cd49);
        g_eax&=7;
        /* A miss leaves a previous request pending. The contact scan
           owns selection and cleanup after all twelve turns. */
        if (g_eax==7)
            generation_store8(g_esi+PC_ENDPOINT_FLAGS,generation_byte(g_esi+PC_ENDPOINT_FLAGS)|PC_ENDPOINT_PENDING);
    }
    fc_frame_return(f+16);
    player_add(f+16,48);
    g_esp+=48;
}

void fc_guest_actorscript(void) {
    uint32_t sp=g_esp;
    g_ecx=MEM32(sp+4);
    g_eax=generation_word(g_ecx+PC_ACTOR_EVENT_SCRIPT);
    player_test(g_eax);
    if (g_eax) {
        uint32_t head=generation_byte(g_eax);
        fc_frame_cmp8(head,0);
        if (head) {
            MEM32(sp-4)=g_ecx;
            uint32_t status=generation_half(g_ecx+PC_ACTOR_HEALTH);
            fc_frame_cmp16(status,0);
            g_edx=(int16_t)status<0;
            MEM32(sp-8)=UINT32_MAX;
            MEM32(sp-12)=g_edx;
            MEM32(sp-16)=g_eax;
            generation_call(0x43b791,FC_ENTRY(fc_guest_mission_expression),sp-20,4);
        }
    }
    g_esp=sp+4;
}

#include "gameplay/actors/rewrite_actor_selection.h"

static int gen_actor_candidate(uint32_t f);
static const PcSelection solo_selection={
    FC_ONE_CENTER,generation_word,generation_byte,generation_store,gen_actor_candidate
};

static void gen_select_start(uint32_t f) {
    uint32_t session=generation_word(PC_SESSION);
    pc_selection_capacity(&solo_selection,session);
    uint32_t player=generation_word(PC_PLAYER_ACTORS);
    MEM32(f+PC_SOLO_BEST)=0;
    MEM32(f+PC_SOLO_DISTANCE)=0x40000000;
    g_edx=generation_word(player+PC_ACTOR_X);
    MEM32(f+PC_PICK_Z)=generation_word(player+PC_ACTOR_Z);
    uint32_t focus=generation_word(PC_SELECTION_FOCUS);
    MEM32(f+PC_PICK_X)=g_edx;
    if (focus) {
        g_edx=generation_word(focus+PC_ACTOR_X);
        MEM32(f+PC_PICK_X)=g_edx;
        MEM32(f+PC_PICK_Z)=generation_word(focus+PC_ACTOR_Z);
    }
    MEM32(f+PC_SOLO_DUE)=0;
    MEM32(f+PC_PICK_RADIUS)=FC_SELECTION_RADIUS;
}

static void gen_move_sound(uint32_t f) {
    g_eax=generation_word(g_esi+PC_ACTOR_X);
    MEM32(f-4)=g_ecx;
    g_ecx=generation_word(g_esi+PC_ACTOR_ID);
    MEM32(f-8)=UINT32_MAX;
    MEM32(f-12)=g_edx;
    MEM32(f-16)=g_eax;
    MEM32(f-20)=g_ecx;
    generation_call(0x43b6e1,FC_ENTRY(fc_guest_association_move),f-24,5);
}

static void gen_actor_audio(uint32_t f) {
    if (!fc_selection_near(g_ecx)) {
        if (g_eax&FC_ACTOR_CHANNEL_ACTIVE) {
            fc_frame_test32(g_eax,FC_ACTOR_CHANNEL_ACTIVE);
            g_edx=generation_i8(g_esi+PC_ACTOR_CHANNEL_HANDLE);
            g_eax=generation_word(g_esi+PC_ACTOR_ID);
            GENERATION_INVOKE(f,0x43b6fb,FC_ENTRY(fc_guest_channelstop),g_eax,g_edx);
            g_eax=generation_word(g_esi+PC_ACTOR_FLAGS)&~FC_ACTOR_CHANNEL_ACTIVE;
            generation_store(g_esi+PC_ACTOR_FLAGS,g_eax);
        }
        return;
    }
    pc_selection_script(&solo_selection,f);
    g_ecx=fc_frame_low8(g_ecx,generation_byte(g_esi+PC_ACTOR_CHANNEL));
    if (!(uint8_t)g_ecx) return;
    if (g_eax&FC_ACTOR_CHANNEL_ACTIVE) {
        fc_frame_test32(g_eax,FC_ACTOR_CHANNEL_ACTIVE);
        g_ecx=generation_i8(g_esi+PC_ACTOR_CHANNEL_HANDLE);
        g_edx=generation_word(g_esi+PC_ACTOR_Z);
        gen_move_sound(f);
    } else {
        uint32_t z=generation_word(g_esi+PC_ACTOR_Z);
        g_ecx=generation_word(g_esi+PC_ACTOR_X);
        g_edx=generation_word(g_esi+PC_ACTOR_ID);
        MEM32(f-4)=UINT32_MAX;
        MEM32(f-8)=z;
        player_test(0);
        g_eax=generation_byte(g_esi+PC_ACTOR_CHANNEL);
        MEM32(f-12)=g_ecx;
        MEM32(f-16)=g_edx;
        MEM32(f-20)=g_eax;
        generation_call(0x43b6b5,FC_ENTRY(fc_guest_association_add),f-24,5);
        generation_store8(g_esi+PC_ACTOR_CHANNEL_HANDLE,g_eax);
        if ((int8_t)g_eax>=0) {
            g_eax=generation_word(g_esi+PC_ACTOR_FLAGS)|FC_ACTOR_CHANNEL_ACTIVE;
            generation_store(g_esi+PC_ACTOR_FLAGS,g_eax);
        }
    }
}

static int gen_actor_candidate(uint32_t f) {
    g_eax=generation_word(g_esi+PC_ACTOR_ID);
    if (!fc_roster_member(g_eax)) return 0;
    uint32_t x=generation_word(g_esi+PC_ACTOR_X)-MEM32(f+PC_PICK_X);
    uint32_t z=generation_word(g_esi+PC_ACTOR_Z)-MEM32(f+PC_PICK_Z);
    FcSelectionDistance dist=fc_selection_distance(x,z);
    g_ebp=dist.depth_sign;
    g_edi=dist.depth_term;
    g_ecx=dist.distance;
    if (!pc_select_actor(&solo_selection,f)) {
        if (g_eax&FC_ACTOR_CHANNEL_ACTIVE) {
            fc_frame_test32(g_eax,FC_ACTOR_CHANNEL_ACTIVE);
            g_ecx=generation_i8(g_esi+PC_ACTOR_CHANNEL_HANDLE);
            g_edx=generation_word(g_esi+PC_ACTOR_ID);
            GENERATION_INVOKE(f,0x43b641,FC_ENTRY(fc_guest_channelstop),g_edx,g_ecx);
            g_eax=generation_word(g_esi+PC_ACTOR_FLAGS)&~FC_ACTOR_CHANNEL_ACTIVE;
            generation_store(g_esi+PC_ACTOR_FLAGS,g_eax);
        }
        return 0;
    }
    gen_actor_audio(f);
    return 1;
}

static void gen_actor_select(uint32_t f,enum PcSelectionStart phase) {
    pc_build_selection(&solo_selection,f,phase);
    if (g_eax) GENERATION_INVOKE(f,0x43b757,FC_ENTRY(fc_guest_actorscript),g_eax);
    fc_frame_return(f+16);
    player_add(f+16,28);
    g_esp+=28;
}

void fc_guest_actorselect(void) {
    uint32_t f=g_esp-44;
    fc_frame_save(f+16);
    gen_select_start(f);
    gen_actor_select(f,PC_PICK_BEGIN);
}
void fc_guest_resume_actorselect_0(void) { gen_actor_select(g_esp,PC_PICK_BEGIN); }
void fc_guest_resume_actorselect_1(void) { gen_actor_select(g_esp,PC_PICK_VISIT); }
void fc_guest_resume_actorselect_2(void) {
    uint32_t f=g_esp;
    gen_move_sound(f);
    gen_actor_select(f,PC_PICK_APPEND);
}
void fc_guest_resume_actorselect_3(void) {
    generation_store(g_esi+PC_ACTOR_FLAGS,g_eax);
    gen_actor_select(g_esp,PC_PICK_APPEND);
}
void fc_guest_resume_actorselect_4(void) { gen_actor_select(g_esp,PC_PICK_APPEND); }

/* Guest boundary for actor updates, resource selection and control
   records. Interior entries resume using the original in-flight packet. */
#include "native_combat.h"
#include "native_health.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/ai/native_flight.h"
#include "gameplay/ai/rewrite_aircraft_layout.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "audio/rewrite_voice_layout.h"
#include "gameplay/actors/native_moving_platform.h"
#include "gameplay/actors/rewrite_moving_platform_layout.h"
#include "native_cadence.h"
#include "rewrite_cadence_layout.h"
#include "gameplay/actors/rewrite_component_layout.h"
#include "gameplay/player/rewrite_form_layout.h"
#include "math/native_integer.h"
#include "rewrite_impact_layout.h"
#include "rendering/effects/native_generation.h"
#include "gameplay/actors/native_actor_selection.h"
#include "gameplay/scripts/native_commands.h"
#include "gameplay/scripts/native_messages.h"
#include "gameplay/missions/native_region.h"
#include "gameplay/missions/rewrite_region_layout.h"
#include "rewrite_combat_frame.h"

#ifndef FC_CLASSIFIER
#define FC_CLASSIFIER(address) ((void)0)
#endif

static inline void battle_false(void) {
    g_eax=fc_frame_low8(g_eax,0);
    fc_frame_test8(0,0);
}

static inline uint32_t battle_shift_right(uint32_t value,unsigned n) {
    uint32_t result=fc_asr32(value,n);
    player_shift(result,(value>>(n-1))&1);
    return result;
}

static inline uint32_t battle_shift_left(uint32_t value,unsigned n) {
    player_shift(value<<n,(value>>(32-n))&1);
    return value<<n;
}

void fc_guest_healthband(void) {
    uint32_t sp=g_esp,max_health=MEM32(sp+8);
    g_ecx=MEM32(sp+4);
    FcHealthReading reading=fc_health_band((int32_t)g_ecx,(int32_t)max_health);
    g_eax=reading.band;
    /* The lower two returns leave the threshold in EDX. The upper
       two leave the band and the flags from adding two to a boolean. */
    if (reading.band<=FC_HEALTH_BAND_LOW) {
        g_edx=(uint32_t)reading.threshold;
        if (reading.band==FC_HEALTH_BAND_CRITICAL) player_test(g_eax);
        else player_sub(g_ecx,g_edx);
    } else {
        g_edx=g_eax;
        player_add(g_eax-2,2);
    }
    g_esp=sp+4;
}

void fc_guest_healthrefresh(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-8)=g_edi;
    uint16_t health=(uint16_t)combat_half(g_esi+PC_ACTOR_HEALTH);
    fc_frame_cmp16(health,0);
    if (!fc_actor_dying(health)) {
        /* Compare the supplied previous amount first. Read both live
           fields again for the second call, then look up the aggregate. */
        g_eax=combat_i16(g_esi+PC_ACTOR_MAX_HEALTH);
        g_ecx=MEM32(sp+8);
        COMBAT_INVOKE(sp-8,0x42bac7,FC_ENTRY(fc_guest_healthband),g_ecx,g_eax);
        g_edx=combat_i16(g_esi+PC_ACTOR_MAX_HEALTH);
        g_edi=g_eax;
        g_eax=combat_i16(g_esi+PC_ACTOR_HEALTH);
        COMBAT_INVOKE(sp-8,0x42badb,FC_ENTRY(fc_guest_healthband),g_eax,g_edx);
        g_ecx=combat_byte(g_esi+PC_ACTOR_BANDS);
        g_edx=combat_word(pc_impact_aggregate(g_ecx));
        player_test(g_edx);
        if (g_edx) player_sub(g_eax,g_edi);
        if (fc_injury_requested(g_edx,g_edi,g_eax)) {
            g_eax=combat_word(g_esi+PC_ACTOR_FLAGS)|FC_ACTOR_INJURY_PENDING;
            fc_frame_test_value8(g_eax>>8);
            combat_store(g_esi+PC_ACTOR_FLAGS,g_eax);
        }
    }
    g_edi=MEM32(sp-8);
    fc_frame_return_esi(sp);
}

/* The actor holds an association index. Every occupied row is released.
   Stop its voice first if the mixer assigned one. */
void fc_guest_channelstop(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+8);
    MEM32(sp-4)=g_esi;
    player_test(g_eax);
    if ((int32_t)g_eax>=0) {
        g_ecx=3*g_eax;
        g_edx=(PC_ASSOC_BYTES/4u)*g_eax;
        g_esi=pc_sound_association(g_eax);
        g_eax=combat_word(g_esi+PC_ASSOC_OWNER);
        player_sub(g_eax,UINT32_MAX);
        if (g_eax!=UINT32_MAX) {
            g_eax=combat_word(g_esi+PC_ASSOC_VOICE);
            combat_store(g_esi+PC_ASSOC_OWNER,UINT32_MAX);
            player_test(g_eax);
            if (g_eax) COMBAT_INVOKE(sp-4,0x432de0,FC_ENTRY(fc_guest_voice_stop),g_eax);
            COMBAT_INVOKE(sp-4,0x432de9,FC_ENTRY(fc_guest_channelrelease),g_esi);
        }
    }
    fc_frame_return_esi(sp);
}

/* Also a standalone entry at startup. The count-underflow path jumps
   here without pushing another return address. */
static void reset_sound_associations(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    for (unsigned index=0;index<PC_ASSOC_CAPACITY;++index) {
        uint32_t slot=pc_sound_association(index);
        combat_store8(slot+PC_ASSOC_INDEX,index);
        combat_store(slot+PC_ASSOC_OWNER,UINT32_MAX);
        combat_store(slot+PC_ASSOC_NEXT,slot+PC_ASSOC_BYTES);
    }
    g_eax=g_ecx=pc_sound_association(PC_ASSOC_CAPACITY);
    g_edx=PC_ASSOC_CAPACITY;
    player_sub(g_edx,PC_ASSOC_CAPACITY);
    combat_store(g_ecx-PC_ASSOC_BYTES+PC_ASSOC_NEXT,0);
    combat_store(PC_ASSOC_COUNT,0);
    combat_store(PC_ASSOC_FIRST,0);
    combat_store(PC_ASSOC_LAST,0);
    combat_store(PC_ASSOC_FREE,PC_ASSOC_TABLE);
    fc_frame_return_esi(sp);
}

void fc_guest_channelrelease(void) {
    g_eax=MEM32(g_esp+4);
    uint32_t previous=combat_word(g_eax+PC_ASSOC_PREV);
    uint32_t next=combat_word(g_eax+PC_ASSOC_NEXT);
    combat_store(previous?previous+PC_ASSOC_NEXT:PC_ASSOC_FIRST,next);
    g_ecx=combat_word(g_eax+PC_ASSOC_NEXT);
    if (g_ecx) combat_store(g_ecx+PC_ASSOC_PREV,combat_word(g_eax+PC_ASSOC_PREV));
    else {
        g_ecx=combat_word(g_eax+PC_ASSOC_PREV);
        combat_store(PC_ASSOC_LAST,g_ecx);
    }
    g_edx=combat_word(PC_ASSOC_FREE);
    combat_store(g_eax+PC_ASSOC_NEXT,g_edx);
    combat_store(PC_ASSOC_FREE,g_eax);
    g_eax=combat_word(PC_ASSOC_COUNT);
    if (!g_eax) reset_sound_associations();
    else {
        player_flags(FK_DEC,g_eax,1,0);
        --g_eax;
        combat_store(PC_ASSOC_COUNT,g_eax);
        g_esp+=4;
    }
}
void fc_guest_channelreset(void) { reset_sound_associations(); }

enum PoseCommand { POSE_READ, POSE_AIM, POSE_ENABLE, POSE_MODEL, POSE_SKIP, POSE_NEXT };

static void battle_pose_commands(uint32_t f,enum PoseCommand phase) {
    for (;;) {
        if (phase==POSE_READ) {
            g_edx=g_eax-FC_POSE_FIRST_COMMAND;
            g_ecx=combat_byte(g_edi+PC_MESSAGE_ARGUMENT);
            player_sub(g_edx,FC_POSE_MODEL_COMMAND-FC_POSE_FIRST_COMMAND);
            enum FcPoseCommand command=fc_pose_command(g_eax);
            if (command!=FC_POSE_SKIP) FC_SWITCH(0x41c904+4*g_edx);
            static const enum PoseCommand choices[]={
                [FC_POSE_AIM]=POSE_AIM, [FC_POSE_ENABLE]=POSE_ENABLE,
                [FC_POSE_MODEL]=POSE_MODEL, [FC_POSE_SKIP]=POSE_SKIP
            };
            phase=choices[command];
        }
        if (phase==POSE_AIM) {
            fc_frame_cmp8(g_eax,FC_POSE_FIELD_BASE);
            g_eax=fc_frame_low8(g_eax,fc_pose_field(g_eax));
            MEM32(f-4)=g_ebp;
            MEM32(f-8)=g_esi;
            combat_store8(g_esi+PC_COMPONENT_FIELD,g_eax);
            combat_store16(g_esi+PC_COMPONENT_VALUE,g_ecx);
            combat_call(0x41c87a,FC_ENTRY(fc_guest_remove_pair),f-12,2);
        } else if (phase==POSE_ENABLE) {
            g_eax=fc_frame_low8(g_eax,combat_byte(g_esi+PC_COMPONENT_FLAGS));
            MEM32(f-4)=g_ebp;
            MEM32(f-8)=g_esi;
            /* The disable mask and model limit both use the live slot count. */
            uint8_t flags=fc_pose_enable(g_eax,g_ecx,g_ebx);
            if (g_ecx) fc_frame_test8(g_eax,UINT8_MAX^FC_POSE_INHIBITED);
            else fc_frame_test8(flags,flags);
            g_eax=fc_frame_low8(g_eax,flags);
            combat_store8(g_esi+PC_COMPONENT_FLAGS,g_eax);
            combat_call(g_ecx?0x41c898:0x41c8ac,FC_ENTRY(fc_guest_remove_pair),f-12,2);
        } else if (phase==POSE_MODEL) {
            uint32_t type=combat_byte(g_esi+PC_ACTOR_CLASS);
            fc_frame_cmp8(type,FC_COMPONENT_MODEL_CLASS);
            if (type==FC_COMPONENT_MODEL_CLASS) {
                player_test(g_ecx);
                if ((int32_t)g_ecx>=0) player_sub(g_ecx,g_ebx);
            }
            if (fc_pose_model_slot(type,g_ecx,g_ebx)) {
                g_eax=combat_word(g_esi+PC_ACTOR_FLAGS);
                g_ecx=combat_word(pc_component_model(g_esi,g_ecx));
                g_edx=g_esi+PC_ACTOR_MODEL;
                COMBAT_INVOKE(f,0x41c8d4,FC_ENTRY(fc_guest_framebegin),g_edx,g_ecx,g_eax);
            }
            COMBAT_INVOKE(f,0x41c8de,FC_ENTRY(fc_guest_remove_pair),g_esi,g_ebp);
        } else if (phase==POSE_SKIP) {
            /* Compaction leaves the next command in the current slot.
               Only a retained message advances the cursor. */
            ++g_ebp;
            g_edi+=PC_MESSAGE_BYTES;
        }
        player_sub(g_ebp,g_ebx);
        if ((int32_t)g_ebp>=(int32_t)g_ebx) break;
        g_eax=combat_byte(g_edi);
        player_test(g_eax);
        if (!g_eax) break;
        phase=POSE_READ;
    }
    fc_frame_return(f+16);
}

void fc_guest_posecommands(void) {
    uint32_t sp=g_esp;
    fc_frame_save(sp);
    g_esi=MEM32(sp+4);
    g_ebp=0;
    g_ecx=g_esi+PC_ACTOR_INBOX;
    g_eax=combat_byte(g_ecx);
    player_test(g_eax);
    if (!g_eax) { fc_frame_return(sp); return; }
    g_edi=g_ecx;
    g_ebx=FC_INBOX_SIZE;
    battle_pose_commands(sp-16,POSE_READ);
}
void fc_guest_resume_posecommands_0(void) { battle_pose_commands(g_esp,POSE_READ); }
void fc_guest_resume_posecommands_1(void) { battle_pose_commands(g_esp,POSE_AIM); }
void fc_guest_resume_posecommands_2(void) { battle_pose_commands(g_esp,POSE_ENABLE); }
void fc_guest_resume_posecommands_3(void) { battle_pose_commands(g_esp,POSE_MODEL); }
void fc_guest_resume_posecommands_4(void) { battle_pose_commands(g_esp,POSE_SKIP); }
void fc_guest_resume_posecommands_5(void) { battle_pose_commands(g_esp,POSE_NEXT); }

enum CadenceCommand { RATE_READ, RATE_MODE, RATE_ENABLE, RATE_SELECT, RATE_SKIP, RATE_NEXT };

static void battle_cadence_commands(uint32_t f,enum CadenceCommand phase) {
    for (;;) {
        if (phase==RATE_READ) {
            g_edi=g_eax-FC_CADENCE_FIRST_COMMAND;
            g_ecx=combat_byte(g_ebp+PC_MESSAGE_ARGUMENT);
            FcCadenceInstruction instruction=fc_cadence_command(g_eax);
            if (!instruction.classified) phase=RATE_SKIP;
            else {
                static const enum CadenceCommand choices[]={RATE_ENABLE,RATE_MODE,RATE_SELECT,RATE_SKIP};
                player_test(0);
                FC_CLASSIFIER(0x44e8f4+g_edi);
                g_edx=instruction.command;
                FC_SWITCH(0x44e8e4+4*g_edx);
                phase=choices[g_edx];
            }
        }
        if (phase==RATE_MODE) {
            g_edx=MEM32(f+0x18);
            fc_frame_cmp8(g_eax,FC_CADENCE_FIRST_COMMAND);
            g_eax=fc_frame_low8(g_eax,g_eax-FC_CADENCE_FIRST_COMMAND);
            MEM32(f-4)=g_ebx;
            MEM32(f-8)=g_edx;
            combat_store8(g_esi+PC_CADENCE_FIELD,g_eax);
            combat_store16(g_esi+PC_CADENCE_VALUE,g_ecx);
            combat_call(0x44e85e,FC_ENTRY(fc_guest_remove_pair),f-12,2);
        } else if (phase==RATE_ENABLE) {
            g_edx=MEM32(f+0x18);
            if (g_ecx) {
                uint32_t flags=combat_half(g_esi+PC_CADENCE_FLAGS);
                uint32_t clear=UINT16_MAX^FC_CADENCE_DISABLED;
                fc_frame_test16(flags,clear);
                combat_store16(g_esi+PC_CADENCE_FLAGS,flags&clear);
                COMBAT_INVOKE(f,0x44e88c,FC_ENTRY(fc_guest_remove_pair),g_edx,g_ebx);
            } else {
                uint32_t flags=combat_byte(g_esi+PC_CADENCE_FLAGS_HIGH)|(FC_CADENCE_DISABLED>>8);
                fc_frame_test8(flags,flags);
                combat_store8(g_esi+PC_CADENCE_FLAGS_HIGH,flags);
                COMBAT_INVOKE(f,0x44e876,FC_ENTRY(fc_guest_remove_pair),g_edx,g_ebx);
            }
        } else if (phase==RATE_SELECT) {
            COMBAT_INVOKE(f,0x44e897,FC_ENTRY(fc_guest_cadenceindex),g_ecx);
            player_test(g_eax);
            if ((int32_t)g_eax>=0) {
                /* Keep the last shift's flags when scaling by the 48-byte stride. */
                g_eax=PC_CADENCE_CONFIGS+battle_shift_left(3*g_eax,4);
                combat_store(g_esi+PC_CADENCE_CONFIG,g_eax);
                g_ecx=fc_frame_low16(g_ecx,combat_half(g_eax+PC_FIRE_CHARGES));
                combat_store16(g_esi+PC_CADENCE_CHARGES,g_ecx);
            }
            g_edx=MEM32(f+0x18);
            COMBAT_INVOKE(f,0x44e8bf,FC_ENTRY(fc_guest_remove_pair),g_edx,g_ebx);
        } else if (phase==RATE_SKIP) {
            ++g_ebx;
            g_ebp+=PC_MESSAGE_BYTES;
        }
        player_sub(g_ebx,FC_INBOX_SIZE);
        if ((int32_t)g_ebx>=FC_INBOX_SIZE) break;
        g_eax=combat_byte(g_ebp);
        player_test(g_eax);
        if (!g_eax) break;
        phase=RATE_READ;
    }
    fc_frame_return(f+16);
}

void fc_guest_cadencecommands(void) {
    uint32_t sp=g_esp;
    g_ecx=MEM32(sp+8)+PC_ACTOR_INBOX;
    fc_frame_save(sp);
    g_ebx=0;
    g_eax=combat_byte(g_ecx);
    player_test(g_eax);
    if (!g_eax) { fc_frame_return(sp); return; }
    g_esi=MEM32(sp+4);
    g_ebp=g_ecx;
    battle_cadence_commands(sp-16,RATE_READ);
}
void fc_guest_resume_cadencecommands_0(void) { battle_cadence_commands(g_esp,RATE_READ); }
void fc_guest_resume_cadencecommands_1(void) { battle_cadence_commands(g_esp,RATE_MODE); }
void fc_guest_resume_cadencecommands_2(void) { battle_cadence_commands(g_esp,RATE_ENABLE); }
void fc_guest_resume_cadencecommands_3(void) { battle_cadence_commands(g_esp,RATE_SELECT); }
void fc_guest_resume_cadencecommands_4(void) { battle_cadence_commands(g_esp,RATE_SKIP); }
void fc_guest_resume_cadencecommands_5(void) { battle_cadence_commands(g_esp,RATE_NEXT); }

void fc_guest_cadenceindex(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=combat_word(PC_CADENCE_CONFIG_COUNT);
    MEM32(sp-8)=g_edi;
    g_eax=0;
    if ((int32_t)g_esi>0) {
        g_edi=MEM32(sp+4);
        g_ecx=PC_CADENCE_CONFIGS;
        for (;g_eax<g_esi;++g_eax,g_ecx+=PC_FIRE_CONFIG_BYTES) {
            g_edx=combat_byte(g_ecx+PC_FIRE_KEY);
            if (g_edx==g_edi) {
                player_sub(g_edx,g_edi);
                break;
            }
        }
    }
    if ((int32_t)g_eax>=(int32_t)g_esi) player_test(g_eax=UINT32_MAX);
    g_edi=MEM32(sp-8);
    fc_frame_return_esi(sp);
}

void fc_guest_cadenceangle(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    g_eax=MEM32(sp+4);
    /* Negative angles take the test flags but skip the angle lookup.
     * A half turn or wider also produces the unrestricted cutoff. */
    player_sub(g_eax,FC_CADENCE_HALF_TURN);
    if ((int32_t)g_eax<FC_CADENCE_HALF_TURN) player_test(g_eax);
    if (g_eax<FC_CADENCE_HALF_TURN) {
        g_ecx=sp+4;
        g_edx=sp-4;
        COMBAT_INVOKE(sp-4,0x44eafb,FC_ENTRY(fc_guest_sincos),g_eax,g_edx,g_ecx);
        g_eax=MEM32(sp+4);
    } else g_eax=0xffff0000u;
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

static uint32_t battle_half_angle(uint32_t p) {
    uint32_t value=combat_i16(p);
    g_edx=fc_asr32(value,31);
    return battle_shift_right(value-g_edx,1);
}

void fc_guest_cadenceinit(void) {
    uint32_t sp=g_esp,f=sp-12;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_edi;
    g_edi=MEM32(sp+4);
    g_ebx=0;
    g_eax=fc_frame_low16(g_eax,combat_half(g_edi+PC_AIM_KEY));
    fc_frame_cmp16(g_eax,0);
    if ((int16_t)g_eax<0) {
        g_eax=MEM32(sp+8);
        combat_store(g_eax+PC_CADENCE_CONFIG,0);
    } else {
        g_ecx=(uint32_t)(int16_t)g_eax;
        MEM32(f)=g_esi;
        COMBAT_INVOKE(f,0x44ea1e,FC_ENTRY(fc_guest_cadenceindex),g_ecx);
        g_esi=MEM32(sp+8);
        /* Initialization uses the index verbatim. Unlike command 38, a
         * failed nonnegative lookup still addresses the preceding record. */
        combat_store(g_esi+PC_CADENCE_CONFIG,pc_fire_config(g_eax));
        combat_store16(g_esi+PC_CADENCE_FLAGS,combat_half(g_edi+PC_AIM_FLAGS));
        g_ecx=fc_frame_low8(g_ecx,combat_byte(g_edi+PC_AIM_FIELD));
        combat_store8(g_esi+PC_CADENCE_FIELD,g_ecx);
        combat_store16(g_esi+PC_CADENCE_VALUE,combat_half(g_edi+PC_AIM_VALUE));
        combat_store8(g_esi+PC_CADENCE_SCAN_MODE,combat_byte(g_edi+PC_AIM_SCAN_MODE));
        g_eax=battle_half_angle(g_edi+PC_AIM_ACQUIRE_ARC);
        COMBAT_INVOKE(f,0x44ea5e,FC_ENTRY(fc_guest_cadenceangle),g_eax);
        combat_store(g_esi+PC_CADENCE_ACQUIRE,g_eax);
        g_eax=battle_half_angle(g_edi+PC_AIM_RETAIN_ARC);
        COMBAT_INVOKE(f,0x44ea73,FC_ENTRY(fc_guest_cadenceangle),g_eax);
        combat_store(g_esi+PC_CADENCE_RETAIN,g_eax);
        combat_store16(g_esi+PC_CADENCE_RANGE,combat_half(g_edi+PC_AIM_RANGE));
        int16_t scale=(int16_t)combat_half(g_edi+PC_AIM_PERIOD);
        g_ecx=(uint32_t)scale<<12;
        FcCadenceTime time=fc_cadence_time(scale);
        combat_store16(g_esi+PC_CADENCE_COUNTDOWN,0);
        player_add(time.whole-time.negative,time.negative);
        g_edx=time.whole;
        g_eax=combat_word(g_esi+PC_CADENCE_CONFIG);
        combat_store16(g_esi+PC_CADENCE_PERIOD,g_edx);
        g_ecx=fc_frame_low16(g_ecx,combat_half(g_eax+PC_FIRE_CHARGES));
        combat_store(g_esi+PC_CADENCE_TARGET,0);
        combat_store16(g_esi+PC_CADENCE_CHARGES,g_ecx);
        combat_store(g_esi+PC_CADENCE_TARGET_ID,0);
        combat_store8(g_esi+PC_CADENCE_PENDING,0);
        combat_store8(g_esi+PC_CADENCE_SOCKET,0);
        g_edx=fc_frame_low16(g_edx,combat_half(g_eax+PC_FIRE_SHOT_TICKS));
        combat_store16(g_esi+PC_CADENCE_TICKS,g_edx);
        g_eax=fc_frame_low16(g_eax,combat_half(g_eax+PC_FIRE_BURST_SIZE));
        combat_store16(g_esi+PC_CADENCE_SHOTS,g_eax);
        g_esi=MEM32(f);
    }
    g_edi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* Read back the wrapped halfword before deciding whether the clock
 * has expired. Only an explicit lookup publishes that value into AX. */
static int battle_age_search(uint32_t elapsed,int requested) {
    combat_store16(g_esi+PC_CADENCE_COUNTDOWN,combat_half(g_esi+PC_CADENCE_COUNTDOWN)-elapsed);
    uint32_t remaining=combat_half(g_esi+PC_CADENCE_COUNTDOWN);
    if (requested) g_eax=fc_frame_low16(g_eax,remaining);
    enum FcCadenceScan scan=fc_cadence_scan((int16_t)remaining,requested);
    if (scan==FC_CADENCE_CLAMP) combat_store16(g_esi+PC_CADENCE_COUNTDOWN,0);
    return scan==FC_CADENCE_SEARCH;
}

static void battle_target_notify(uint32_t f) {
    g_eax=combat_word(g_ebp+PC_CADENCE_SCRIPT);
    player_test(g_eax);
    if (!g_eax) return;
    uint32_t op=combat_byte(g_eax);
    fc_frame_cmp8(op,0);
    if (!op) return;
    uint32_t flags=combat_word(g_ebp+PC_ACTOR_FLAGS);
    fc_frame_test32(flags,FC_CADENCE_SCRIPT_BLOCK);
    if (flags&FC_CADENCE_SCRIPT_BLOCK) return;
    g_ecx=combat_half(g_edi+PC_ACTOR_NUMBER)&FC_CADENCE_SCRIPT_NUMBER;
    uint32_t health=combat_half(g_ebp+PC_ACTOR_HEALTH);
    fc_frame_cmp16(health,0);
    g_edx=(int16_t)health<0;
    COMBAT_INVOKE(f,0x44e9e2,FC_ENTRY(fc_guest_mission_expression),g_eax,g_edx,g_ecx,g_ebp);
}

static int battle_target_lookup(uint32_t f) {
    if (!battle_age_search(MEM16(f+20),1)) return 0;
    uint32_t period=combat_half(g_esi+PC_CADENCE_PERIOD);
    int priority=(combat_byte(g_esi+PC_CADENCE_FLAGS)&FC_CADENCE_PRIORITY)!=0;
    uint32_t policy=fc_frame_low8(g_edx,priority);
    uint32_t extent=combat_word(g_esi+PC_CADENCE_ACQUIRE);
    combat_store16(g_esi+PC_CADENCE_COUNTDOWN,period);
    uint32_t range=combat_i16(g_esi+PC_CADENCE_RANGE)<<4;
    g_ebp=MEM32(f+24);
    MEM32(f-4)=policy;
    MEM32(f-8)=extent;
    g_eax=combat_i16(g_esi+PC_CADENCE_VALUE);
    MEM32(f-12)=range;
    g_edx=combat_byte(g_esi+PC_CADENCE_SCAN_MODE);
    player_test(0);
    g_ecx=combat_byte(g_esi+PC_CADENCE_FIELD);
    MEM32(f-16)=g_edx;
    MEM32(f-20)=g_eax;
    MEM32(f-24)=g_ecx;
    MEM32(f-28)=g_ebp;
    combat_call(0x44e97d,FC_ENTRY(fc_guest_selectactor),f-32,7);
    g_edi=g_eax;
    return g_edi!=0;
}

void fc_guest_cadencetarget(void) {
    uint32_t sp=g_esp,f=sp-12;
    MEM32(sp-4)=g_ebp;
    MEM32(sp-8)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(f)=g_edi;
    int found=battle_target_lookup(f);
    uint8_t high=combat_byte(g_esi+PC_CADENCE_FLAGS_HIGH);
    enum FcCadenceRetention retention=fc_cadence_retention(found,high);
    if (!found) {
        if (retention==FC_CADENCE_CLEAR) combat_store(g_esi+PC_CADENCE_TARGET,0);
        battle_false();
    } else {
        int same=0;
        if (retention==FC_CADENCE_VERIFY && g_edi==combat_word(g_esi+PC_CADENCE_TARGET)) {
            g_edx=combat_word(g_edi+PC_ACTOR_ID);
            g_eax=combat_word(g_esi+PC_CADENCE_TARGET_ID);
            player_sub(g_edx,g_eax);
            same=fc_cadence_same_generation(g_edx,g_eax);
        }
        if (!same) {
            /* A script can change the generation before publication. */
            battle_target_notify(f);
            combat_store(g_esi+PC_CADENCE_TARGET,g_edi);
            g_eax=combat_word(g_edi+PC_ACTOR_ID);
            combat_store(g_esi+PC_CADENCE_TARGET_ID,g_eax);
        }
        g_eax=fc_frame_low8(g_eax,1);
    }
    g_edi=MEM32(f);
    g_esi=MEM32(sp-8);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

/* The RNG preserves EDI and EBP. Each call site uses a different one
 * for the span and leaves a different value when the draw completes. */
static uint32_t battle_cadence_draw(void *context,enum FcCadenceAction action,uint32_t span) {
    uint32_t f=*(const uint32_t *)context;
    player_sub(0,g_eax);
    if (action==FC_CADENCE_SHOT) {
        g_edi=span;
        combat_call(0x44e6a5,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    } else {
        g_ebp=span;
        combat_call(0x44e6da,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    }
    return g_eax;
}

/* An empty burst pays the rest interval and reloads the shot count.
   Even a zero shot interval must wait for another eligible call. */
static void battle_cadence_advance(uint32_t f,uint32_t elapsed) {
    g_ecx=fc_frame_low16(g_ecx,combat_half(g_esi+PC_CADENCE_SHOTS));
    g_eax=fc_frame_low16(g_eax,elapsed);
    combat_store16(g_esi+PC_CADENCE_TICKS,combat_half(g_esi+PC_CADENCE_TICKS)+elapsed);

    int16_t shots=(int16_t)g_ecx;
    int16_t ticks,trigger;
    if (shots>0) {
        g_eax=fc_frame_low16(g_eax,combat_half(g_esi+PC_CADENCE_TICKS));
        ticks=(int16_t)g_eax;
        trigger=(int16_t)combat_half(g_edi+PC_FIRE_SHOT_TICKS);
    } else {
        g_ecx=fc_frame_low16(g_ecx,combat_half(g_esi+PC_CADENCE_TICKS));
        g_eax=fc_frame_low16(g_eax,combat_half(g_edi+PC_FIRE_REST_TICKS));
        ticks=(int16_t)g_ecx;
        trigger=(int16_t)g_eax;
    }
    FcCadenceStep step=fc_cadence_step(shots,ticks,trigger,(uint16_t)g_edx);
    if (step.action==FC_CADENCE_WAIT) return;
    if (step.action==FC_CADENCE_SHOT) {
        if (step.alternate) {
            uint32_t previous=combat_byte(g_esi+PC_CADENCE_SOCKET);
            g_edx=fc_frame_low8(g_edx,fc_cadence_next_socket(previous));
            combat_store8(g_esi+PC_CADENCE_SOCKET,g_edx);
        }
        g_ecx=fc_frame_low16(g_ecx,step.remaining);
        combat_store16(g_esi+PC_CADENCE_SHOTS,g_ecx);
        /* The shot cost is fetched again after the two potential writes. */
        g_eax=combat_i16(g_edi+PC_FIRE_SHOT_TICKS);
    } else {
        g_eax=(uint32_t)(int16_t)g_eax;
    }
    FcCadenceDelay delay=fc_cadence_delay(step.action,(int16_t)g_eax,battle_cadence_draw,&f);
    if (delay.randomized) {
        if (step.action==FC_CADENCE_SHOT) g_edi=delay.half;
        else g_ebp=0;
        g_eax=g_edx=delay.ticks;
    }
    combat_store16(g_esi+PC_CADENCE_TICKS,combat_half(g_esi+PC_CADENCE_TICKS)-delay.ticks);
    if (step.action==FC_CADENCE_SHOT) {
        combat_store8(g_esi+PC_CADENCE_PENDING,1);
        return;
    }
    uint32_t residual=combat_half(g_esi+PC_CADENCE_TICKS);
    g_eax=fc_frame_low16(g_eax,combat_half(g_edi+PC_FIRE_SHOT_TICKS));
    if (fc_cadence_clip_remainder((int16_t)residual,(int16_t)g_eax))
        combat_store16(g_esi+PC_CADENCE_TICKS,g_eax);
    g_ecx=fc_frame_low16(g_ecx,combat_half(g_edi+PC_FIRE_BURST_SIZE));
    combat_store16(g_esi+PC_CADENCE_SHOTS,g_ecx);
}

static int battle_cadence_ready(uint32_t f) {
    g_esi=MEM32(f+0x14);
    g_ebp=0;
    if (!combat_word(g_esi+PC_CADENCE_CONFIG)) return 0;
    /* Process the optional actor's commands before the owner's. Either
     * inbox can change the configuration used by this same update. */
    g_eax=MEM32(f+0x20);
    if (g_eax) {
        g_ecx=fc_frame_low8(g_ecx,combat_byte(g_eax+PC_ACTOR_INBOX));
        if ((uint8_t)g_ecx) {
            fc_frame_test8(g_ecx,g_ecx);
            COMBAT_INVOKE(f,0x44e619,FC_ENTRY(fc_guest_cadencecommands),g_esi,g_eax);
        }
    }
    g_ebx=MEM32(f+0x1c);
    g_eax=fc_frame_low8(g_eax,combat_byte(g_ebx+PC_ACTOR_INBOX));
    if ((uint8_t)g_eax) {
        fc_frame_test8(g_eax,g_eax);
        COMBAT_INVOKE(f,0x44e62e,FC_ENTRY(fc_guest_cadencecommands),g_esi,g_ebx);
    }
    g_edi=combat_word(g_esi+PC_CADENCE_CONFIG);
    g_eax=fc_frame_low8(g_eax,combat_byte(g_edi+PC_FIRE_ACTION));
    if (!(uint8_t)g_eax) return 0;
    g_edx=fc_frame_low16(g_edx,combat_half(g_esi+PC_CADENCE_FLAGS));
    if ((g_edx&FC_CADENCE_DISABLED) || !combat_half(g_esi+PC_CADENCE_CHARGES)) return 0;
    g_eax=fc_frame_low8(g_eax,combat_byte(g_esi+PC_CADENCE_PENDING));
    if ((uint8_t)g_eax) return 1;
    /* A pending shot freezes this clock until dispatch accepts or
     * cancels it. Only a tick without a shot ages an idle refresh. */
    battle_cadence_advance(f,MEM16(f+0x18));
    g_eax=fc_frame_low8(g_eax,combat_byte(g_esi+PC_CADENCE_PENDING));
    if ((uint8_t)g_eax) return 1;
    if (combat_byte(g_esi+PC_CADENCE_FLAGS_HIGH)&(FC_CADENCE_REFRESH>>8)) {
        g_edx=fc_frame_low16(g_edx,MEM16(f+0x18));
        battle_age_search(g_edx,0);
    }
    return 0;
}

static void battle_validate_target(uint32_t f) {
    g_edi=combat_word(g_esi+PC_CADENCE_TARGET);
    if (g_edi) {
        g_eax=combat_word(g_edi+PC_ACTOR_ID);
        g_ecx=combat_word(g_esi+PC_CADENCE_TARGET_ID);
        if (!fc_cadence_same_generation(g_eax,g_ecx)) combat_store(g_esi+PC_CADENCE_TARGET,0);
    }
    g_eax=combat_word(g_esi+PC_CADENCE_TARGET);
    if (g_eax) {
        g_edx=combat_i16(g_esi+PC_CADENCE_RANGE);
        g_ecx=combat_word(g_esi+PC_CADENCE_RETAIN);
        g_edx=battle_shift_left(g_edx,4);
        COMBAT_INVOKE(f,0x44e76d,FC_ENTRY(fc_guest_lock_range),g_ebx,g_eax,g_edx,g_ecx);
        if ((int32_t)g_eax<0) combat_store(g_esi+PC_CADENCE_TARGET,0);
    }
    /* A loss event requires an actual transition from present to absent. */
    if (!g_edi || combat_word(g_esi+PC_CADENCE_TARGET) ||
        !(combat_byte(g_esi+PC_CADENCE_FLAGS_HIGH)&(FC_CADENCE_NOTIFY_LOSS>>8))) return;
    g_eax=combat_word(g_ebx+PC_CADENCE_SCRIPT);
    if (!g_eax || !combat_byte(g_eax) ||
        (combat_word(g_ebx+PC_ACTOR_FLAGS)&FC_CADENCE_SCRIPT_BLOCK)) return;
    uint32_t health=combat_half(g_ebx+PC_ACTOR_HEALTH);
    fc_frame_cmp16(health,0);
    g_ecx=(int16_t)health<0;
    COMBAT_INVOKE(f,0x44e7b0,FC_ENTRY(fc_guest_mission_expression),g_eax,g_ecx,0,g_ebx);
}

static int battle_cadence_check(void *context,enum FcCadenceQuery query) {
    uint32_t f=*(const uint32_t *)context;
    switch (query) {
    case FC_CADENCE_VALIDATE:
        battle_validate_target(f);
        g_eax=combat_word(g_esi+PC_CADENCE_TARGET);
        g_edi=FC_CADENCE_REFRESH;
        player_sub(g_eax,0);
        return g_eax!=0;
    case FC_CADENCE_MUST_REFRESH: {
        uint32_t flags=combat_half(g_esi+PC_CADENCE_FLAGS);
        fc_frame_test16(flags,g_edi);
        return (flags&g_edi)!=0;
    }
    case FC_CADENCE_LOOKUP:
        g_edx=MEM32(f+0x18);
        COMBAT_INVOKE(f,0x44e7d1,FC_ENTRY(fc_guest_cadencetarget),g_esi,g_edx,g_ebx);
        fc_frame_test8(g_eax,g_eax);
        return (uint8_t)g_eax!=0;
    case FC_CADENCE_MAY_RETAIN:
        return (combat_half(g_esi+PC_CADENCE_FLAGS)&g_edi)!=0;
    case FC_CADENCE_HAS_TARGET: {
        uint32_t cached=combat_word(g_esi+PC_CADENCE_TARGET);
        player_sub(cached,0);
        return cached!=0;
    }
    }
    return 0;
}

static int battle_cadence_allowed(uint32_t f) {
    g_eax=fc_frame_low8(g_eax,combat_byte(g_esi+PC_CADENCE_FIELD));
    fc_frame_test8(g_eax,g_eax);
    return fc_cadence_aim((uint8_t)g_eax,battle_cadence_check,&f);
}

void fc_guest_cadenceupdate(void) {
    uint32_t sp=g_esp,f=sp-16;
    g_eax=combat_word(PC_CADENCE_CAPACITY);
    g_edx=combat_word(PC_ACTIVE_COUNT);
    fc_frame_save(sp);
    FcCadenceRoom room=fc_cadence_room(g_eax,g_edx);
    g_eax=room.available;
    if (room.allowed && battle_cadence_ready(f) && battle_cadence_allowed(f)) {
        g_eax=MEM32(sp+20);
        g_ecx=MEM32(sp+16);
        COMBAT_INVOKE(f,0x44e7f4,FC_ENTRY(fc_guest_actordispatch),g_esi,g_ebx,g_ecx,g_eax);
    } else battle_false();
    fc_frame_return(sp);
}

#include "gameplay/physics/rewrite_contact_layout.h"

static int battle_region_axis(unsigned center,unsigned bound,unsigned position) {
    int16_t origin=(int16_t)combat_half(g_esi+center);
    g_ebx=combat_word(g_edi+position);
    /* Sample the radius once on X and carry it through Z and Y. */
    if (position==PC_ACTOR_X) g_edx=combat_word(g_edi+PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS);
    int16_t half=(int16_t)combat_half(g_esi+bound);
    FcRegionAxis axis=fc_region_contact_axis(g_ebx,origin,half,g_edx);
    g_eax=axis.extent;
    g_ecx=axis.gap;
    return axis.inside;
}

static int battle_region_overlap(void) {
    if (!battle_region_axis(PC_REGION_X,PC_REGION_HALF_X,PC_ACTOR_X) ||
        !battle_region_axis(PC_REGION_Z,PC_REGION_HALF_Z,PC_ACTOR_Z) ||
        !battle_region_axis(PC_REGION_Y,PC_REGION_HALF_Y,PC_ACTOR_Y)) return 0;
    g_eax=fc_frame_low8(g_eax,combat_byte(g_edi+PC_ACTOR_CLASS));
    g_ebx=fc_frame_low8(g_ebx,FC_CLASS_PLAYER);
    if ((uint8_t)g_eax==FC_CLASS_PLAYER && (combat_byte(g_esi+PC_REGION_FLAGS)&FC_REGION_CHECK_PLAYER)) {
        g_ecx=combat_word(g_edi+PC_ACTOR_PLAYER);
        g_eax=combat_word(g_ecx+PC_REGION_PLAYER_BLOCK);
        if (g_eax) return 0;
    }
    return 1;
}

void fc_guest_regioncontact(void) {
    uint32_t sp=g_esp,f=sp-12;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(f)=g_edi;
    g_edi=MEM32(sp+8);
    if (battle_region_overlap()) {
        g_eax=combat_word(g_esi+PC_REGION_SCRIPT);
        if (g_eax) {
            g_edx=fc_frame_low16(g_edx,combat_half(g_edi+PC_ACTOR_NUMBER));
            fc_frame_test32(g_edx,FC_REGION_SCRIPT_MASK);
            g_edx&=FC_REGION_SCRIPT_MASK;
            COMBAT_INVOKE(f,0x420204,FC_ENTRY(fc_guest_mission_expression),g_eax,0,g_edx,0);
        }
        /* The script can change the actor class and flags. Retirement
           can change the region again before its repeat bit is checked. */
        if (combat_byte(g_edi+PC_ACTOR_CLASS)!=FC_CLASS_PLAYER &&
            (combat_byte(g_esi+PC_REGION_FLAGS)&FC_REGION_RETIRE_ACTOR)) {
            g_edx=combat_word(g_edi+PC_ACTOR_FLAGS)|FC_COMMAND_RETIRING;
            MEM32(f-4)=g_edi;
            player_test(g_edx);
            combat_store(g_edi+PC_ACTOR_FLAGS,g_edx);
            combat_call(0x420223,FC_ENTRY(fc_guest_retireactor),f-8,1);
        }
        FcRegionContact result=fc_region_after_contact(combat_byte(g_esi+PC_REGION_FLAGS));
        fc_frame_test8(result.test,1);
        g_eax=fc_frame_low8(g_eax,result.remove);
    } else battle_false();
    g_edi=MEM32(f);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

enum RegionPhase {
    REGION_HEAD,REGION_NEXT,REGION_FILTER,REGION_CANDIDATE,REGION_PLAYER,REGION_TEST
};

/* Resume points share the PC stack. The player index also carries the
   active-list count when a numbered filter is being scanned. */
enum {
    REGION_INDEX=16, REGION_BEST=20, REGION_PREVIOUS=24, REGION_CURSOR=28,
    REGION_REMAINING=32, REGION_SAVED_FILTER=36, REGION_BEST_DISTANCE=40,
    REGION_CACHED=44, REGION_ELAPSED=52
};

static void battle_region_candidate(uint32_t f) {
    g_ecx=MEM32(f+REGION_CURSOR);
    g_ebx=combat_word(g_ecx);
    if (!fc_active_identity(combat_word(g_ebx+PC_ACTOR_ID))) return;
    if (!fc_region_matches(combat_half(g_ebx+PC_ACTOR_NUMBER),(int16_t)g_edx)) return;
    if (!fc_region_candidate(combat_byte(g_ebx+PC_ACTOR_CLASS))) return;
    uint32_t center_x=fc_region_center((int16_t)combat_half(g_edi+PC_REGION_X));
    uint32_t dx=combat_word(g_ebx+PC_ACTOR_X)-center_x;
    uint32_t center_z=fc_region_center((int16_t)combat_half(g_edi+PC_REGION_Z));
    uint32_t dz=combat_word(g_ebx+PC_ACTOR_Z)-center_z;
    FcRegionDistance candidate=fc_region_distance(dx,dz);
    g_edx=candidate.sign;
    /* The first candidate initializes the distance. A tie keeps it. */
    if (!MEM32(f+REGION_BEST) || fc_region_nearer(candidate,MEM32(f+REGION_BEST_DISTANCE))) {
        MEM32(f+REGION_BEST)=g_ebx;
        MEM32(f+REGION_BEST_DISTANCE)=candidate.distance;
    }
    g_esi=MEM32(f+REGION_BEST);
    g_ebp=MEM32(f+REGION_PREVIOUS);
}

/* Both a retained actor and a newly selected one consume this update.
   Use the stored delay and the live actor link on each path. */
static enum RegionPhase battle_region_countdown(void) {
    uint16_t delay=combat_half(g_edi+PC_REGION_DELAY);
    combat_store16(g_edi+PC_REGION_DELAY,fc_region_countdown(delay,g_ecx));
    g_eax=combat_word(g_edi+PC_REGION_ACTOR);
    return REGION_TEST;
}

static enum RegionPhase battle_region_finish_scan(uint32_t f) {
    player_sub(g_ecx,g_esi);
    if (g_ecx!=g_esi) {
        player_test(g_esi);
        combat_store(g_edi+PC_REGION_ACTOR,g_esi);
        if (g_esi) {
            g_eax=combat_word(g_esi+PC_ACTOR_ID);
            combat_store(g_edi+PC_REGION_ACTOR_ID,g_eax);
        }
    }
    /* Every completed scan draws once, even when the list is empty.
       A winner adds a second interval. Keep the two 16-bit stores and
       the subsequent countdown separate across wraparound. */
    combat_call(0x420078,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    g_eax=fc_region_scan_interval(g_eax);
    combat_store16(g_edi+PC_REGION_DELAY,combat_half(g_edi+PC_REGION_DELAY)+g_eax);
    g_eax=combat_half(g_edi+PC_REGION_DELAY);
    if (!g_esi) return REGION_NEXT;
    g_ecx=fc_frame_low16(g_ecx,MEM16(f+REGION_ELAPSED));
    combat_store16(g_edi+PC_REGION_DELAY,g_eax+FC_REGION_RETRY_TICKS);
    return battle_region_countdown();
}

static enum RegionPhase battle_region_scan(uint32_t f,enum RegionPhase phase) {
    if (phase==REGION_HEAD) {
        g_esi=MEM32(f+REGION_ELAPSED);
        g_eax=combat_half(g_edi+PC_REGION_DELAY);
        if (!fc_region_scan_due(g_eax,g_esi)) {
            g_ecx=fc_frame_low16(g_ecx,MEM16(f+REGION_ELAPSED));
            g_ebx=MEM32(f+REGION_INDEX);
            return battle_region_countdown();
        }
        g_eax=combat_word(PC_ACTIVE_COUNT);
        MEM32(f+REGION_BEST)=g_esi=0;
        MEM32(f+REGION_INDEX)=g_ebx=0;
        if ((int32_t)g_eax<=0) return battle_region_finish_scan(f);
        MEM32(f+REGION_CURSOR)=PC_ACTIVE_SLOTS;
        MEM32(f+REGION_REMAINING)=g_eax;
        MEM32(f+REGION_INDEX)=g_eax;
        phase=REGION_CANDIDATE;
    }
    for (;;) {
        /* The first candidate and its resume use the live filter in DX. */
        if (phase==REGION_FILTER) g_edx=MEM32(f+REGION_SAVED_FILTER);
        battle_region_candidate(f);
        g_ecx=MEM32(f+REGION_CURSOR)+4;
        g_eax=MEM32(f+REGION_REMAINING)-1;
        MEM32(f+REGION_CURSOR)=g_ecx;
        MEM32(f+REGION_REMAINING)=g_eax;
        if (!g_eax) break;
        phase=REGION_FILTER;
    }
    g_ebx=MEM32(f+REGION_INDEX);
    g_ecx=MEM32(f+REGION_CACHED);
    return battle_region_finish_scan(f);
}

static enum RegionPhase battle_region_prepare(uint32_t f) {
    if (combat_byte(g_edi+PC_REGION_FLAGS)&FC_REGION_DISABLED) return REGION_NEXT;
    g_edx=fc_frame_low16(g_edx,combat_half(g_edi+PC_REGION_FILTER));
    MEM32(f+REGION_SAVED_FILTER)=g_edx;
    if ((uint16_t)g_edx==FC_REGION_PLAYER_FILTER) {
        MEM32(f+REGION_INDEX)=g_ebx=0;
        return REGION_PLAYER;
    }
    g_ecx=combat_word(g_edi+PC_REGION_ACTOR);
    MEM32(f+REGION_CACHED)=g_ecx;
    if (g_ecx) {
        /* Slot reuse compares the full tagged identity. Leave the old
           identity in place and defer the next search without a draw. */
        g_eax=combat_word(g_edi+PC_REGION_ACTOR_ID);
        g_esi=combat_word(g_ecx+PC_ACTOR_ID);
        if (g_eax!=g_esi) {
            combat_store(g_edi+PC_REGION_ACTOR,0);
            combat_store16(g_edi+PC_REGION_DELAY,FC_REGION_RETRY_TICKS);
            return REGION_NEXT;
        }
    }
    return battle_region_scan(f,REGION_HEAD);
}

static int battle_region_players(uint32_t f,enum RegionPhase phase) {
    while (phase==REGION_PLAYER || phase==REGION_TEST) {
        if (phase==REGION_PLAYER) g_eax=combat_word(PC_PLAYER_ACTORS+4*g_ebx);
        if (g_eax) {
            player_test(g_eax);
            COMBAT_INVOKE(f,0x4200d7,FC_ENTRY(fc_guest_regioncontact),g_edi,g_eax);
            if ((uint8_t)g_eax) return 1;
        }
        /* The script may change the filter or the second player slot.
           Player pointers bypass the numbered actor eligibility checks. */
        if (combat_half(g_edi+PC_REGION_FILTER)!=FC_REGION_PLAYER_FILTER) break;
        do {
            g_eax=PC_PLAYER_ACTORS+4*++g_ebx;
            MEM32(f+REGION_INDEX)=g_ebx;
            if ((int32_t)g_eax>=PC_PLAYER_ACTORS+8) return 0;
        } while (!combat_word(g_eax));
        phase=REGION_PLAYER;
    }
    return 0;
}

static void battle_region_remove(uint32_t f) {
    uint32_t previous=g_ebp;
    player_test(previous);
    uint32_t next=combat_word(g_edi+PC_REGION_NEXT);
    if (previous) g_edx=next;
    else g_eax=next;
    MEM32(f-4)=g_edi;
    combat_store(previous?previous+PC_REGION_NEXT:PC_REGION_HEAD,next);
    combat_call(previous?0x4200ee:0x420106,FC_ENTRY(fc_guest_poolfree),f-8,1);
    /* A removed head ends this update. Otherwise advance through the
       predecessor's live link after the release callback. */
    g_edi=g_ebp;
}

static void battle_regions(uint32_t f,enum RegionPhase phase) {
    for (;;) {
        int remove=0;
        if (phase==REGION_HEAD) {
            if (!g_edi) break;
            g_eax=fc_frame_low8(g_eax,combat_byte(g_edi+PC_REGION_PENDING));
            remove=(uint8_t)g_eax!=0;
            if (!remove) phase=battle_region_prepare(f);
        } else if (phase==REGION_FILTER || phase==REGION_CANDIDATE)
            phase=battle_region_scan(f,phase);
        if (remove || battle_region_players(f,phase)) battle_region_remove(f);
        if (!g_edi) break;
        MEM32(f+REGION_PREVIOUS)=g_edi;
        g_edi=combat_word(g_edi+PC_REGION_NEXT);
        g_ebp=MEM32(f+REGION_PREVIOUS);
        phase=REGION_HEAD;
    }
    fc_frame_return(f+16);
    player_add(f+16,32);
    g_esp+=32;
}

void fc_guest_regionservice(void) {
    uint32_t f=g_esp-48;
    fc_frame_save(f+16);
    g_ebp=0;
    g_edi=combat_word(PC_REGION_HEAD);
    MEM32(f+REGION_PREVIOUS)=0;
    battle_regions(f,REGION_HEAD);
}
void fc_guest_resume_regionservice_0(void) { battle_regions(g_esp,REGION_HEAD); }
void fc_guest_resume_regionservice_1(void) { battle_regions(g_esp,REGION_NEXT); }
void fc_guest_resume_regionservice_2(void) { battle_regions(g_esp,REGION_FILTER); }
void fc_guest_resume_regionservice_3(void) { battle_regions(g_esp,REGION_CANDIDATE); }
void fc_guest_resume_regionservice_4(void) { battle_regions(g_esp,REGION_PLAYER); }
void fc_guest_resume_regionservice_5(void) { battle_regions(g_esp,REGION_TEST); }

#include "gameplay/physics/rewrite_contact_layout.h"

/* All four continuations share these guest slots. The selection byte
   later holds a full part index. The inverse and relative transforms
   surround eight forward masks, one per part of the first model. */
enum {
    BOX_SAVED=16, BOX_LOCALS=184, BOX_FRAME=BOX_SAVED+BOX_LOCALS,
    BOX_MODELS=0x10, BOX_SECOND_INDEX=BOX_MODELS, BOX_SECOND_BIT=0x14,
    BOX_SECOND_TABLE=0x18, BOX_CANDIDATES=0x1c, BOX_FIRST_TABLE=0x20,
    BOX_SECOND_CURSOR=0x24, BOX_HITS=0x28,
    BOX_LOCAL_POINT=0x2c, BOX_SAVED_ORIGIN=BOX_LOCAL_POINT,
    BOX_FIRST_BASE=0x38, BOX_SECOND_SHIFT=0x3c, BOX_FIRST_HIT=0x40,
    BOX_SECOND_COUNT=0x44, BOX_INVERSE=0x48,
    BOX_FORWARD_MASKS=0x78, BOX_RELATIVE=0x98
};

typedef struct { uint32_t instance,table; } BattleShape;

/* Transform the other center into the boxed model's space. The two
   orientations share the test, with distinct child sites and mask halves. */
static void battle_single_model(uint32_t f,enum FcBoxModels side,BattleShape boxed,uint32_t other) {
    int second=side==FC_BOXES_SECOND;
    uint32_t pose=combat_i16(boxed.instance+PC_SHAPE_FRAME);
    g_eax=battle_shift_left(pose,PC_BOX_POSE_SHIFT);
    uint32_t inverse=g_ecx=f+BOX_INVERSE;
    uint32_t boxes=pc_contact_boxes(boxed.table,pose);
    uint32_t basis=boxed.instance+PC_SHAPE_BASIS;
    if (second) {
        g_ebx=basis;
        g_ebp=boxes;
    } else {
        g_esi=basis;
        g_edi=boxes;
    }
    COMBAT_INVOKE(f,second?0x44f748:0x44f6d9,FC_ENTRY(fc_guest_invert_pose),basis,inverse);

    uint32_t point=g_edx=f+BOX_LOCAL_POINT;
    uint32_t center=g_eax=other+PC_SHAPE_X;
    g_ecx=inverse;
    COMBAT_INVOKE(f,second?0x44f75e:0x44f6ef,FC_ENTRY(fc_guest_localpoint),inverse,center,point);

    uint32_t stride=combat_word(boxed.table+PC_BOX_STRIDE);
    uint32_t count=g_eax=combat_word(boxed.table+PC_BOX_COUNT);
    uint32_t radius=g_ecx=combat_word(other+PC_SHAPE_VOLUME_RADIUS);
    g_edx=point;
    COMBAT_INVOKE(f,second?0x44f777:0x44f709,FC_ENTRY(fc_guest_pointbox),boxes,point,radius,count,stride);
    uint32_t part=g_eax;
    if ((int32_t)part>=0) g_ecx=fc_contact_part_shift(side,part);
    g_eax=fc_contact_single_hit(side,part);
}

/* The composition child sees the first instance translated relative to
   the second. Its arguments, saved origin and the instances can alias.
   Preserve the interleaved writes and restore the origin before testing. */
static void battle_compose_relative(uint32_t f,uint32_t first,uint32_t second) {
    uint32_t origin=g_edi=first+PC_SHAPE_ORIGIN;
    uint32_t reference=second+PC_SHAPE_ORIGIN;
    uint32_t saved=f+BOX_SAVED_ORIGIN;
    g_esi=first+PC_SHAPE_BASIS;
    MEM32(f-4)=4;
    MEM32(saved)=combat_word(origin);
    uint32_t bx=combat_word(reference);
    MEM32(saved+4)=combat_word(origin+4);
    uint32_t ax=combat_word(origin);
    uint32_t az=combat_word(origin+8);
    uint32_t ay=combat_word(origin+4);
    combat_store(origin,ax-bx);
    uint32_t by=combat_word(reference+4);
    MEM32(saved+8)=az;
    combat_store(origin+4,ay-by);
    g_edx=combat_word(reference+8);
    g_ebx=combat_word(origin+8);
    player_sub(g_ebx,g_edx);
    g_ebx-=g_edx;
    g_ecx=f+BOX_INVERSE;
    g_eax=f+BOX_RELATIVE;
    MEM32(f-8)=g_eax;
    combat_store(origin+8,g_ebx);
    MEM32(f-12)=g_esi;
    MEM32(f-16)=g_ecx;
    combat_call(0x44f81b,FC_ENTRY(fc_guest_transform_many),f-20,4);
    for (unsigned i=0;i<3;i++) combat_store(g_edi+4*i,MEM32(saved+4*i));
}

static void battle_relative_models(uint32_t f,BattleShape first,BattleShape second) {
    uint32_t first_pose=combat_i16(first.instance+PC_SHAPE_FRAME);
    uint32_t second_pose=combat_i16(second.instance+PC_SHAPE_FRAME);
    g_edx=battle_shift_left(second_pose,PC_BOX_POSE_SHIFT);
    MEM32(f+BOX_FIRST_BASE)=pc_contact_boxes(first.table,first_pose);
    g_eax=f+BOX_INVERSE;
    g_ecx=second.instance+PC_SHAPE_BASIS;
    g_ebp=pc_contact_boxes(second.table,second_pose);
    COMBAT_INVOKE(f,0x44f7c8,FC_ENTRY(fc_guest_transpose),g_ecx,g_eax);
    battle_compose_relative(f,g_esi,g_ebx);
}

/* Save both the per-part results and their union. The union filters the
   reverse pass. Only the per-part masks can establish a mutual hit. */
static int battle_forward_boxes(uint32_t f) {
    uint32_t table=g_edx=MEM32(f+BOX_FIRST_TABLE);
    g_ecx=MEM32(f+BOX_FIRST_BASE);
    uint32_t count=g_ebx=combat_word(table+PC_BOX_COUNT);
    g_edi=0;
    g_esi=g_ecx;
    MEM32(f+BOX_CANDIDATES)=0;
    unsigned skip=fc_contact_first_box(count);
    if (skip) {
        g_esi+=combat_word(table+PC_BOX_STRIDE);
        MEM32(f+BOX_FORWARD_MASKS)=0;
    }
    if ((int32_t)count>(int32_t)skip) {
        g_edi=f+BOX_FORWARD_MASKS+4*skip;
        player_sub(count,skip);
        g_ebx=count-skip;
        do {
            uint32_t target=MEM32(f+BOX_SECOND_TABLE);
            g_ecx=f+BOX_RELATIVE;
            uint32_t stride=g_edx=combat_word(target+PC_BOX_STRIDE);
            uint32_t parts=g_eax=combat_word(target+PC_BOX_COUNT);
            COMBAT_INVOKE(f,0x44f87d,FC_ENTRY(fc_guest_boxaxes),g_ecx,g_esi,g_ebp,parts,stride);
            uint32_t candidates=MEM32(f+BOX_CANDIDATES)|g_eax;
            g_edx=MEM32(f+BOX_FIRST_TABLE);
            combat_store(g_edi,g_eax);
            MEM32(f+BOX_CANDIDATES)=candidates;
            g_ecx=combat_word(g_edx+PC_BOX_STRIDE);
            g_edi+=4;
            g_esi+=g_ecx;
            player_flags(FK_DEC,g_ebx,1,g_esi<g_ecx);
        } while (--g_ebx);
    }
    g_eax=MEM32(f+BOX_CANDIDATES);
    return g_eax!=0;
}

static void battle_confirm_boxes(uint32_t f,uint32_t reverse,uint32_t count) {
    for (unsigned first=0;first<count;first++,reverse<<=1) {
        if (!(reverse&fc_contact_projection_bit(0))) continue;
        uint32_t forward=combat_word(f+BOX_FORWARD_MASKS+4*first);
        uint32_t second=MEM32(f+BOX_SECOND_INDEX);
        FcContactPair pair=fc_contact_confirm_pair(forward,first,second,g_ebp);
        if (!pair.hits) continue;
        g_ebp=MEM32(f+BOX_SECOND_SHIFT);
        MEM32(f+BOX_FIRST_HIT)=pair.first;
        MEM32(f+BOX_HITS)|=pair.hits;
    }
}

static void battle_reverse_box(uint32_t f,uint32_t candidates,uint32_t bit) {
    fc_frame_test32(candidates,bit);
    uint32_t target=g_esi=MEM32(f+BOX_FIRST_TABLE);
    uint32_t boxes=g_edx=MEM32(f+BOX_FIRST_BASE);
    uint32_t stride=combat_word(target+PC_BOX_STRIDE);
    uint32_t parts=g_ecx=combat_word(target+PC_BOX_COUNT);
    g_eax=f+BOX_INVERSE;
    COMBAT_INVOKE(f,0x44f93e,FC_ENTRY(fc_guest_boxaxes),g_eax,g_ebx,boxes,parts,stride);
    if (!g_eax) return;
    g_edi=combat_word(g_esi+PC_BOX_COUNT);
    battle_confirm_boxes(f,g_eax,g_edi);
    g_ebx=MEM32(f+BOX_SECOND_CURSOR);
}

/* Invert the already quantized forward transform. Rebuilding the
   relative rotation from the source instances changes edge rounding. */
static void battle_reverse_boxes(uint32_t f) {
    player_test(g_eax);
    g_eax=f+BOX_INVERSE;
    g_ecx=f+BOX_RELATIVE;
    COMBAT_INVOKE(f,0x44f8b9,FC_ENTRY(fc_guest_invert_pose),g_ecx,g_eax);
    uint32_t table=g_ecx=MEM32(f+BOX_SECOND_TABLE);
    g_edx=0;
    g_ebx=g_ebp;
    uint32_t count=combat_word(table+PC_BOX_COUNT);
    MEM32(f+BOX_SECOND_INDEX)=0;
    MEM32(f+BOX_SECOND_CURSOR)=g_ebx;
    MEM32(f+BOX_SECOND_BIT)=fc_contact_projection_bit(0);
    MEM32(f+BOX_SECOND_COUNT)=count;
    unsigned skip=fc_contact_first_box(count);
    if (skip) {
        g_ebx=combat_word(table+PC_BOX_STRIDE)+g_ebp;
        MEM32(f+BOX_SECOND_INDEX)=skip;
        MEM32(f+BOX_SECOND_BIT)=fc_contact_projection_bit(skip);
        MEM32(f+BOX_SECOND_CURSOR)=g_ebx;
    }
    uint32_t start=g_ecx=MEM32(f+BOX_SECOND_INDEX);
    MEM32(f+BOX_HITS)=0;
    if ((int32_t)start<(int32_t)count) {
        MEM32(f+BOX_SECOND_SHIFT)=g_ebp=fc_contact_part_shift(FC_BOXES_SECOND,start);
        do {
            uint32_t candidates=MEM32(f+BOX_CANDIDATES),bit=MEM32(f+BOX_SECOND_BIT);
            if (candidates&bit) battle_reverse_box(f,candidates,bit);
            g_eax=MEM32(f+BOX_SECOND_INDEX)+1;
            g_ecx=MEM32(f+BOX_SECOND_COUNT);
            MEM32(f+BOX_SECOND_BIT)=bit>>1;
            g_edx=MEM32(f+BOX_SECOND_TABLE);
            --g_ebp;
            g_esi=combat_word(g_edx+PC_BOX_STRIDE);
            MEM32(f+BOX_SECOND_INDEX)=g_eax;
            g_ebx+=g_esi;
            MEM32(f+BOX_SECOND_SHIFT)=g_ebp;
            MEM32(f+BOX_SECOND_CURSOR)=g_ebx;
        } while ((int32_t)g_eax<(int32_t)g_ecx);
    }
    g_eax=MEM32(f+BOX_HITS);
}

static void battle_model_overlap(uint32_t f,unsigned shapes) {
    BattleShape first={g_esi,g_ebp},second={g_ebx,g_edi};
    switch (shapes) {
    case FC_BOXES_NEITHER: g_eax=FC_FIRST_RADIAL|FC_SECOND_RADIAL; break;
    case FC_BOXES_FIRST: battle_single_model(f,FC_BOXES_FIRST,first,second.instance); break;
    case FC_BOXES_SECOND: battle_single_model(f,FC_BOXES_SECOND,second,first.instance); break;
    case FC_BOXES_BOTH:
        battle_relative_models(f,first,second);
        if (battle_forward_boxes(f)) battle_reverse_boxes(f);
        break;
    default: g_eax=0; break;
    }
    fc_frame_return(f+BOX_SAVED);
    player_add(f+BOX_SAVED,BOX_LOCALS);
    g_esp+=BOX_LOCALS;
}

void fc_guest_modeloverlap(void) {
    uint32_t sp=g_esp,f=sp-BOX_FRAME;
    fc_frame_save(f+BOX_SAVED);
    /* A missing model leaves its table slot untouched. The continuations
       expect that slot's prior value in the corresponding register. */
    g_esi=MEM32(sp+4);
    MEM8(f+BOX_MODELS)=FC_BOXES_NEITHER;
    g_eax=combat_word(g_esi+PC_SHAPE_MODEL);
    g_ecx=PC_MODEL_HAS_BOXES;
    if (g_eax) {
        if (combat_word(g_eax+PC_MODEL_CONTACT_FLAGS)&g_ecx) MEM8(f+BOX_MODELS)=FC_BOXES_FIRST;
        MEM32(f+BOX_FIRST_TABLE)=g_ebp=combat_word(g_eax+PC_MODEL_CONTACT_BOXES);
    } else g_ebp=MEM32(f+BOX_FIRST_TABLE);
    g_ebx=MEM32(sp+8);
    g_eax=combat_word(g_ebx+PC_SHAPE_MODEL);
    if (g_eax) {
        if (combat_word(g_eax+PC_MODEL_CONTACT_FLAGS)&g_ecx) MEM8(f+BOX_MODELS)|=FC_BOXES_SECOND;
        MEM32(f+BOX_SECOND_TABLE)=g_edi=combat_word(g_eax+PC_MODEL_CONTACT_BOXES);
    } else g_edi=MEM32(f+BOX_SECOND_TABLE);
    g_eax=MEM32(f+BOX_MODELS)&255;
    if (g_eax<=FC_BOXES_BOTH) FC_SWITCH(0x44f9f8+4*g_eax);
    battle_model_overlap(f,g_eax);
}
void fc_guest_resume_modeloverlap_0(void) { battle_model_overlap(g_esp,FC_BOXES_NEITHER); }
void fc_guest_resume_modeloverlap_1(void) { battle_model_overlap(g_esp,FC_BOXES_FIRST); }
void fc_guest_resume_modeloverlap_2(void) { battle_model_overlap(g_esp,FC_BOXES_SECOND); }
void fc_guest_resume_modeloverlap_3(void) { battle_model_overlap(g_esp,FC_BOXES_BOTH); }

static inline void battle_save_frame(uint32_t sp,unsigned locals) {
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    MEM32(g_ebp-locals-4)=g_ebx;
    MEM32(g_ebp-locals-8)=g_esi;
    MEM32(g_ebp-locals-12)=g_edi;
}

static inline void battle_return_frame(uint32_t f) {
    g_edi=MEM32(f);
    g_esi=MEM32(f+4);
    g_ebx=MEM32(f+8);
    g_esp=g_ebp+8;
    g_ebp=MEM32(g_ebp);
}

enum PlatformPhase {
    PLAT_ANGLE,PLAT_TURN,PLAT_ZERO,PLAT_BASIS,PLAT_XZ,PLAT_ROUTE,PLAT_MOVE,
    PLAT_CLAMP_X,PLAT_CLAMP_Z,PLAT_HEIGHT,PLAT_LIFT,PLAT_BOUND,PLAT_PUBLISH,PLAT_FINISH
};

/* Motion in the frame is latched before quantization. Turns and lifts
   reverse the saved command. Sliding checks the live direction and
   both coordinates after publishing their separate clamped writes. */
static enum PlatformPhase battle_platform_turn(uint32_t f,enum PlatformPhase phase) {
    if (phase==PLAT_ANGLE) {
        g_ebx=combat_word(g_esi+PC_PLATFORM_ANGLE);
        g_edi=combat_word(g_esi+((uint8_t)g_edx?PC_PLATFORM_TO_ANGLE:PC_PLATFORM_FROM_ANGLE));
        MEM32(g_ebp-8)=g_edi;
        phase=PLAT_TURN;
    }
    if (phase==PLAT_TURN) {
        g_eax=g_ebx!=g_edi;
        MEM8(g_ebp+8)=(uint8_t)g_eax;
        if (!g_eax) return PLAT_FINISH;
        g_eax=fc_angle_advance(g_ebx,g_edi,g_ecx*MEM32(g_ebp+12),&g_ecx,&g_edx,&g_edi);
        if (g_eax==g_ebx) return PLAT_FINISH;
        uint32_t flags=combat_byte(g_esi+PC_PLATFORM_FLAGS);
        combat_store(g_esi+PC_PLATFORM_ANGLE,g_eax);
        if ((flags&FC_PLATFORM_BOUNCE) && g_eax==MEM32(g_ebp-8))
            combat_store8(g_esi+PC_PLATFORM_DIRECTION,fc_platform_bounce(MEM8(g_ebp-1)));
        unsigned mode=combat_byte(g_esi+PC_PLATFORM_MODE);
        uint32_t heading=0;
        if (mode==FC_PLATFORM_TURN_SECOND || mode==FC_PLATFORM_TURN_THIRD)
            heading=combat_word(g_esi+PC_PLATFORM_HEADING);
        FcPlatformAngles angles=fc_platform_angles(mode,heading,g_eax);
        g_ecx=angles.first;
        g_edx=angles.second;
        g_eax=angles.third;
        if (mode==FC_PLATFORM_TURN_SECOND) {
            player_test(g_eax);
            phase=PLAT_BASIS;
        } else phase=PLAT_ZERO;
    }
    if (phase==PLAT_ZERO) player_test(g_edx=0);
    g_edi=g_esi+PC_ACTOR_BASIS;
    COMBAT_INVOKE(f,0x41e1a0,FC_ENTRY(fc_guest_worldbasis),g_ecx,g_edx,g_eax,g_edi);
    g_eax=combat_i16(g_esi+PC_PLATFORM_FRAME);
    g_edx=combat_word(g_esi+PC_ACTOR_MODEL);
    MEM32(f-4)=g_esi+PC_ACTOR_BOUND_CENTER;
    g_ecx=combat_word(g_edx+PC_PLATFORM_MODEL_BOUNDS);
    g_eax=battle_shift_left(g_eax,4);
    g_edx=g_ecx+g_eax+PC_PLATFORM_BOUNDS_DATA;
    MEM32(f-8)=g_edx;
    MEM32(f-12)=g_edi;
    return PLAT_PUBLISH;
}

static enum PlatformPhase battle_platform_xz(enum PlatformPhase phase) {
    if (phase==PLAT_XZ) {
        if ((uint8_t)g_edx) {
            g_edx=combat_word(g_esi+PC_PLATFORM_TO_Z);
            g_edi=combat_word(g_esi+PC_PLATFORM_TO_X);
            MEM32(g_ebp-8)=g_edx;
        } else {
            g_eax=combat_word(g_esi+PC_PLATFORM_FROM_Z);
            g_edi=combat_word(g_esi+PC_PLATFORM_FROM_X);
            MEM32(g_ebp-8)=g_eax;
        }
        phase=PLAT_ROUTE;
    }
    if (phase==PLAT_ROUTE) {
        int moving=1;
        if (g_edi==combat_word(g_esi+PC_ACTOR_X)) {
            g_eax=MEM32(g_ebp-8);
            g_edx=combat_word(g_esi+PC_ACTOR_Z);
            moving=g_eax!=g_edx;
        }
        MEM8(g_ebp+8)=(uint8_t)moving;
        g_eax=fc_frame_low8(g_eax,moving);
        if (!moving) return PLAT_FINISH;
        uint32_t movement=g_ecx*MEM32(g_ebp+12);
        MEM32(g_ebp+12)=movement;
        uint32_t axis=g_esi+((uint8_t)g_ebx==FC_PLATFORM_SLIDE_THIRD?PC_PLATFORM_THIRD:PC_ACTOR_BASIS);
        uint32_t x=combat_word(axis);
        MEM32(g_ebp-12)=x;
        g_ecx=fc_fixed16(movement,x);
        uint32_t z=combat_word(axis+8);
        MEM32(g_ebp-12)=z;
        g_eax=fc_fixed16(movement,z);
        phase=PLAT_MOVE;
    }
    if (phase!=PLAT_CLAMP_Z) {
        if (phase==PLAT_MOVE) {
            g_edx=combat_word(g_esi+PC_ACTOR_X)+g_ecx;
            combat_store(g_esi+PC_ACTOR_X,g_edx);
        }
        if (phase==PLAT_CLAMP_X || fc_platform_passed(g_edx,g_edi,g_ecx))
            combat_store(g_esi+PC_ACTOR_X,g_edi);
        uint32_t delta=g_eax;
        g_ebx=combat_word(g_esi+PC_ACTOR_Z)+delta;
        g_eax=MEM32(g_ebp-8);
        combat_store(g_esi+PC_ACTOR_Z,g_ebx);
        g_ecx=g_ebx;
        if (fc_platform_passed(g_ecx,g_eax,delta)) phase=PLAT_CLAMP_Z;
    }
    if (phase==PLAT_CLAMP_Z) combat_store(g_esi+PC_ACTOR_Z,g_eax);
    if ((combat_byte(g_esi+PC_PLATFORM_FLAGS)&FC_PLATFORM_BOUNCE) && combat_word(g_esi+PC_ACTOR_X)==g_edi &&
            combat_word(g_esi+PC_ACTOR_Z)==MEM32(g_ebp-8))
        combat_store8(g_esi+PC_PLATFORM_DIRECTION,
                      fc_platform_bounce(combat_byte(g_esi+PC_PLATFORM_DIRECTION)));
    return PLAT_BOUND;
}

static enum PlatformPhase battle_platform_lift(enum PlatformPhase phase) {
    if (phase==PLAT_HEIGHT) {
        g_ebx=combat_word(g_esi+PC_ACTOR_Y);
        g_edi=combat_word(g_esi+((uint8_t)g_edx?PC_PLATFORM_TO_Y:PC_PLATFORM_FROM_Y));
    }
    g_eax=g_ebx!=g_edi;
    MEM8(g_ebp+8)=(uint8_t)g_eax;
    if (!g_eax) return PLAT_FINISH;
    FcPlatformLift lift=fc_platform_lift(g_ebx,g_edi,g_ecx,MEM32(g_ebp+12));
    g_eax=lift.height;
    g_edx=lift.difference;
    if (g_eax==g_ebx) return PLAT_FINISH;
    unsigned flags=combat_byte(g_esi+PC_PLATFORM_FLAGS);
    combat_store(g_esi+PC_ACTOR_Y,g_eax);
    if ((flags&FC_PLATFORM_BOUNCE) && g_eax==g_edi)
        combat_store8(g_esi+PC_PLATFORM_DIRECTION,fc_platform_bounce(MEM8(g_ebp-1)));
    return PLAT_BOUND;
}

static void battle_platform_end(uint32_t f) {
    if (MEM8(g_ebp+8)) {
        if (!(combat_word(g_esi+PC_ACTOR_FLAGS)&FC_PLATFORM_PLAYING) &&
                !combat_byte(g_esi+PC_ACTOR_CHANNEL)) {
            uint32_t sound=combat_byte(g_esi+PC_PLATFORM_LOOP);
            if (sound) combat_store8(g_esi+PC_ACTOR_CHANNEL,sound);
        }
        g_ecx=combat_word(g_esi+PC_PLATFORM_THIRD);
        combat_store(g_esi+PC_PLATFORM_LAST_AXIS,g_ecx);
        g_edx=combat_word(g_esi+PC_PLATFORM_THIRD+4);
        combat_store(g_esi+PC_PLATFORM_LAST_AXIS+4,g_edx);
        combat_store(g_esi+PC_PLATFORM_LAST_AXIS+8,combat_word(g_esi+PC_PLATFORM_THIRD+8));
    } else {
        g_eax=fc_frame_low8(g_eax,combat_byte(g_esi+PC_ACTOR_CHANNEL));
        if ((uint8_t)g_eax) combat_store8(g_esi+PC_ACTOR_CHANNEL,0);
        uint32_t flags=combat_word(g_esi+PC_ACTOR_FLAGS);
        if (flags&FC_PLATFORM_PLAYING) {
            fc_frame_test32(flags,FC_PLATFORM_PLAYING);
            g_ecx=combat_i8(g_esi+PC_ACTOR_CHANNEL_HANDLE);
            g_edx=combat_word(g_esi+PC_ACTOR_ID);
            COMBAT_INVOKE(f,0x41e3c7,FC_ENTRY(fc_guest_channelstop),g_edx,g_ecx);
            /* The callback may have changed both flags and the stop sound. */
            g_edx=combat_word(g_esi+PC_ACTOR_FLAGS)&~(uint32_t)FC_PLATFORM_PLAYING;
            g_eax=fc_frame_low8(g_eax,combat_byte(g_esi+PC_PLATFORM_STOP));
            combat_store(g_esi+PC_ACTOR_FLAGS,g_edx);
            if ((uint8_t)g_eax) {
                g_ecx=combat_word(g_esi+PC_ACTOR_Z);
                g_edx=combat_word(g_esi+PC_ACTOR_X);
                fc_frame_test32(g_eax,255);
                g_eax&=255;
                COMBAT_INVOKE(f,0x41e3f5,FC_ENTRY(fc_guest_soundpoint),g_eax,g_edx,g_ecx,UINT32_MAX);
            }
        }
    }
    player_test(g_eax=0);
    battle_return_frame(f);
}

static void battle_platform(uint32_t f,enum PlatformPhase phase) {
    if (phase<=PLAT_BASIS) phase=battle_platform_turn(f,phase);
    else if (phase<=PLAT_CLAMP_Z) phase=battle_platform_xz(phase);
    else if (phase<=PLAT_LIFT) phase=battle_platform_lift(phase);
    if (phase==PLAT_BOUND) {
        g_edx=combat_i16(g_esi+PC_PLATFORM_FRAME);
        g_ecx=combat_word(g_esi+PC_ACTOR_MODEL);
        MEM32(f-4)=g_esi+PC_ACTOR_BOUND_CENTER;
        g_eax=combat_word(g_ecx+PC_PLATFORM_MODEL_BOUNDS);
        g_edx=battle_shift_left(g_edx,4);
        g_ecx=g_eax+g_edx+PC_PLATFORM_BOUNDS_DATA;
        g_edx=g_esi+PC_ACTOR_BASIS;
        MEM32(f-8)=g_ecx;
        MEM32(f-12)=g_edx;
        phase=PLAT_PUBLISH;
    }
    if (phase==PLAT_PUBLISH) combat_call(0x41e35f,FC_ENTRY(fc_guest_model_point),f-16,3);
    battle_platform_end(f);
}

void fc_guest_platformmotion(void) {
    uint32_t sp=g_esp,f=sp-28;
    battle_save_frame(sp,12);
    g_esi=MEM32(sp+4);
    g_eax=fc_frame_low8(g_eax,combat_byte(g_esi+PC_ACTOR_INBOX));
    if ((uint8_t)g_eax) {
        fc_frame_test8(g_eax,g_eax);
        COMBAT_INVOKE(f,0x41e094,FC_ENTRY(fc_guest_platformlink),g_esi);
    }
    g_edx=fc_frame_low8(g_edx,combat_byte(g_esi+PC_PLATFORM_DIRECTION));
    g_ecx=combat_word(g_esi+PC_PLATFORM_SPEED);
    MEM8(g_ebp-1)=(uint8_t)g_edx;
    g_ecx=fc_platform_velocity(g_ecx,(uint8_t)g_edx);
    g_eax=combat_byte(g_esi+PC_PLATFORM_MODE);
    g_ebx=fc_frame_low8(g_ebx,g_eax);
    static const enum PlatformPhase entry[]={
        [FC_PLATFORM_IDLE]=PLAT_FINISH, [FC_PLATFORM_ROTATE]=PLAT_ANGLE,
        [FC_PLATFORM_SLIDE]=PLAT_XZ, [FC_PLATFORM_RISE]=PLAT_HEIGHT
    };
    if (g_eax<FC_PLATFORM_MODES) FC_SWITCH(0x41e408+4*g_eax);
    battle_platform(f,entry[fc_platform_motion(g_eax)]);
}
void fc_guest_resume_platformmotion_0(void) { battle_platform(g_esp,PLAT_ANGLE); }
void fc_guest_resume_platformmotion_1(void) { battle_platform(g_esp,PLAT_TURN); }
void fc_guest_resume_platformmotion_2(void) { battle_platform(g_esp,PLAT_ZERO); }
void fc_guest_resume_platformmotion_3(void) { battle_platform(g_esp,PLAT_BASIS); }
void fc_guest_resume_platformmotion_4(void) { battle_platform(g_esp,PLAT_XZ); }
void fc_guest_resume_platformmotion_5(void) { battle_platform(g_esp,PLAT_ROUTE); }
void fc_guest_resume_platformmotion_6(void) { battle_platform(g_esp,PLAT_MOVE); }
void fc_guest_resume_platformmotion_7(void) { battle_platform(g_esp,PLAT_CLAMP_X); }
void fc_guest_resume_platformmotion_8(void) { battle_platform(g_esp,PLAT_CLAMP_Z); }
void fc_guest_resume_platformmotion_9(void) { battle_platform(g_esp,PLAT_HEIGHT); }
void fc_guest_resume_platformmotion_10(void) { battle_platform(g_esp,PLAT_LIFT); }
void fc_guest_resume_platformmotion_11(void) { battle_platform(g_esp,PLAT_BOUND); }
void fc_guest_resume_platformmotion_12(void) { battle_platform(g_esp+12,PLAT_PUBLISH); }

enum PosePhase { POSE_YAW,POSE_LEVEL,POSE_TRACK,POSE_BOUND,POSE_ANIMATE,POSE_PUBLISH,POSE_DONE };

static enum PosePhase battle_pose_home(void) {
    g_edi=combat_i16(g_esi+PC_COMPONENT_HOME);
    return POSE_LEVEL;
}

/* Both paths compare full generations. The cadence target bypasses
   the periodic scan and its distance check. Keep each read order. */
static enum PosePhase battle_pose_cadence(uint32_t f) {
    g_eax=combat_word(g_esi+PC_COMPONENT_TARGET);
    if (!g_eax) return battle_pose_home();
    g_ecx=combat_word(g_esi+PC_COMPONENT_TARGET_ID);
    g_edx=combat_word(g_eax+PC_ACTOR_ID);
    if (!fc_cadence_same_generation(g_edx,g_ecx)) return battle_pose_home();
    g_ecx=combat_word(g_eax+PC_ACTOR_BOUND_CENTER);
    g_ebx=combat_word(g_esi+PC_ACTOR_BOUND_CENTER);
    g_edi=combat_word(g_esi+PC_ACTOR_BOUND_CENTER+4);
    MEM32(f+16)=g_ecx-=g_ebx;
    MEM32(f+20)=g_edx=combat_word(g_eax+PC_ACTOR_BOUND_CENTER+4)-g_edi;
    g_eax=combat_word(g_eax+PC_ACTOR_BOUND_CENTER+8);
    uint32_t z=combat_word(g_esi+PC_ACTOR_BOUND_CENTER+8);
    player_sub(g_eax,z);
    MEM32(f+24)=g_eax-=z;
    return POSE_YAW;
}

/* The pose scan runs at zero. The firing controller has a separate
   target and countdown and requests a new search only below zero. */
static enum PosePhase battle_pose_scan(uint32_t f) {
    g_eax=fc_frame_low8(g_eax,combat_byte(g_esi+PC_COMPONENT_FIELD));
    if (!(uint8_t)g_eax) {
        g_edi=fc_pose_reverse(combat_half(g_esi+PC_COMPONENT_YAW));
        return POSE_LEVEL;
    }
    g_ecx=fc_frame_low16(g_ecx,MEM16(f+36));
    uint16_t remaining=fc_pose_countdown(combat_half(g_esi+PC_COMPONENT_COUNTDOWN),g_ecx);
    combat_store16(g_esi+PC_COMPONENT_COUNTDOWN,remaining);
    if (fc_pose_scan_due(combat_i16(g_esi+PC_COMPONENT_COUNTDOWN))) {
        g_edx=fc_pose_scan_range(combat_i16(g_esi+PC_COMPONENT_RANGE));
        g_ecx=combat_i16(g_esi+PC_COMPONENT_VALUE);
        fc_frame_test32(g_eax,255);
        g_eax&=255;
        COMBAT_INVOKE(f,0x41c545,FC_ENTRY(fc_guest_selectactor),g_esi,g_eax,g_ecx,1,g_edx,0xffff0000u,0);
        combat_store(g_esi+PC_COMPONENT_SCAN_TARGET,g_eax);
        combat_store16(g_esi+PC_COMPONENT_COUNTDOWN,FC_POSE_SCAN_PERIOD);
        if (g_eax) {
            g_edx=combat_word(g_eax+PC_ACTOR_ID);
            combat_store(g_esi+PC_COMPONENT_SCAN_ID,g_edx);
        }
    }
    g_edi=combat_word(g_esi+PC_COMPONENT_SCAN_TARGET);
    if (!g_edi) return battle_pose_home();
    g_eax=combat_word(g_edi+PC_ACTOR_ID);
    g_ecx=combat_word(g_esi+PC_COMPONENT_SCAN_ID);
    if (!fc_cadence_same_generation(g_eax,g_ecx)) return battle_pose_home();
    g_ecx=combat_word(g_edi+PC_ACTOR_BOUND_CENTER);
    g_eax=combat_word(g_esi+PC_ACTOR_BOUND_CENTER);
    g_ebp=combat_word(g_esi+PC_ACTOR_BOUND_CENTER+4);
    g_ebx=combat_word(g_esi+PC_ACTOR_BOUND_CENTER+8);
    MEM32(f+16)=g_ecx-g_eax;
    g_edx=combat_word(g_edi+PC_ACTOR_BOUND_CENTER+4)-g_ebp;
    MEM32(f-4)=g_ecx=f+16;
    MEM32(f+20)=g_edx;
    g_eax=combat_word(g_edi+PC_ACTOR_BOUND_CENTER+8);
    player_sub(g_eax,g_ebx);
    MEM32(f+24)=g_eax-=g_ebx;
    combat_call(0x41c5b1,FC_ENTRY(fc_guest_length),f-8,1);
    g_ebp=combat_word(g_esi+PC_COMPONENT_VOLUME_RADIUS);
    g_ebx=combat_word(g_edi+PC_COMPONENT_VOLUME_RADIUS);
    g_edx=fc_pose_scan_range(combat_i16(g_esi+PC_COMPONENT_RANGE));
    FcPoseDistance distance=fc_pose_distance(g_eax,g_ebp,g_ebx,g_edx);
    g_eax=distance.separation;
    if (!distance.in_range) return battle_pose_home();
    player_sub(g_eax,g_edx);
    g_eax=MEM32(f+24);
    g_ecx=MEM32(f+16);
    return POSE_YAW;
}

static enum PosePhase battle_pose_angles(uint32_t f) {
    COMBAT_INVOKE(f,0x41c5df,FC_ENTRY(fc_guest_heading),g_eax,g_ecx);
    g_edi=(g_eax>>12)&4095;
    g_eax=fc_frame_low8(g_eax,combat_byte(g_esi+PC_COMPONENT_FLAGS));
    if (!(g_eax&FC_POSE_AIM_PITCH)) return POSE_LEVEL;
    FcPoseRange range=fc_pose_range(MEM32(f+16),MEM32(f+24));
    if (range.rotated) {
        g_ebx=range.diagonal;
        g_ebp=range.weighted;
    }
    g_ecx=range.main;
    g_edx=range.side;
    player_add(range.side_term,g_ecx);
    g_eax=range.side_term+g_ecx;
    COMBAT_INVOKE(f,0x41c657,FC_ENTRY(fc_guest_heading),g_eax,MEM32(f+20));
    g_eax=fc_pose_pitch(g_eax);
    return POSE_TRACK;
}

static void battle_pose_transform(uint32_t f,int spin) {
    g_edx=combat_i16(g_esi+PC_COMPONENT_FRAME);
    g_eax=combat_word(g_esi+PC_ACTOR_MODEL);
    MEM32(f-4)=g_esi+PC_ACTOR_BOUND_CENTER;
    g_ecx=combat_word(g_eax+PC_MODEL_CONTACT_BOXES);
    battle_shift_left(g_edx,PC_BOX_POSE_SHIFT);
    g_edx=pc_contact_boxes(g_ecx,g_edx);
    MEM32(f-8)=g_edx;
    MEM32(f-12)=g_edi;
    combat_call(spin?0x41c48b:0x41c7c8,FC_ENTRY(fc_guest_model_point),f-16,3);
    if (!spin) {
        g_ecx=g_esi+PC_COMPONENT_DIRECTION;
        g_edx=combat_word(g_esi+PC_COMPONENT_FORWARD);
        combat_store(g_ecx,g_edx);
        g_edx=combat_word(g_esi+PC_COMPONENT_FORWARD+4);
        combat_store(g_ecx+4,g_edx);
        g_eax=combat_word(g_esi+PC_COMPONENT_FORWARD+8);
        combat_store(g_ecx+8,g_eax);
    }
}

static void battle_pose_spin(uint32_t f) {
    g_eax=fc_pose_movement(combat_i16(g_esi+PC_COMPONENT_RATE),MEM32(f+36));
    g_eax=fc_frame_low16(g_eax,g_eax+combat_half(g_esi+PC_COMPONENT_YAW));
    MEM32(f-4)=g_edi=g_esi+PC_ACTOR_BASIS;
    fc_frame_test32(g_eax,4095);
    g_edx=g_eax&4095;
    combat_store16(g_esi+PC_COMPONENT_YAW,g_edx);
    MEM32(f-8)=g_edx;
    g_eax=combat_i16(g_esi+PC_COMPONENT_SPIN_ANGLE);
    MEM32(f-12)=0;
    MEM32(f-16)=g_eax;
    combat_call(0x41c46c,FC_ENTRY(fc_guest_worldbasis),f-20,4);
    battle_pose_transform(f,1);
}

static void battle_pose_track(uint32_t f,enum PosePhase phase) {
    if (phase==POSE_BOUND) g_edi&=4095;
    else {
        if (phase==POSE_LEVEL) g_eax=0;
        g_ebp=fc_frame_low16(g_ebp,combat_half(g_esi+PC_COMPONENT_YAW));
        g_ebx=(uint32_t)(int16_t)g_ebp;
        if (g_ebx!=g_edi && (combat_byte(g_esi+PC_COMPONENT_FLAGS)&FC_POSE_LIMIT_YAW)) {
            g_edx=combat_i16(g_esi+PC_COMPONENT_HOME);
            FcPoseYaw target=fc_pose_limit_yaw(g_edx,g_edi);
            g_ecx=target.arc;
            g_edi=target.yaw;
        }
    }
    if (g_ebx==g_edi) {
        g_ecx=combat_i16(g_esi+PC_COMPONENT_PITCH);
        if (g_ecx==g_eax) return;
    } else {
        g_edi=fc_angle_arc(g_ebx,g_edi);
        uint32_t rate=fc_pose_movement(combat_i16(g_esi+PC_COMPONENT_RATE),MEM32(f+36));
        g_ebx=0u-(g_edi>>31);
        g_ecx=fc_pose_advance(g_ebp,g_edi,rate)&4095;
        combat_store16(g_esi+PC_COMPONENT_YAW,g_ecx);
    }
    g_ebx=fc_frame_low16(g_ebx,combat_half(g_esi+PC_COMPONENT_PITCH));
    g_ecx=(uint32_t)(int16_t)g_ebx;
    player_sub(g_ecx,g_eax);
    if (g_ecx!=g_eax) {
        g_eax=fc_angle_arc(g_ecx,g_eax);
        uint32_t rate=fc_pose_movement(combat_i16(g_esi+PC_COMPONENT_RATE),MEM32(f+36));
        g_ecx=fc_pose_advance(g_ebx,g_eax,rate);
        fc_frame_test32(g_ecx,4095);
        g_ecx&=4095;
        combat_store16(g_esi+PC_COMPONENT_PITCH,g_ecx);
    }
    g_edx=combat_i16(g_esi+PC_COMPONENT_PITCH);
    g_eax=combat_i16(g_esi+PC_COMPONENT_YAW);
    g_edi=g_esi+PC_ACTOR_BASIS;
    COMBAT_INVOKE(f,0x41c7a9,FC_ENTRY(fc_guest_worldbasis),g_eax,g_edx,0,g_edi);
    battle_pose_transform(f,0);
}

static void battle_pose(uint32_t f,enum PosePhase phase) {
    if (phase==POSE_YAW) phase=battle_pose_angles(f);
    if (phase<=POSE_BOUND) {
        battle_pose_track(f,phase);
        phase=POSE_ANIMATE;
    }
    if (phase==POSE_ANIMATE) {
        g_ecx=combat_word(g_esi+PC_ACTOR_MODEL);
        g_edi=g_esi+PC_ACTOR_MODEL;
        g_eax=combat_word(g_ecx+PC_COMPONENT_MODEL_ANIM);
        player_test(g_eax);
        if (g_eax) {
            g_edx=MEM32(f+36);
            MEM32(f-4)=0;
            g_eax=g_esi+PC_COMPONENT_ANIMATION;
            phase=POSE_PUBLISH;
        }
    }
    if (phase==POSE_PUBLISH) {
        MEM32(f-8)=g_edx;
        MEM32(f-12)=g_eax;
        MEM32(f-16)=g_esi;
        combat_call(0x41c802,FC_ENTRY(fc_guest_clip_step),f-20,4);
        g_ecx=combat_i16(g_esi+PC_COMPONENT_ANIM_FRAME);
        COMBAT_INVOKE(f,0x41c813,FC_ENTRY(fc_guest_frame_bounds),g_edi,g_ecx);
    }
    fc_frame_return(f+16);
    g_eax=0;
    player_add(f+16,12);
    g_esp+=12;
}

/* Shared component tick from fc_guest_aiming_component_method. Pose commands run
   before the model and weapon checks. fc_guest_cadenceupdate can consume
   more commands, change targets and run scripts before the turn. */
void fc_guest_poseupdate(void) {
    uint32_t f=g_esp-28;
    fc_frame_save(f+16);
    g_esi=MEM32(f+32);
    g_eax=fc_frame_low8(g_eax,combat_byte(g_esi+PC_ACTOR_INBOX));
    if ((uint8_t)g_eax) {
        fc_frame_test8(g_eax,g_eax);
        COMBAT_INVOKE(f,0x41c3f3,FC_ENTRY(fc_guest_posecommands),g_esi);
    }
    g_eax=combat_word(g_esi+PC_ACTOR_MODEL);
    if (!g_eax) { battle_pose(f,POSE_DONE); return; }
    g_ecx=combat_word(g_esi+PC_COMPONENT_CADENCE+PC_CADENCE_CONFIG);
    g_eax=g_esi+PC_COMPONENT_CADENCE;
    if (g_ecx) {
        player_test(g_ecx);
        g_ecx=MEM32(f+36);
        COMBAT_INVOKE(f,0x41c421,FC_ENTRY(fc_guest_cadenceupdate),g_eax,g_ecx,g_esi,0,1);
    }
    /* Cadence can change the live flags and the explicit target. */
    g_eax=fc_frame_low8(g_eax,combat_byte(g_esi+PC_COMPONENT_FLAGS));
    enum PosePhase phase=POSE_ANIMATE;
    switch (fc_pose_action(g_eax)) {
    case FC_POSE_HOLD: break;
    case FC_POSE_SPIN: battle_pose_spin(f); break;
    case FC_POSE_CADENCE: phase=battle_pose_cadence(f); break;
    case FC_POSE_SCAN: phase=battle_pose_scan(f); break;
    }
    battle_pose(f,phase);
}
void fc_guest_resume_poseupdate_0(void) { battle_pose(g_esp,POSE_YAW); }
void fc_guest_resume_poseupdate_1(void) { battle_pose(g_esp,POSE_LEVEL); }
void fc_guest_resume_poseupdate_2(void) { battle_pose(g_esp,POSE_TRACK); }
void fc_guest_resume_poseupdate_3(void) { battle_pose(g_esp,POSE_BOUND); }
void fc_guest_resume_poseupdate_4(void) { battle_pose(g_esp,POSE_ANIMATE); }
void fc_guest_resume_poseupdate_5(void) { battle_pose(g_esp+4,POSE_PUBLISH); }

enum FlightPhase {
    FLIGHT_RISE,FLIGHT_PURSUE,FLIGHT_SCRATCH,FLIGHT_VECTOR,FLIGHT_SLOPE,FLIGHT_VERTICAL,
    FLIGHT_PITCH,FLIGHT_BASIS,FLIGHT_PUBLISH,FLIGHT_DONE,FLIGHT_FOLLOW,FLIGHT_HOME,
    FLIGHT_FALL,FLIGHT_TERMINAL
};

/* Both clocks expire strictly below zero, after a wrapping halfword
   store. The search draw sees the flags of the signed reread. */
static uint32_t battle_flight_countdown(uint32_t timer) {
    combat_store16(timer,fc_flight_countdown(combat_half(timer),g_edi));
    return combat_i16(timer);
}

static void battle_flight_search(uint32_t f,uint32_t remaining) {
    fc_frame_cmp16(remaining,0);
    combat_call(0x420763,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    MEM32(f-4)=0;
    MEM32(f-8)=0xffff0000u;
    combat_store16(g_esi+PC_AIRCRAFT_SEARCH_TIMER,fc_flight_search_delay(g_eax));
    g_eax=combat_i16(g_esi+PC_AIRCRAFT_SEARCH_RANGE);
    g_edx=combat_i16(g_esi+PC_AIRCRAFT_SEARCH_VALUE);
    g_ecx=combat_byte(g_esi+PC_AIRCRAFT_SEARCH_MODE);
    MEM32(f-12)=g_eax<<4;
    player_test(0);
    g_eax=combat_byte(g_esi+PC_AIRCRAFT_SEARCH_FIELD);
    MEM32(f-16)=g_ecx;
    MEM32(f-20)=g_edx;
    MEM32(f-24)=g_eax;
    MEM32(f-28)=g_esi;
    combat_call(0x4207a6,FC_ENTRY(fc_guest_selectactor),f-32,7);
    /* Publish the pointer first. A miss leaves the saved ID alone. */
    combat_store(g_esi+PC_AIRCRAFT_TARGET,g_eax);
    if (g_eax) {
        g_ecx=combat_word(g_eax+PC_ACTOR_ID);
        combat_store(g_esi+PC_AIRCRAFT_TARGET_ID,g_ecx);
    }
}

static void battle_flight_retarget(uint32_t f) {
    uint32_t remaining=battle_flight_countdown(g_esi+PC_AIRCRAFT_SEARCH_TIMER);
    if (fc_flight_due(remaining)) battle_flight_search(f,remaining);

    /* Revalidate even a fresh result. On a stale target choose a goal
       before clearing the pointer. The mode change can pick another. */
    g_eax=combat_word(g_esi+PC_AIRCRAFT_TARGET);
    if (g_eax) {
        g_edx=combat_word(g_esi+PC_AIRCRAFT_TARGET_ID);
        g_ecx=combat_word(g_eax+PC_ACTOR_ID);
        if (!fc_cadence_same_generation(g_ecx,g_edx)) {
            player_sub(g_edx,g_ecx);
            COMBAT_INVOKE(f,0x4207d9,FC_ENTRY(fc_guest_homepoint),g_esi);
            combat_store(g_esi+PC_AIRCRAFT_TARGET,0);
        }
    }

    g_eax=fc_frame_low8(g_eax,combat_byte(g_esi+PC_AIRCRAFT_MOVEMENT));
    if (!fc_flight_cycles(g_eax)) return;
    remaining=battle_flight_countdown(g_esi+PC_AIRCRAFT_MOVEMENT_TIMER);
    if (!fc_flight_due(remaining)) return;
    g_eax=fc_frame_low8(g_eax,combat_byte(g_esi+PC_AIRCRAFT_MOVEMENT));
    fc_frame_test8(g_eax,g_eax);
    if ((uint8_t)g_eax==FC_FLIGHT_NORMAL) {
        COMBAT_INVOKE(f,0x420815,FC_ENTRY(fc_guest_homepoint),g_esi);
        combat_store8(g_esi+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_RETURNING);
        g_ebx=fc_frame_low16(g_ebx,combat_half(g_esi+PC_AIRCRAFT_HOME_INTERVAL));
        combat_call(0x42082b,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
        g_ecx=(uint32_t)(int16_t)g_ebx;
    } else {
        combat_store8(g_esi+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_NORMAL);
        g_ebx=fc_frame_low16(g_ebx,combat_half(g_esi+PC_AIRCRAFT_PURSUIT_INTERVAL));
        combat_call(0x42084b,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
        g_edx=(uint32_t)(int16_t)g_ebx;
    }
    g_eax=fc_flight_delay(g_ebx,g_eax);
    combat_store16(g_esi+PC_AIRCRAFT_MOVEMENT_TIMER,g_eax);
}

static void battle_flight_rise(uint32_t f) {
    g_eax=fc_asr32(combat_word(g_esi+PC_AIRCRAFT_SPEED)*g_edi,9);
    g_ecx=g_esi+PC_ACTOR_X;
    g_edi=combat_word(g_esi+PC_ACTOR_Y);
    MEM32(f-4)=g_ecx;
    player_add(g_edi,g_eax);
    g_edi+=g_eax;
    combat_store(g_esi+PC_ACTOR_Y,g_edi);
    combat_call(0x420897,FC_ENTRY(fc_guest_flightheight),f-8,1);
    g_edx=combat_i16(g_esi+PC_ACTOR_MODEL+PC_SHAPE_HEIGHT)<<4;
    g_ecx=combat_word(g_esi+PC_ACTOR_Y)-g_edx-g_eax;
    g_edx=combat_i16(g_esi+PC_AIRCRAFT_HEIGHT)<<4;
    if ((int32_t)g_ecx>(int32_t)g_edx)
        combat_store8(g_esi+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_NORMAL);
    player_test(g_eax=0);
    MEM32(g_ebp-16)=65536;
    MEM32(g_ebp-12)=0;
    MEM32(g_ebp-20)=0;
}

static void battle_flight_destination(uint32_t origin) {
    MEM32(g_ebp-32)=combat_word(origin);
    MEM32(g_ebp-28)=g_ecx=combat_word(origin+4);
    MEM32(g_ebp-24)=g_eax=combat_word(origin+8);
}

static enum FlightPhase battle_flight_pursuit(uint32_t f) {
    g_ebx=fc_frame_low8(g_ebx,combat_byte(g_esi+PC_ACTOR_CLASS));
    if ((uint8_t)g_ebx==FC_CLASS_CAPTAIN) return FLIGHT_FOLLOW;
    g_eax=combat_word(g_esi+PC_ACTOR_X);
    g_edx=combat_word(g_esi+PC_AIRCRAFT_ORIGIN);
    g_ecx=combat_word(g_esi+PC_ACTOR_Z);
    FcFlightAxis x=fc_flight_axis(g_eax,g_edx);
    g_eax=x.distance;
    g_edx=combat_word(g_esi+PC_AIRCRAFT_ORIGIN+8);
    FcFlightAxis z=fc_flight_axis(g_ecx,g_edx);
    g_ecx=z.delta;
    g_edx=combat_i16(g_esi+PC_AIRCRAFT_LIMIT_X);
    player_sub(g_eax,g_edx);
    if (fc_flight_within(x,g_edx)) {
        g_ecx=z.distance;
        g_eax=combat_i16(g_esi+PC_AIRCRAFT_LIMIT_Z);
        player_sub(g_ecx,g_eax);
        if (fc_flight_within(z,g_eax)) return FLIGHT_FOLLOW;
    }
    /* Take the new goal and recheck the class after home selection.
       Preserve this destination in the frame across the return draw. */
    COMBAT_INVOKE(f,0x42092b,FC_ENTRY(fc_guest_homepoint),g_esi);
    g_edx=g_esi+PC_AIRCRAFT_GOAL;
    MEM32(g_ebp-32)=combat_word(g_edx);
    MEM32(g_ebp-28)=g_ecx=combat_word(g_edx+4);
    g_eax=combat_word(g_edx+8);
    g_edx=fc_frame_low8(g_edx,combat_byte(g_esi+PC_ACTOR_CLASS));
    MEM32(g_ebp-24)=g_eax;
    if ((uint8_t)g_edx==FC_CLASS_CAPTAIN) return FLIGHT_VECTOR;
    fc_frame_cmp8(g_edx,FC_CLASS_CAPTAIN);
    combat_store8(g_esi+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_RETURNING);
    combat_call(0x42095b,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    g_eax=fc_flight_outside_delay(g_eax);
    combat_store16(g_esi+PC_AIRCRAFT_MOVEMENT_TIMER,g_eax);
    return FLIGHT_SCRATCH;
}

static void battle_flight_follow(void) {
    g_eax=combat_word(g_esi+PC_AIRCRAFT_TARGET);
    enum FcFlightGoal goal=fc_flight_goal(g_ebx,g_eax!=0);
    if (goal==FC_FLIGHT_TARGET) {
        battle_flight_destination(g_eax+PC_ACTOR_X);
        return;
    }
    g_edx=g_esi+PC_AIRCRAFT_GOAL;
    battle_flight_destination(g_edx);
    if (goal==FC_FLIGHT_STORED_GOAL) return;
    combat_store8(g_esi+PC_AIRCRAFT_MOVEMENT,FC_FLIGHT_RETURNING);
    g_edx=fc_frame_low16(g_edx,combat_half(g_esi+PC_AIRCRAFT_HOME_INTERVAL));
    uint16_t delay=fc_flight_orphan_delay(g_edx);
    g_edi=MEM32(g_ebp+16);
    combat_store16(g_esi+PC_AIRCRAFT_MOVEMENT_TIMER,delay);
}

static void battle_flight_vector(uint32_t f) {
    g_edx=MEM32(g_ebp-32);
    MEM32(f-4)=g_ebx=g_esi+PC_ACTOR_X;
    MEM32(g_ebp-20)=g_edx-combat_word(g_ebx);
    g_edx=combat_word(g_esi+PC_ACTOR_Y);
    MEM32(g_ebp-16)=g_ecx-g_edx;
    g_ecx=combat_word(g_esi+PC_ACTOR_Z);
    player_sub(g_eax,g_ecx);
    MEM32(g_ebp-12)=g_eax-g_ecx;
    MEM32(f-8)=g_eax=g_ebp-32;
    combat_call(0x420997,FC_ENTRY(fc_guest_ground_separation),f-12,2);
    g_edx=fc_frame_low8(g_edx,combat_byte(g_esi+PC_ACTOR_CLASS));
    if ((uint8_t)g_edx!=FC_CLASS_CAPTAIN) {
        g_ecx=fc_frame_low16(g_ecx,combat_half(g_esi+PC_AIRCRAFT_RETREAT_TIMER));
        if ((int16_t)g_ecx>0) combat_store16(g_esi+PC_AIRCRAFT_RETREAT_TIMER,g_ecx-g_edi);
    }
    g_ecx=combat_i16(g_esi+PC_AIRCRAFT_PROXIMITY);
    g_eax=fc_asr32(g_eax,4);
    int retreat=(int32_t)g_eax<(int32_t)g_ecx;
    if (!retreat) {
        uint32_t delay=combat_i16(g_esi+PC_AIRCRAFT_RETREAT_TIMER);
        fc_frame_cmp16(delay,0);
        retreat=(int32_t)delay>0;
    }
    if (retreat) {
        MEM32(g_ebp-20)=0u-MEM32(g_ebp-20);
        MEM32(g_ebp-16)=g_ecx=0u-MEM32(g_ebp-16);
        MEM32(g_ebp-12)=g_eax=0u-MEM32(g_ebp-12);
        fc_frame_cmp8(g_edx,FC_CLASS_CAPTAIN);
        if ((uint8_t)g_edx!=FC_CLASS_CAPTAIN) {
            uint32_t delay=combat_i16(g_esi+PC_AIRCRAFT_RETREAT_TIMER);
            fc_frame_cmp16(delay,0);
            if ((int32_t)delay<=0) {
                combat_call(0x4209fb,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
                player_add(g_eax&127,150);
                g_eax=(g_eax&127)+150;
                combat_store16(g_esi+PC_AIRCRAFT_RETREAT_TIMER,g_eax);
            }
        }
    }
    g_ecx=g_ebp-20;
    MEM32(g_ebp-16)=0;
    COMBAT_INVOKE(f,0x420a1a,FC_ENTRY(fc_guest_capvector),g_ecx);
    g_edi=battle_shift_right(combat_i16(g_esi+PC_AIRCRAFT_STEERING)*MEM32(g_ebp+16),3);
    COMBAT_INVOKE(f,0x420a31,FC_ENTRY(fc_guest_flightheight),g_ebx);
    g_edx=combat_i16(g_esi+PC_ACTOR_MODEL+PC_SHAPE_HEIGHT)<<4;
    g_ebx=g_eax;
    g_eax=g_ebp-20;
    player_add(g_ebx,g_edx);
    g_ebx+=g_edx;
    COMBAT_INVOKE(f,0x420a49,FC_ENTRY(fc_guest_scale_xyz),g_edi,g_eax);
}

/* Keep the two interval coefficients distinct. The corresponding stores
   to the working pair are reversed above the preferred height. */
static enum FlightPhase battle_flight_height(void) {
    g_eax=(combat_i16(g_esi+PC_AIRCRAFT_HEIGHT)<<4)+g_ebx;
    g_ecx=combat_word(g_esi+PC_ACTOR_Y);
    if ((int32_t)g_ecx<(int32_t)g_eax) {
        g_edx=(combat_i16(g_esi+PC_AIRCRAFT_LOWER)<<4)+g_ebx;
        if ((int32_t)g_ecx<=(int32_t)g_edx) {
            g_eax=0x1800;
            return FLIGHT_VERTICAL;
        }
        MEM32(g_ebp-4)=combat_word(g_esi+PC_AIRCRAFT_LOWER_SCALE);
        MEM32(g_ebp-8)=g_eax-g_ecx;
    } else {
        g_edx=(combat_i16(g_esi+PC_AIRCRAFT_UPPER)<<4)+g_ebx;
        if ((int32_t)g_ecx>=(int32_t)g_edx) {
            g_eax=0xffffe800u;
            return FLIGHT_VERTICAL;
        }
        MEM32(g_ebp-8)=combat_word(g_esi+PC_AIRCRAFT_UPPER_SCALE);
        MEM32(g_ebp-4)=g_eax-g_ecx;
    }
    g_eax=fc_fixed16(MEM32(g_ebp-4),MEM32(g_ebp-8));
    return FLIGHT_SLOPE;
}

static void battle_flight_steer(uint32_t f) {
    uint32_t mask=(int32_t)fc_magnitude32(g_eax)<=512?0:UINT32_MAX;
    fc_frame_test32(mask,g_eax);
    g_ecx=mask&g_eax;
    g_edx=g_ebp-20;
    g_eax=g_esi+PC_AIRCRAFT_BANK;
    MEM32(f-4)=g_eax;
    MEM32(f-8)=g_edx;
    MEM32(g_ebp-16)=g_ecx;
    combat_call(0x420aff,FC_ENTRY(fc_guest_smooth_vector_history),f-12,2);
    g_ecx=combat_word(g_esi+PC_AIRCRAFT_BANK+4);
    MEM32(f-4)=g_edi=g_esi+PC_AIRCRAFT_DIRECTION;
    g_edx=MEM32(g_ebp-16);
    g_ecx-=(uint32_t)((int32_t)g_ecx/4);
    g_eax=MEM32(g_ebp-20);
    combat_store(g_esi+PC_AIRCRAFT_BANK+4,g_ecx);
    g_ecx=combat_word(g_edi)+g_eax;
    g_eax=MEM32(g_ebp-12);
    combat_store(g_edi,g_ecx);
    g_ecx=combat_word(g_esi+PC_AIRCRAFT_DIRECTION+4)+g_edx;
    g_edx=combat_word(g_esi+PC_AIRCRAFT_DIRECTION+8)+g_eax;
    combat_store(g_esi+PC_AIRCRAFT_DIRECTION+8,g_edx);
    g_edx=(g_ecx>>31)*7;
    g_eax=(uint32_t)((int32_t)g_ecx/8);
    player_sub(g_ecx,g_eax);
    g_ecx-=g_eax;
    combat_store(g_esi+PC_AIRCRAFT_DIRECTION+4,g_ecx);
    combat_call(0x420b56,FC_ENTRY(fc_guest_capvector),f-8,1);
    g_eax=combat_word(g_esi+PC_AIRCRAFT_DIRECTION+4);
    player_sub(g_eax,0xffff8000u);
    if ((int32_t)g_eax<-32768) g_eax=0xffff8000u;
    else {
        player_sub(g_eax,32768);
        if ((int32_t)g_eax>32768) g_eax=32768;
    }
}

static void battle_flight_integrate(uint32_t f) {
    MEM32(f-4)=g_edi;
    combat_store(g_esi+PC_AIRCRAFT_DIRECTION+4,g_eax);
    combat_call(0x420b7f,FC_ENTRY(fc_guest_normalize),f-8,1);
    uint32_t previous_up_y=combat_word(g_esi+PC_AIRCRAFT_UP_Y);
    uint32_t speed=combat_word(g_esi+PC_AIRCRAFT_SPEED);
    g_ecx=MEM32(g_ebp+16);
    uint32_t advance=fc_flight_cruise(previous_up_y,speed,g_ecx);
    MEM32(g_ebp+16)=advance;
    MEM32(g_ebp-8)=g_eax=combat_word(g_edi);
    g_edx=combat_word(g_esi+PC_ACTOR_X)+fc_fixed16(g_eax,advance);
    combat_store(g_esi+PC_ACTOR_X,g_edx);
    MEM32(g_ebp-8)=g_edx=combat_word(g_esi+PC_AIRCRAFT_DIRECTION+4);
    g_edi=combat_word(g_esi+PC_ACTOR_Y)+fc_fixed16(g_edx,advance);
    g_eax=combat_word(g_esi+PC_AIRCRAFT_DIRECTION+8);
    combat_store(g_esi+PC_ACTOR_Y,g_edi);
    MEM32(g_ebp-8)=g_eax;
    g_edx=combat_word(g_esi+PC_ACTOR_Z)+fc_fixed16(g_eax,advance);
    g_eax=combat_word(g_esi+PC_ACTOR_Y);
    combat_store(g_esi+PC_ACTOR_Z,g_edx);
    if ((int32_t)g_eax<(int32_t)g_ebx) combat_store(g_esi+PC_ACTOR_Y,g_ebx);
    /* Service the weapon after travel, before the next pose is published. */
    if (combat_byte(g_esi+PC_ACTOR_CLASS)==FC_CLASS_CAPTAIN ||
        combat_byte(g_esi+PC_AIRCRAFT_MOVEMENT)==FC_FLIGHT_NORMAL) {
        g_edx=combat_word(g_esi+PC_AIRCRAFT_CADENCE+PC_CADENCE_CONFIG);
        g_eax=g_esi+PC_AIRCRAFT_CADENCE;
        if (g_edx) {
            player_test(g_edx);
            COMBAT_INVOKE(f,0x420c59,FC_ENTRY(fc_guest_cadenceupdate),g_eax,g_ecx,g_esi,0,1);
        }
    }
    g_eax=combat_word(g_esi+PC_AIRCRAFT_BANK+4);
    g_ecx=combat_word(g_esi+PC_AIRCRAFT_BANK);
    g_edx=combat_word(g_esi+PC_AIRCRAFT_BANK+8);
    player_add(g_eax,0x2000);
    MEM32(g_ebp-20)=g_ecx;
    MEM32(g_ebp-12)=g_edx;
    MEM32(g_ebp-16)=g_eax+=0x2000;
}

static void battle_flight_publish(uint32_t f) {
    combat_call(0x420c8d,FC_ENTRY(fc_guest_forward_up),f-16,3);
    g_ecx=MEM32(g_ebp+12);
    g_eax=combat_i16(g_esi+PC_ACTOR_MODEL+PC_SHAPE_FRAME);
    MEM32(f-4)=g_esi+PC_ACTOR_BOUND_CENTER;
    g_edx=combat_word(g_ecx);
    g_eax=battle_shift_left(g_eax,4);
    g_ecx=combat_word(g_edx+0x34);
    MEM32(f-8)=g_edx=g_eax+g_ecx+8;
    MEM32(f-12)=g_edi;
    combat_call(0x420cae,FC_ENTRY(fc_guest_model_point),f-16,3);
}

static void battle_flight_landing(uint32_t f) {
    g_ecx=combat_word(PC_SESSION);
    uint16_t level=combat_half(g_ecx+PC_SESSION_LEVEL);
    g_eax=fc_frame_low16(g_eax,fc_flight_landing_periods(level));
    g_ecx=fc_frame_low16(g_ecx,combat_half(g_esi+PC_ACTOR_MAX_HEALTH));
    combat_store16(g_esi+PC_ACTOR_HEALTH,g_ecx);
    g_ecx=fc_frame_low8(g_ecx,combat_byte(g_esi+PC_ACTOR_BANDS));
    combat_store16(g_esi+PC_AIRCRAFT_RESET_TIMER,fc_flight_landing_delay(level));
    g_edx=combat_word(g_esi+PC_ACTOR_FLAGS)|0x35;
    combat_store(g_esi+PC_ACTOR_FLAGS,g_edx);
    g_eax=g_edx;
    if ((uint8_t)g_ecx && !(g_eax&0x40000)) {
        fc_frame_test32(g_eax,0x40000);
        COMBAT_INVOKE(f,0x420dce,FC_ENTRY(fc_guest_healthrefresh),g_esi,0);
    }
    g_edx=fc_frame_low8(g_edx,(combat_byte(g_esi+PC_ACTOR_DAMAGE_KIND)>>3)&30);
    g_ecx=fc_frame_low8(g_ecx,combat_byte(g_esi+PC_ACTOR_BANDS));
    fc_frame_test16(0,0);
    g_eax=fc_frame_low16(g_eax,(uint8_t)g_edx);
    MEM32(f-4)=2;
    MEM32(f-8)=g_eax;
    MEM32(f-12)=0;
    MEM32(f-16)=g_esi;
    MEM32(f-20)=g_ecx;
    combat_store16(g_esi+PC_ACTOR_HEALTH,65535);
    combat_call(0x420df4,FC_ENTRY(fc_guest_impactrequest),f-24,5);
    g_eax=combat_word(g_esi+PC_ACTOR_CAPTAIN_STATE);
    g_ecx=combat_word(g_eax+0x48);
    if (!g_ecx) {
        g_edx=combat_word(PC_MISSION_CLOCK);
        combat_store(g_eax+0x48,g_edx);
    }
    g_eax=combat_word(g_esi+PC_ACTOR_CAPTAIN_STATE);
    combat_store16(g_eax+0x3e,combat_half(g_eax+0x3e)+1);
    g_eax=combat_word(g_esi+PC_ACTOR_KILLER);
    if (g_eax) {
        fc_frame_test32(g_eax,0x3fffffff);
        g_eax&=0x3fffffff;
        COMBAT_INVOKE(f,0x420e2c,FC_ENTRY(fc_guest_find_actor_by_id),g_eax);
        if (g_eax) {
            g_ecx=combat_word(PC_PLAYER_ACTORS);
            if (g_ecx) {
                g_eax=combat_half(g_eax+PC_ACTOR_NUMBER)&0x3fff;
                if (g_eax==combat_half(g_ecx+PC_ACTOR_NUMBER)) {
                    g_eax=combat_word(g_ecx+PC_ACTOR_PLAYER);
                    combat_store16(g_eax+0x14,combat_half(g_eax+0x14)+1);
                }
            }
        }
    }
    g_eax=combat_word(g_esi+0x98);
    if (g_eax) {
        player_test(g_eax);
        COMBAT_INVOKE(f,0x420e6b,FC_ENTRY(fc_guest_mission_expression),g_eax,0,UINT32_MAX,g_esi);
    }
}

static enum FlightPhase battle_flight_fall(uint32_t f) {
    g_eax=g_esi+PC_ACTOR_X;
    COMBAT_INVOKE(f,0x420d66,FC_ENTRY(fc_guest_floorquery),g_eax,0,0,0);
    g_edx=fc_asr32(combat_word(g_esi+PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS),1)+g_eax;
    g_eax=combat_word(g_esi+PC_ACTOR_Y);
    player_sub(g_eax,g_edx);
    if ((int32_t)g_eax<=(int32_t)g_edx) {
        if (combat_byte(g_esi+PC_ACTOR_CLASS)==FC_CLASS_CAPTAIN) battle_flight_landing(f);
        combat_store8(g_esi+PC_AIRCRAFT_MOVEMENT,FC_AIRCRAFT_WAIT_RESET);
        return FLIGHT_DONE;
    }
    g_ebx=g_esi+PC_AIRCRAFT_BANK;
    g_edi=g_esi+PC_AIRCRAFT_GOAL;
    COMBAT_INVOKE(f,0x420e97,FC_ENTRY(fc_guest_advance_coarse),g_ebx,g_edi,0xfffffc00u,g_ebx);
    combat_call(0x420e9f,FC_ENTRY(fc_guest_rng_draw_primary),f-4,0);
    g_edx=combat_word(g_esi+PC_AIRCRAFT_BANK+4);
    g_ecx=(3u-(g_eax&15))<<9;
    MEM32(f-4)=g_edi;
    MEM32(f-8)=g_eax=MEM32(g_ebp+16)<<8;
    player_add(g_edx,g_ecx);
    g_edx+=g_ecx;
    MEM32(f-12)=g_ebx;
    MEM32(f-16)=g_edi;
    combat_store(g_esi+PC_AIRCRAFT_BANK+4,g_edx);
    MEM32(g_ebp+16)=g_eax;
    combat_call(0x420ecc,FC_ENTRY(fc_guest_advance_coarse),f-20,4);
    g_edx=MEM32(g_ebp+16);
    g_eax=g_esi+PC_ACTOR_X;
    COMBAT_INVOKE(f,0x420ede,FC_ENTRY(fc_guest_advance_coarse),g_eax,g_edi,g_edx,g_eax);
    g_ebx=g_esi+PC_AIRCRAFT_DIRECTION;
    g_edx=combat_word(g_esi+PC_ACTOR_BASIS+12);
    MEM32(f-4)=g_ebx;
    MEM32(g_ebp-20)=g_edx;
    g_edx=g_ebx;
    g_eax=combat_word(g_esi+PC_AIRCRAFT_UP_Y);
    player_add(g_eax,0x2000);
    g_ecx=combat_word(g_esi+PC_ACTOR_BASIS+20);
    MEM32(g_ebp-16)=g_eax+0x2000;
    g_eax=combat_word(g_edi);
    MEM32(g_ebp-12)=g_ecx;
    g_ecx=combat_word(g_edi+4);
    combat_store(g_edx,g_eax);
    g_eax=combat_word(g_edi+8);
    combat_store(g_edx+4,g_ecx);
    combat_store(g_edx+8,g_eax);
    combat_call(0x420f17,FC_ENTRY(fc_guest_normalize),f-8,1);
    MEM32(f-4)=g_edi=g_esi+PC_ACTOR_BASIS;
    MEM32(f-8)=g_ecx=g_ebp-20;
    MEM32(f-12)=g_ebx;
    return FLIGHT_PUBLISH;
}

static void battle_flight(uint32_t f,enum FlightPhase phase) {
    if (phase==FLIGHT_TERMINAL) {
        /* In state five only the captain waits for a reset command. */
        if (combat_byte(g_esi+PC_ACTOR_CLASS)!=FC_CLASS_CAPTAIN)
            combat_store16(g_esi+PC_ACTOR_HEALTH,65535);
        phase=FLIGHT_DONE;
    }
    if (phase==FLIGHT_FALL) phase=battle_flight_fall(f);
    if (phase==FLIGHT_RISE) {
        battle_flight_rise(f);
        phase=FLIGHT_BASIS;
    }
    if (phase==FLIGHT_PURSUE) phase=battle_flight_pursuit(f);
    if (phase==FLIGHT_FOLLOW || phase==FLIGHT_HOME) {
        if (phase==FLIGHT_FOLLOW) battle_flight_follow();
        else battle_flight_destination(g_esi+PC_AIRCRAFT_GOAL);
        phase=FLIGHT_VECTOR;
    }
    if (phase==FLIGHT_SCRATCH) {
        /* State two uses the destination already present in the frame. */
        g_eax=MEM32(g_ebp-24);
        g_ecx=MEM32(g_ebp-28);
        phase=FLIGHT_VECTOR;
    }
    if (phase==FLIGHT_VECTOR) {
        battle_flight_vector(f);
        phase=battle_flight_height();
    }
    if (phase==FLIGHT_SLOPE) {
        g_eax=fc_asr32(3*g_eax<<11,16);
        phase=FLIGHT_VERTICAL;
    }
    if (phase==FLIGHT_VERTICAL) {
        battle_flight_steer(f);
        phase=FLIGHT_PITCH;
    }
    if (phase==FLIGHT_PITCH) {
        battle_flight_integrate(f);
        phase=FLIGHT_BASIS;
    }
    if (phase==FLIGHT_BASIS) {
        MEM32(f-4)=g_edi=g_esi+PC_ACTOR_BASIS;
        MEM32(f-8)=g_eax=g_ebp-20;
        MEM32(f-12)=g_ecx=g_esi+PC_AIRCRAFT_DIRECTION;
        phase=FLIGHT_PUBLISH;
    }
    if (phase==FLIGHT_PUBLISH) battle_flight_publish(f);
    player_test(g_eax=0);
    battle_return_frame(f);
}

void fc_guest_flightstep(void) {
    uint32_t f=g_esp-48;
    battle_save_frame(g_esp,32);
    g_esi=MEM32(g_ebp+12);
    g_eax=combat_word(g_esi+PC_ACTOR_MODEL);
    MEM32(g_ebp+12)=g_ebx=g_esi+PC_ACTOR_MODEL;
    g_ecx=combat_word(g_eax+16);
    g_edi=MEM32(g_ebp+16);
    if (g_ecx) {
        player_test(g_ecx);
        g_ecx=g_esi+PC_AIRCRAFT_ANIMATION;
        COMBAT_INVOKE(f,0x42072a,FC_ENTRY(fc_guest_clip_step),g_esi,g_ecx,g_edi,0);
        g_edx=combat_i16(g_esi+PC_AIRCRAFT_ANIM_FRAME);
        COMBAT_INVOKE(f,0x42073b,FC_ENTRY(fc_guest_frame_bounds),g_ebx,g_edx);
    }
    if (combat_byte(g_esi+PC_ACTOR_CLASS)!=FC_CLASS_CAPTAIN) battle_flight_retarget(f);
    g_eax=combat_byte(g_esi+PC_AIRCRAFT_MOVEMENT);
    player_sub(g_eax,FC_AIRCRAFT_WAIT_RESET);
    static const enum FlightPhase modes[]={
        [FC_FLIGHT_NORMAL]=FLIGHT_PURSUE, [FC_FLIGHT_RETURNING]=FLIGHT_HOME,
        [FC_AIRCRAFT_MODE_2]=FLIGHT_SCRATCH, [FC_AIRCRAFT_FALLING]=FLIGHT_FALL,
        [FC_AIRCRAFT_RISING]=FLIGHT_RISE, [FC_AIRCRAFT_WAIT_RESET]=FLIGHT_TERMINAL
    };
    if (g_eax<=FC_AIRCRAFT_WAIT_RESET) FC_SWITCH(0x420f48+4*g_eax);
    battle_flight(f,g_eax<=FC_AIRCRAFT_WAIT_RESET?modes[g_eax]:FLIGHT_SCRATCH);
}
void fc_guest_resume_flightstep_0(void) { battle_flight(g_esp,FLIGHT_RISE); }
void fc_guest_resume_flightstep_1(void) { battle_flight(g_esp,FLIGHT_PURSUE); }
void fc_guest_resume_flightstep_2(void) { battle_flight(g_esp,FLIGHT_SCRATCH); }
void fc_guest_resume_flightstep_3(void) { battle_flight(g_esp,FLIGHT_VECTOR); }
void fc_guest_resume_flightstep_4(void) { battle_flight(g_esp,FLIGHT_SLOPE); }
void fc_guest_resume_flightstep_5(void) { battle_flight(g_esp,FLIGHT_VERTICAL); }
void fc_guest_resume_flightstep_6(void) { battle_flight(g_esp,FLIGHT_PITCH); }
void fc_guest_resume_flightstep_7(void) { battle_flight(g_esp,FLIGHT_BASIS); }
void fc_guest_resume_flightstep_8(void) { battle_flight(g_esp+12,FLIGHT_PUBLISH); }
void fc_guest_resume_flightstep_9(void) { battle_flight(g_esp,FLIGHT_DONE); }
void fc_guest_resume_flightstep_10(void) { battle_flight(g_esp,FLIGHT_FOLLOW); }
void fc_guest_resume_flightstep_11(void) { battle_flight(g_esp,FLIGHT_HOME); }
void fc_guest_resume_flightstep_12(void) { battle_flight(g_esp,FLIGHT_FALL); }
void fc_guest_resume_flightstep_13(void) { battle_flight(g_esp,FLIGHT_TERMINAL); }

#include "rewrite_force_layout.h"
#include "gameplay/player/native_form.h"

/* This clock runs even when command 110 has disabled the field. Wrap
   before testing the signed timer. Zero still belongs to this interval,
   and expiry starts a full new interval without carrying excess time. */
static void battle_force_clock(void) {
    g_eax=fc_frame_low8(g_eax,combat_byte(g_esi+PC_FORCE_FLAGS));
    g_edi=0;
    if (!(g_eax&PC_FORCE_ALTERNATE)) return;
    g_ecx=fc_frame_low16(g_ecx,MEM16(g_ebp+12));
    combat_store16(g_esi+PC_FORCE_TIMER,combat_half(g_esi+PC_FORCE_TIMER)-g_ecx);
    if ((int32_t)combat_i16(g_esi+PC_FORCE_TIMER)>=0) return;
    g_eax^=PC_FORCE_ON;
    combat_store8(g_esi+PC_FORCE_FLAGS,g_eax);
    g_eax=fc_frame_low8(g_eax,g_eax&PC_FORCE_ON);
    uint32_t interval=(g_eax&PC_FORCE_ON)?PC_FORCE_ON_TIME:PC_FORCE_OFF_TIME;
    g_ecx=combat_i16(g_esi+interval);
    combat_store16(g_esi+PC_FORCE_TIMER,g_ecx);
    if (g_eax&PC_FORCE_ON) {
        for (unsigned i=0;i<PC_FORCE_VECTORS;i++) {
            uint32_t history=pc_force_history(g_esi,i);
            combat_store(history,0);
            combat_store(history+4,0);
            combat_store(history+8,0);
        }
        g_eax=g_esi+PC_FORCE_ON_TIME;
        g_ecx=0;
    }
}

/* Each player uses two vectors in the saved frame. At EBP-48 is
   field minus player. EBP-36 holds the direction, then the scaled
   request. A failed hover-blend test leaves the separation words
   untouched for the positive-gain clamp. */
static int battle_force_separation(void) {
    g_eax=0;
    MEM32(g_ebp-20)=g_edx=combat_word(MEM32(g_ebp-12));
    player_sub(g_edx,0);
    if (!g_edx) return 0;
    if (combat_byte(g_esi+PC_FORCE_FLAGS)&PC_FORCE_REQUIRE_HOVER_BLEND) {
        g_ecx=combat_word(g_edx+PC_ACTOR_PLAYER);
        uint32_t blend=combat_word(g_ecx+PC_PLAYER_FORM_BLEND);
        player_sub(blend,FC_FORM_UNIT);
        if (blend!=FC_FORM_UNIT) return 0;
    }
    g_eax=combat_word(g_esi+PC_ACTOR_X);
    g_eax-=combat_word(g_edx+PC_ACTOR_X);
    g_ecx=combat_word(g_esi+PC_ACTOR_Z);
    MEM32(g_ebp-48)=g_eax;
    g_ecx-=combat_word(g_edx+PC_ACTOR_Z);
    int vertical=combat_byte(g_esi+PC_FORCE_FLAGS)&PC_FORCE_INCLUDE_Y;
    MEM32(g_ebp-40)=g_ecx;
    if (vertical) {
        g_edi=MEM32(g_ebp-20);
        g_edx=combat_word(g_esi+PC_ACTOR_Y);
        g_edx-=combat_word(g_edi+PC_ACTOR_Y);
        g_edi=MEM32(g_ebp+8);
        MEM32(g_ebp-44)=g_edx;
    } else MEM32(g_ebp-44)=0;
    return 1;
}

/* The radial mode normalizes a 16.16 vector. For lengths up to three
   a positive gain requests zero. Otherwise use a fixed X/Y diagonal. */
static void battle_force_radial(uint32_t f) {
    g_eax=g_ebp-48;
    g_edx=0;
    player_flags(FK_DEC,1,1,0);
    COMBAT_INVOKE(f,0x4269a7,FC_ENTRY(fc_guest_length),g_eax);
    MEM32(g_ebp+8)=g_edi=g_eax;
    if ((int32_t)g_edi<=3) {
        g_eax=0;
        uint32_t diagonal=0;
        if ((int32_t)combat_i16(g_esi+PC_FORCE_GAIN)<=0) diagonal=g_ecx=65536;
        MEM32(g_ebp-36)=diagonal;
        MEM32(g_ebp-32)=diagonal;
        MEM32(g_ebp-28)=0;
        return;
    }
    g_ecx=g_edi>>1;
    uint32_t norm=0x80000000u/g_ecx;
    MEM32(g_ebp-8)=norm;
    MEM32(g_ebp-28)=fc_fixed16(norm,MEM32(g_ebp-40));
    MEM32(g_ebp-36)=fc_fixed16(norm,MEM32(g_ebp-48));
    MEM32(g_ebp-32)=fc_fixed16(norm,MEM32(g_ebp-44));
}

static void battle_force_shape(uint32_t f) {
    uint32_t shape=combat_byte(g_esi+PC_FORCE_SHAPE);
    if (shape==PC_FORCE_RADIAL) {
        battle_force_radial(f);
        return;
    }
    /* Both strip limits admit equality after the four-bit shift.
       Check the transverse offset here and the axial distance in
       battle_force_range. Unknown shapes retain the live values. */
    if (shape!=PC_FORCE_ALONG_Z && shape!=PC_FORCE_ALONG_X) return;
    int along_x=shape==PC_FORCE_ALONG_X;
    uint32_t side=along_x?g_ecx:g_eax;
    uint32_t axis=along_x?g_eax:g_ecx;
    uint32_t limit=combat_i16(g_esi+PC_FORCE_RADIUS);
    uint32_t transverse=fc_asr32(fc_magnitude32(side),4);
    if ((int32_t)transverse>(int32_t)limit) {
        if (along_x) g_ecx=transverse;
        MEM32(g_ebp+8)=g_edi=0x40000000;
        return;
    }
    if (along_x) g_ecx=0;
    MEM32(g_ebp+8)=g_edi=fc_magnitude32(axis);
    uint32_t sign=(int32_t)axis>0?65536:0xffff0000u;
    MEM32(g_ebp-36)=along_x?sign:0;
    MEM32(g_ebp-32)=0;
    MEM32(g_ebp-28)=along_x?0:sign;
}

static void battle_force_weight(enum FcForceCurve curve) {
    uint32_t scale=0;
    if (curve!=FC_FORCE_FLAT) MEM32(g_ebp-8)=scale=combat_word(g_esi+PC_FORCE_SCALE);
    MEM32(g_ebp-4)=fc_force_curve(curve,scale,MEM32(g_ebp+8));
}

static void battle_force_scale(uint32_t f) {
    MEM32(g_ebp-8)=g_ecx=combat_i16(g_esi+PC_FORCE_GAIN);
    uint32_t strength=fc_fixed16(g_ecx,MEM32(g_ebp-4));
    g_edx=g_ebp-36;
    g_eax=battle_shift_right(strength*MEM32(g_ebp+12),4);
    MEM32(f-4)=g_edx;
    MEM32(f-8)=g_eax;
    MEM32(g_ebp-4)=g_eax;
    combat_call(0x426b36,FC_ENTRY(fc_guest_scale_xyz),f-12,2);
}

static void battle_force_range(uint32_t f) {
    g_eax=combat_i16(g_esi+PC_FORCE_RADIUS);
    g_edx=fc_asr32(g_edi,4);
    if ((int32_t)g_edx>(int32_t)g_eax) {
        player_test(g_eax=0);
        MEM32(g_ebp-36)=0;
        MEM32(g_ebp-32)=0;
        MEM32(g_ebp-28)=0;
        return;
    }
    /* An unknown curve reuses the caller's or prior player's stack word. */
    g_eax=combat_byte(g_esi+PC_FORCE_CURVE);
    if (g_eax<=FC_FORCE_RISE_SQUARED) {
        FC_SWITCH(0x426cc0+4*g_eax);
        battle_force_weight((enum FcForceCurve)g_eax);
    }
    battle_force_scale(f);
}

static void battle_force_zero_request(void) {
    /* The failed gate clears Z first, unlike an out-of-range request. */
    MEM32(g_ebp-28)=g_eax;
    MEM32(g_ebp-32)=g_eax;
    MEM32(g_ebp-36)=g_eax;
}

static void battle_force_request(uint32_t f) {
    if (!battle_force_separation()) {
        battle_force_zero_request();
        return;
    }
    battle_force_shape(f);
    battle_force_range(f);
}

static void battle_force_clamp(void) {
    uint32_t z=combat_word(g_ebx+8);
    if (fc_force_overshoot(z,MEM32(g_ebp-40))) combat_store(g_ebx+8,MEM32(g_ebp-40));
    uint32_t x=combat_word(g_ebx);
    if (fc_force_overshoot(x,MEM32(g_ebp-48))) combat_store(g_ebx,MEM32(g_ebp-48));
    uint32_t y=MEM32(g_ebp-44);
    uint32_t vy=combat_word(g_ebx+4);
    MEM32(g_ebp-4)=vy;
    g_ebx=MEM32(g_ebp-16);
    if (fc_force_overshoot(vy,y)) combat_store(g_ebx+4,y);
    g_edi=MEM32(g_ebp+8);
}

/* Even a zero request goes through fc_guest_smooth_vector_history.
   After smoothing and any clamp, add X, Z and optionally Y to the
   pending movement read by consume_displacement in the form update. */
static void battle_force_add(uint32_t f) {
    g_eax=g_ebp-36;
    COMBAT_INVOKE(f,0x426b4e,FC_ENTRY(fc_guest_smooth_vector_history),g_eax,g_ebx);
    if ((int32_t)combat_i16(g_esi+PC_FORCE_GAIN)>0) battle_force_clamp();
    g_ecx=MEM32(g_ebp-20);
    g_edx=combat_word(g_ebx);
    g_eax=combat_word(g_ecx+PC_ACTOR_PLAYER);
    combat_store(g_eax+PC_PLAYER_DISPLACEMENT_X,combat_word(g_eax+PC_PLAYER_DISPLACEMENT_X)+g_edx);
    g_eax=combat_word(g_ecx+PC_ACTOR_PLAYER);
    g_edx=combat_word(g_ebx+8);
    combat_store(g_eax+PC_PLAYER_DISPLACEMENT_Z,combat_word(g_eax+PC_PLAYER_DISPLACEMENT_Z)+g_edx);
    g_eax=fc_frame_low8(g_eax,combat_byte(g_esi+PC_FORCE_FLAGS));
    if (g_eax&PC_FORCE_INCLUDE_Y) {
        g_ecx=combat_word(g_ecx+PC_ACTOR_PLAYER);
        g_eax=combat_word(g_ebx+4);
        combat_store(g_ecx+PC_PLAYER_DISPLACEMENT_Y,combat_word(g_ecx+PC_PLAYER_DISPLACEMENT_Y)+g_eax);
    }
    g_edx=MEM32(g_ebp-12)-4;
    g_eax=MEM32(g_ebp-24)-1;
    g_ebx-=PC_FORCE_VECTOR_BYTES;
    MEM32(g_ebp-12)=g_edx;
    MEM32(g_ebp-16)=g_ebx;
    MEM32(g_ebp-24)=g_eax;
}

/* The route can advance and refresh bounds even on an inactive tick.
   Ordinary calls reach this point with EDI zero. Preserve it on resume. */
static void battle_force_route(uint32_t f) {
    g_edx=combat_word(g_esi+PC_FORCE_ROUTE+PC_ROUTE_GRAPH);
    g_ecx=g_esi+PC_FORCE_ROUTE;
    g_eax=0;
    player_sub(g_edx,g_edi);
    if (g_edx!=g_edi) {
        g_eax=MEM32(g_ebp+12);
        COMBAT_INVOKE(f,0x426c69,FC_ENTRY(fc_guest_routebranch),g_ecx,g_eax,g_esi);
    }
    player_sub(g_eax,g_edi);
    if (g_eax==g_edi) return;
    g_eax=combat_word(g_esi+PC_ACTOR_MODEL);
    player_sub(g_eax,g_edi);
    if (g_eax!=g_edi) {
        g_edx=combat_i16(g_esi+PC_ACTOR_MODEL+PC_SHAPE_FRAME)<<PC_BOX_POSE_SHIFT;
        g_eax=combat_word(g_eax+PC_MODEL_CONTACT_BOXES);
        MEM32(f-4)=g_esi+PC_ACTOR_BOUND_CENTER;
        player_add(g_esi,PC_ACTOR_BASIS);
        g_esi+=PC_ACTOR_BASIS;
        MEM32(f-8)=g_ecx=g_edx+g_eax+PC_BOX_FIRST;
        MEM32(f-12)=g_esi;
        combat_call(0x426c93,FC_ENTRY(fc_guest_model_point),f-16,3);
    } else {
        g_edx=g_esi+PC_ACTOR_X;
        player_add(g_esi,PC_ACTOR_BOUND_CENTER);
        g_esi+=PC_ACTOR_BOUND_CENTER;
        g_eax=combat_word(g_edx);
        combat_store(g_esi,g_eax);
        g_ecx=combat_word(g_edx+4);
        combat_store(g_esi+4,g_ecx);
        g_edx=combat_word(g_edx+8);
        combat_store(g_esi+8,g_edx);
    }
}

static void battle_force_finish(uint32_t f) {
    battle_force_route(f);
    battle_return_frame(f);
}

/* Resume points can supply the first request. All subsequent players
   run the complete calculation in descending slot order. */
enum ForceRequest { FORCE_NEED_REQUEST, FORCE_HAVE_REQUEST };

static void battle_force_players(uint32_t f,enum ForceRequest first) {
    do {
        if (first==FORCE_NEED_REQUEST) battle_force_request(f);
        battle_force_add(f);
        first=FORCE_NEED_REQUEST;
    } while (g_eax);
    g_edi=0;
    battle_force_finish(f);
}

void fc_guest_forceupdate(void) {
    uint32_t f=g_esp-64;
    battle_save_frame(g_esp,48);
    g_esi=MEM32(g_ebp+8);
    g_eax=fc_frame_low8(g_eax,combat_byte(g_esi+PC_ACTOR_INBOX));
    if ((uint8_t)g_eax) {
        fc_frame_test8(g_eax,g_eax);
        COMBAT_INVOKE(f,0x4267c4,FC_ENTRY(fc_guest_forcecommands),g_esi);
    }
    battle_force_clock();
    g_edx=fc_frame_low8(g_edx,combat_byte(g_esi+PC_FORCE_FLAGS)&PC_FORCE_ACTIVE_MASK);
    g_eax=fc_frame_low8(g_eax,combat_byte(g_esi+PC_FORCE_CHANNEL));
    if ((uint8_t)g_edx==PC_FORCE_ACTIVE_MASK) {
        combat_store8(g_esi+PC_ACTOR_CHANNEL,g_eax);
        g_ecx=combat_word(PC_PLAYER_COUNT);
        g_eax=g_ecx-1;
        if ((int32_t)g_eax>=0) {
            g_edi=MEM32(g_ebp+8);
            g_ecx=g_eax*3;
            MEM32(g_ebp-12)=g_edx=PC_PLAYER_ACTORS+4*g_eax;
            MEM32(g_ebp-16)=g_ebx=pc_force_history(g_esi,g_eax);
            MEM32(g_ebp-24)=++g_eax;
            battle_force_players(f,FORCE_NEED_REQUEST);
            return;
        }
    } else if ((uint8_t)g_eax) {
        uint32_t status=combat_word(g_esi+PC_ACTOR_FLAGS);
        if (status&FC_ACTOR_CHANNEL_ACTIVE) {
            fc_frame_test32(status,FC_ACTOR_CHANNEL_ACTIVE);
            g_ecx=combat_i8(g_esi+PC_ACTOR_CHANNEL_HANDLE);
            g_edx=combat_word(g_esi+PC_ACTOR_ID);
            COMBAT_INVOKE(f,0x426c3a,FC_ENTRY(fc_guest_channelstop),g_edx,g_ecx);
            g_eax=combat_word(g_esi+PC_ACTOR_FLAGS)&~(uint32_t)FC_ACTOR_CHANNEL_ACTIVE;
            combat_store8(g_esi+PC_ACTOR_CHANNEL,0);
            combat_store(g_esi+PC_ACTOR_FLAGS,g_eax);
        }
    }
    battle_force_finish(f);
}

/* Keep each partial calculation on its original side of the resume
   point. A selected curve must survive changes to the actor record. */
static void battle_force_resume_range(uint32_t f) {
    battle_force_range(f);
    battle_force_players(f,FORCE_HAVE_REQUEST);
}

static void battle_force_resume_scale(uint32_t f) {
    battle_force_scale(f);
    battle_force_players(f,FORCE_HAVE_REQUEST);
}

static void battle_force_resume_curve(enum FcForceCurve curve) {
    battle_force_weight(curve);
    battle_force_resume_scale(g_esp);
}

void fc_guest_resume_forceupdate_0(void) { battle_force_players(g_esp,FORCE_NEED_REQUEST); }
void fc_guest_resume_forceupdate_1(void) {
    uint32_t f=g_esp;
    battle_force_shape(f);
    battle_force_resume_range(f);
}
void fc_guest_resume_forceupdate_2(void) {
    MEM32(g_ebp-28)=g_eax;
    battle_force_resume_range(g_esp);
}
void fc_guest_resume_forceupdate_3(void) { battle_force_resume_range(g_esp); }
void fc_guest_resume_forceupdate_4(void) { battle_force_resume_curve(FC_FORCE_FLAT); }
void fc_guest_resume_forceupdate_5(void) { battle_force_resume_curve(FC_FORCE_FALL); }
void fc_guest_resume_forceupdate_6(void) { battle_force_resume_curve(FC_FORCE_FALL_SQUARED); }
void fc_guest_resume_forceupdate_7(void) { battle_force_resume_curve(FC_FORCE_RISE); }
void fc_guest_resume_forceupdate_8(void) { battle_force_resume_curve(FC_FORCE_RISE_SQUARED); }
void fc_guest_resume_forceupdate_9(void) {
    MEM32(g_ebp-4)=g_eax;
    battle_force_resume_scale(g_esp);
}
void fc_guest_resume_forceupdate_10(void) { battle_force_resume_scale(g_esp); }
void fc_guest_resume_forceupdate_11(void) {
    battle_force_zero_request();
    battle_force_players(g_esp,FORCE_HAVE_REQUEST);
}
void fc_guest_resume_forceupdate_12(void) { battle_force_players(g_esp,FORCE_HAVE_REQUEST); }
void fc_guest_resume_forceupdate_13(void) { battle_force_finish(g_esp); }

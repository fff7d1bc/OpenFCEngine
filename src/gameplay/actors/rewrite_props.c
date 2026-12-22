/* Moving props retain their original per-cell insertion order and
 * the legacy distinction between transformed centers and local spans. */
#include "native_props.h"
#include "rendering/models/rewrite_model_layout.h"
#include "rewrite_prop_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "native_moving_platform.h"
#include "rewrite_moving_platform_layout.h"
#include "math/native_integer.h"
#include "math/native_vector.h"
#include "rewrite_actor_frame.h"

void fc_guest_pooltake(void) {
    g_ecx=MEM32(g_esp+4);
    g_eax=actor_word(g_ecx+16);
    player_test(g_eax);
    if (g_eax) {
        actor_store(g_ecx+16,actor_word(g_eax));
        uint32_t available=actor_word(g_ecx+12);
        g_edx=available-1;
        player_flags(FK_DEC,available,1,0);
        actor_store(g_ecx+12,g_edx);
    }
    g_esp+=4;
}

void fc_guest_proplinks(void) {
    uint32_t sp=g_esp;
    actor_save(sp);
    FcPropMask mask=fc_props_mask(MEM32(sp+4),MEM32(sp+8),MEM32(sp+12),
                                  MEM32(sp+16),MEM32(sp+20),MEM32(sp+24));
    g_eax=mask.bits;
    g_ecx=16;
    g_edx=mask.last;
    player_sub(g_ecx,15);
    g_esp=sp+4;
}

static void prop_return(uint32_t sp,int success) {
    g_edi=MEM32(sp-112);
    g_esi=MEM32(sp-108);
    g_ebp=MEM32(sp-104);
    g_ebx=MEM32(sp-100);
    g_eax=actor_al(g_eax,success);
    player_add(sp-96,96);
    g_esp=sp+4;
}

static void prop_publish(uint32_t sp) {
    g_ecx=actor_word(PC_PROP_GRID);
    g_eax=actor_word(PC_MISSION_CLOCK);
    actor_store(g_ecx+g_edx+PC_PROP_CELL_STAMP,g_eax);
    g_eax=actor_al(g_eax,actor_byte(g_ebp+PC_PROP_SOUND));
    if (g_eax&255) {
        uint32_t frame=actor_i16(g_ebp+PC_SHAPE_FRAME);
        uint32_t model=actor_word(g_ebp+PC_SHAPE_MODEL);
        g_ecx=actor_word(model+PC_MODEL_BOXES);
        g_edx=pc_contact_boxes(g_ecx,frame);
        player_shift(frame<<PC_BOX_POSE_SHIFT,(frame>>(32-PC_BOX_POSE_SHIFT))&1);
        MEM32(sp-116)=g_edi;
        MEM32(sp-120)=g_edx;
        MEM32(sp-124)=g_eax=MEM32(sp+8);
        actor_call(0x42fb24,FC_ENTRY(fc_guest_model_point),sp-128,3);
    }
    prop_return(sp,1);
}

static void prop_insert(uint32_t sp) {
    g_eax=MEM32(sp-12);
    g_ebx+=g_eax;
    g_ecx+=g_eax;
    MEM32(sp-116)=g_ebx;
    MEM32(sp-120)=g_ecx;
    g_ecx=MEM32(sp-4);
    g_esi+=g_ecx;
    player_add(g_edx,g_ecx);
    g_edx+=g_ecx;
    MEM32(sp-124)=g_esi;
    MEM32(sp-128)=g_edx;
    MEM32(sp-132)=g_eax;
    MEM32(sp-136)=g_ecx;
    actor_call(0x42fa7f,FC_ENTRY(fc_guest_proplinks),sp-140,6);
    actor_store16(g_ebp+PC_PROP_SUBCELLS,g_eax);
    uint32_t columns=actor_word(PC_PROP_COLUMNS);
    uint32_t index=fc_props_cell_index(MEM32(sp-12),MEM32(sp-4),columns);
    g_edx=index*PC_PROP_CELL_BYTES;
    g_esi=actor_word(PC_PROP_GRID);
    uint32_t cell=g_esi+g_edx;
    /* Mission props go to the tail. A timed prop normally goes to the
       head, but this tests the sign of the already wrapped deadline. */
    uint32_t previous=0;
    if ((int32_t)MEM32(sp+12)<0) previous=actor_word(cell);
    if (previous) {
        for (;;) {
            uint32_t next=actor_word(previous+PC_PROP_NEXT);
            if (!next) break;
            previous=next;
        }
        actor_store(previous+PC_PROP_NEXT,g_ebp);
        actor_store(g_ebp+PC_PROP_NEXT,0);
    } else {
        actor_store(g_ebp+PC_PROP_NEXT,actor_word(cell));
        actor_store(actor_word(PC_PROP_GRID)+g_edx,g_ebp);
    }
    prop_publish(sp);
}

/* Entries inside the span calculation use the caller's accumulated
 * minima and maxima. There are three local axes per span. */
static void prop_extents(uint32_t sp,unsigned first) {
    for (unsigned k=first;k<6;k++) {
        uint32_t offset=12*(k%3)+(k>=3?8:0);
        uint32_t size=fc_magnitude32(MEM32(sp-96+offset));
        if (k==0) {
            g_ecx=0u-size;
            g_ebx=size;
        } else if (k<3) {
            g_ecx-=size;
            g_ebx+=size;
        } else if (k==3) {
            g_edx=0u-size;
            g_esi=size;
        } else {
            g_edx-=size;
            g_esi+=size;
        }
    }
    prop_insert(sp);
}

static void prop_bounds(uint32_t sp) {
    /* Grid placement uses frame zero. The sound position follows
       the selected frame when the prop turns. */
    uint32_t model=actor_word(g_ebp+PC_SHAPE_MODEL);
    uint32_t bounds=pc_contact_boxes(actor_word(model+PC_MODEL_BOXES),0);
    for (unsigned i=0;i<3;i++)
        MEM32(sp-60+4*i)=actor_i16(bounds+PC_BOX_CENTER+2*i)<<4;
    for (unsigned i=0;i<3;i++) {
        uint32_t extent=actor_i16(bounds+PC_BOX_EXTENT+2*i);
        for (unsigned j=0;j<3;j++)
            MEM32(sp-96+12*i+4*j)=i==j?extent<<4:g_esi;
        if (i==2) player_shift(extent<<4,(extent>>28)&1);
    }
    MEM32(sp-116)=4;
    MEM32(sp-120)=g_ecx=sp-48;
    MEM32(sp-124)=g_eax=sp-96;
    MEM32(sp-128)=g_edx;
    actor_call(0x42f9b1,FC_ENTRY(fc_guest_transform_many),sp-132,4);
    for (unsigned i=0;i<12;i+=4)
        MEM32(sp-12+i)+=actor_word(g_ebp+PC_SHAPE_ORIGIN+i);
    g_edi=g_ebp+PC_SHAPE_X;
    for (unsigned i=0;i<12;i+=4)
        actor_store(g_edi+i,MEM32(sp-12+i));
    prop_extents(sp,0);
}

static void prop_upright(uint32_t sp) {
    g_esi=0;
    if (actor_byte(g_ebp+PC_PROP_TURN_RATE)) {
        actor_store(g_ebp+20,65536);
        for (unsigned k=32;k>=8;k-=8) actor_store(g_ebp+k,0);
    }
    prop_bounds(sp);
}

void fc_guest_resume_propcreate_0(void) { prop_upright(g_esp+112); }
void fc_guest_resume_propcreate_1(void) { prop_bounds(g_esp+112); }
void fc_guest_resume_propcreate_2(void) { prop_extents(g_esp+112,1); }
void fc_guest_resume_propcreate_3(void) { prop_extents(g_esp+112,2); }
void fc_guest_resume_propcreate_4(void) { prop_extents(g_esp+112,3); }
void fc_guest_resume_propcreate_5(void) { prop_extents(g_esp+112,4); }
void fc_guest_resume_propcreate_6(void) { prop_extents(g_esp+112,5); }
void fc_guest_resume_propcreate_7(void) { prop_insert(g_esp+112); }
void fc_guest_resume_propcreate_8(void) { prop_publish(g_esp+112); }

static void prop_align(uint32_t sp) {
    g_ecx=g_ebp+PC_SHAPE_ORIGIN;
    actor_store(g_ecx,actor_word(g_ebx+8));
    g_esi=actor_word(g_ebx+12);
    actor_store(g_ecx+4,g_esi);
    g_edx=actor_word(g_ebx+16);
    actor_store(g_ecx+8,g_edx);
    uint32_t layer=actor_i8(g_ebx+28);
    if ((int32_t)layer==-99) {
        g_eax=layer;
        return;
    }
    actor_layer(layer);
    MEM32(sp-116)=g_eax;
    MEM32(sp-120)=g_ecx;
    actor_call(0x42f831,FC_ENTRY(fc_guest_floorshift),sp-124,2);
    g_ecx=(actor_i16(g_ebx+26)<<4)+g_eax;
    actor_store(g_ebp+PC_SHAPE_ORIGIN+4,g_ecx);
}

static uint32_t prop_angle(uint32_t sp,unsigned field,uint32_t site) {
    uint32_t angle=actor_half(g_ebx+field);
    g_eax=actor_lo(g_eax,angle);
    player_flags(FK_NARROW(FK_TEST,16),angle<<16,angle<<16,0);
    if ((int16_t)angle>=0) return angle;
    actor_call(site,FC_ENTRY(fc_guest_rng_draw_primary),sp-116,0);
    player_flags(FK_TEST,g_eax,4095,0);
    return g_eax&4095;
}

static void prop_scale_matrix(uint32_t sp) {
    g_eax=actor_al(g_eax,actor_byte(g_ebx+31));
    if ((g_eax&255)==64 && actor_byte(g_ebx+32)==64 && actor_byte(g_ebx+33)==64) return;
    MEM32(sp+4)=g_esi;
    for (g_edi=0;g_edi<3;g_edi++) {
        g_esi=actor_i8(g_ebx+31+g_edi);
        if (g_esi>>31) {
            player_test(g_esi);
            actor_call(0x42f8e8,FC_ENTRY(fc_guest_rng_draw_primary),sp-116,0);
            g_esi=fc_props_scale(g_esi,g_eax);
        }
        g_eax=MEM32(sp+4);
        for (g_ecx=3;g_ecx;--g_ecx) {
            g_edx=fc_shift_signed(g_esi*actor_word(g_eax),6);
            actor_store(g_eax,g_edx);
            g_eax+=4;
        }
        MEM32(sp+4)=g_eax;
    }
}

static void prop_transform(uint32_t sp) {
    uint32_t supplied=MEM32(sp+16);
    if (supplied) {
        uint32_t flags=actor_byte(g_ebp+PC_PROP_FLAGS);
        MEM32(sp+8)=g_edx=g_ebp+PC_SHAPE_BASIS;
        for (unsigned j=0;j<48;j+=4)
            actor_store(g_edx+j,actor_word(supplied+j));
        g_edi=g_edx+48;
        actor_store8(g_ebp+PC_PROP_SOUND,flags&FC_PROP_HAS_SOUND?actor_byte(g_ebx+22):0);
        return;
    }
    prop_align(sp);
    uint32_t heading=prop_angle(sp,20,0x42f857);
    MEM32(sp+4)=g_eax=heading;
    g_edi=prop_angle(sp,24,0x42f873);
    if (actor_byte(g_ebp+PC_PROP_FLAGS)&FC_PROP_HAS_SOUND) {
        g_ecx=actor_al(g_ecx,actor_byte(g_ebx+22));
        player_test(g_eax=0);
        actor_store8(g_ebp+PC_PROP_SOUND,g_ecx);
    } else {
        g_eax=prop_angle(sp,22,0x42f89e);
        actor_store8(g_ebp+PC_PROP_SOUND,0);
    }
    MEM32(sp-116)=g_esi=g_ebp+PC_SHAPE_BASIS;
    MEM32(sp-120)=g_eax;
    MEM32(sp-124)=g_edi;
    MEM32(sp-128)=g_edx=heading;
    MEM32(sp+8)=g_esi;
    actor_call(0x42f8be,FC_ENTRY(fc_guest_worldbasis),sp-132,4);
    prop_scale_matrix(sp);
    g_edx=MEM32(sp+8);
}

static void prop_attributes(uint32_t sp) {
    actor_store8(g_ebp+PC_PROP_VOICE_SLOT,255);
    actor_store8(g_ebp+PC_PROP_TURN_RATE,actor_byte(g_ebx+34));
    actor_store16(g_ebp+PC_PROP_NUMBER,actor_half(g_ebx));
    uint32_t flags=actor_byte(g_ebx+29);
    actor_store8(g_ebp+PC_PROP_FLAGS,flags);
    if (flags&1) actor_store8(g_ebp+PC_SHAPE_DRAW_FLAGS,actor_byte(g_ebp+PC_SHAPE_DRAW_FLAGS)|8);
    if (actor_byte(g_ebp+PC_PROP_FLAGS)&2)
        actor_store8(g_ebp+PC_SHAPE_DRAW_FLAGS,actor_byte(g_ebp+PC_SHAPE_DRAW_FLAGS)|4);
    actor_store8(g_ebp+PC_PROP_ANIM_TICKS,fc_props_cadence(actor_byte(g_ebx+30)));
    if ((int32_t)MEM32(sp+12)>=0) {
        uint32_t expiry=MEM32(sp+12)+actor_word(PC_MISSION_CLOCK);
        MEM32(sp+12)=expiry;
        actor_store(g_ebp+PC_PROP_DEADLINE,expiry);
    } else {
        actor_store8(g_ebp+PC_PROP_FLAGS,actor_byte(g_ebp+PC_PROP_FLAGS)|FC_PROP_SWING);
        actor_store16(g_ebp+PC_PROP_HEADING,actor_half(g_ebx+20));
        actor_store16(g_ebp+PC_PROP_AMPLITUDE,fc_props_swing(actor_byte(g_ebx+35)));
    }
}

void fc_guest_propcreate(void) {
    uint32_t sp=g_esp;
    g_eax=actor_word(PC_PROP_POOL);
    MEM32(sp-100)=g_ebx;
    MEM32(sp-104)=g_ebp;
    MEM32(sp-108)=g_esi;
    MEM32(sp-112)=g_edi;
    player_sub(sp,96);
    MEM32(sp-116)=g_eax;
    actor_call(0x42f6cd,FC_ENTRY(fc_guest_pooltake),sp-120,1);
    g_ebp=g_eax;
    if (!g_ebp) {
        /* One attempt to reclaim old slots, even on an empty pool. */
        uint32_t now=actor_word(PC_MISSION_CLOCK);
        player_add(now,0u-1500);
        MEM32(sp-116)=1;
        MEM32(sp-120)=g_ecx=now-1500;
        actor_call(0x42f6ea,FC_ENTRY(fc_guest_expireprops),sp-124,2);
        MEM32(sp-116)=g_edx=actor_word(PC_PROP_POOL);
        actor_call(0x42f6f9,FC_ENTRY(fc_guest_pooltake),sp-120,1);
        g_ebp=g_eax;
        if (!g_ebp) {
            prop_return(sp,0);
            return;
        }
    }
    player_test(g_ebp);
    MEM32(sp-116)=0;
    MEM32(sp-120)=g_eax=MEM32(sp+8);
    MEM32(sp-124)=g_ebp;
    actor_call(0x42f719,FC_ENTRY(fc_guest_framepose),sp-128,3);
    g_ebx=MEM32(sp+4);
    prop_attributes(sp);
    prop_transform(sp);
    prop_upright(sp);
}

/* Bits set in the voice table are free. The local mask advances even
 * after a refresh, while only actual releases reach the stored mask. */
void fc_guest_propvoice(void) {
    uint32_t sp=g_esp;
    MEM32(sp-12)=g_ebx;
    MEM32(sp-16)=g_esi;
    MEM32(sp-20)=g_edi;
    uint32_t table=actor_word(PC_PROP_AUDIO);
    MEM32(sp-4)=table;
    g_esi=table+4;
    g_edi=1;
    MEM32(sp-8)=g_ebx=actor_word(table);
    if (g_ebx!=0xffffffffu) {
        MEM32(sp-24)=g_ebp;
        while (g_ebx!=0xffffffffu) {
            uint32_t time=actor_half(g_esi+4)-MEM16(sp+4);
            actor_store16(g_esi+4,time);
            g_eax=actor_lo(g_eax,actor_half(g_esi+4));
            if (!(g_ebx&g_edi) && (int16_t)g_eax<0) {
                g_ebp=actor_word(g_esi);
                g_ecx=actor_i8(g_esi+6);
                g_edx=actor_half(g_ebp+PC_PROP_NUMBER)|0x40000000;
                player_test(g_edx);
                MEM32(sp-28)=g_ecx;
                MEM32(sp-32)=g_edx;
                actor_call(0x42f59e,FC_ENTRY(fc_guest_sound_row_has_priority),sp-36,2);
                if (g_eax&255) actor_store16(g_esi+4,300);
                else {
                    actor_store8(g_ebp+PC_PROP_VOICE_SLOT,255);
                    g_eax=actor_i8(g_esi+6);
                    g_ecx=actor_half(g_ebp+PC_PROP_NUMBER)|0x40000000;
                    player_test(g_ecx);
                    MEM32(sp-28)=g_eax;
                    MEM32(sp-32)=g_ecx;
                    actor_call(0x42f5c8,FC_ENTRY(fc_guest_channelstop),sp-36,2);
                    MEM32(sp-8)=g_eax=MEM32(sp-8)|g_edi;
                }
            }
            g_ebx|=g_edi;
            g_edi<<=1;
            g_esi+=8;
        }
        g_ebp=MEM32(sp-24);
    }
    g_eax=MEM32(sp-4);
    g_edx=MEM32(sp-8);
    actor_store(g_eax,g_edx);
    g_edi=MEM32(sp-20);
    g_esi=MEM32(sp-16);
    g_ebx=MEM32(sp-12);
    player_add(sp-8,8);
    g_esp=sp+4;
}

static void prop_sound_new(uint32_t sp) {
    MEM32(sp+4)=g_edi=actor_word(g_ecx);
    player_test(g_edi);
    if (!g_edi) return;
    uint32_t z=actor_word(g_ebx+PC_SHAPE_Z);
    g_ecx=actor_word(g_ebx+PC_SHAPE_X);
    g_edx=actor_half(g_ebx+PC_PROP_NUMBER)|0x40000000;
    g_eax=actor_byte(g_ebx+PC_PROP_SOUND);
    player_test(g_edx);
    MEM32(sp-20)=0xffffffffu;
    MEM32(sp-24)=z;
    MEM32(sp-28)=g_ecx;
    MEM32(sp-32)=g_edx;
    MEM32(sp-36)=g_eax;
    actor_call(0x430142,FC_ENTRY(fc_guest_association_add),sp-40,5);
    player_test(g_eax);
    if (g_eax>>31) return;
    g_edx=fc_props_slot(g_edi);
    g_ecx=MEM32(sp+4);
    uint32_t keep=~(1u<<g_edx);
    player_flags(FK_TEST,keep,g_ecx,0);
    uint32_t entry=g_ebp+g_edx*8;
    actor_store(g_ebp,keep&g_ecx);
    actor_store8(g_ebx+PC_PROP_VOICE_SLOT,g_edx);
    actor_store(entry+4,g_ebx);
    actor_store16(entry+8,300);
    actor_store8(entry+10,g_eax);
}

void fc_guest_propsound(void) {
    uint32_t sp=g_esp;
    g_ecx=actor_word(PC_PROP_AUDIO);
    actor_save(sp);
    g_ebx=MEM32(sp+4);
    g_ebp=g_ecx;
    g_eax=actor_al(g_eax,actor_byte(g_ebx+PC_PROP_VOICE_SLOT));
    if ((int8_t)g_eax<0) prop_sound_new(sp);
    else {
        g_edx=g_eax&255;
        g_eax=g_ecx+8*g_edx+4;
        actor_store16(g_eax+4,900);
        g_ecx=actor_al(g_ecx,actor_byte(g_ebx+PC_PROP_TURN_RATE));
        player_flags(FK_NARROW(FK_TEST,24),g_ecx<<24,g_ecx<<24,0);
        if (g_ecx&255) {
            uint32_t voice=actor_i8(g_eax+6);
            g_ecx=actor_word(g_ebx+PC_SHAPE_Z);
            g_edx=actor_word(g_ebx+PC_SHAPE_X);
            g_eax=actor_half(g_ebx+PC_PROP_NUMBER)|0x40000000;
            player_test(g_eax);
            MEM32(sp-20)=voice;
            MEM32(sp-24)=0xffffffffu;
            MEM32(sp-28)=g_ecx;
            MEM32(sp-32)=g_edx;
            MEM32(sp-36)=g_eax;
            actor_call(0x4301c5,FC_ENTRY(fc_guest_association_move),sp-40,5);
        }
    }
    actor_return(sp);
}

/* Select an animation frame either from a countdown with asymmetric
 * random delays, or from the clock. The scan uses a 5 by 5 board. */
enum PropStage { PROP_ROW, PROP_CELL, PROP_NEXT, PROP_VISIT, PROP_TIME, PROP_FRAME,
                 PROP_SPEED, PROP_ROTATE, PROP_OFFSET, PROP_MATRIX, PROP_COLUMN };

static enum PropStage prop_countdown(uint32_t sp) {
    g_ecx=actor_al(g_ecx,actor_byte(PC_MISSION_CLOCK)&7);
    g_edi=actor_i16(g_esi+PC_SHAPE_FRAME);
    FcPropCountdown next=fc_props_countdown((uint8_t)g_eax,(uint8_t)g_ecx,g_edi);
    g_eax=actor_al(g_eax,next.remaining);
    actor_store8(g_esi+PC_PROP_ANIM_TICKS,next.remaining);
    if (next.frame==g_edi) return PROP_TIME;

    /* Reload the countdown with 1..128 on frame zero or 1..16 on frame one. */
    if (!next.frame) {
        player_test(g_edi=next.frame);
        actor_call(0x42fefb,FC_ENTRY(fc_guest_rng_draw_secondary),sp-48,0);
        g_eax=actor_al(g_eax,(g_eax&127)+1);
    } else {
        player_sub(g_edi,1);
        g_edi=next.frame;
        actor_call(0x43006a,FC_ENTRY(fc_guest_rng_draw_secondary),sp-48,0);
        g_eax=actor_al(g_eax,(g_eax&15)+1);
    }
    actor_store8(g_esi+PC_PROP_ANIM_TICKS,g_eax);
    return PROP_TIME;
}

static enum PropStage prop_animation(uint32_t sp) {
    g_ecx=actor_al(g_ecx,actor_byte(g_esi+PC_PROP_FLAGS));
    if (g_ecx&FC_PROP_PAUSED) return PROP_SPEED;
    g_eax=actor_al(g_eax,actor_byte(g_esi+PC_PROP_ANIM_TICKS));
    uint32_t ticks=g_eax&255;
    if (!ticks) return PROP_SPEED;
    if (g_ecx&FC_PROP_COUNTDOWN) return prop_countdown(sp);
    int reflect=(g_ecx&FC_PROP_REFLECT)!=0;
    uint32_t model=actor_word(g_esi+PC_SHAPE_MODEL);
    g_ecx=actor_word(PC_MISSION_CLOCK);
    uint32_t frame_count=actor_word(model+PC_MODEL_FEATURES)&0xffffu;
    FcPropFrame frame=fc_props_frame(g_ecx,frame_count,ticks,reflect);
    if (reflect) g_ebp=frame_count;
    g_ebx=frame.period;
    g_edi=frame.frame;
    g_eax=frame.value;
    return PROP_FRAME;
}

static void prop_swing(uint32_t sp,enum PropStage stage) {
    if (stage==PROP_SPEED) {
        uint32_t speed=actor_i8(g_esi+PC_PROP_TURN_RATE);
        g_eax=actor_al(g_eax,speed);
        player_flags(FK_NARROW(FK_TEST,24),speed<<24,speed<<24,0);
        if (!speed) return;
        g_eax=fc_props_phase(g_ecx,speed);
        stage=PROP_ROTATE;
    }
    if (stage==PROP_ROTATE) {
        if (actor_byte(g_esi+PC_PROP_FLAGS)&FC_PROP_SWING) {
            uint32_t amplitude=actor_i16(g_esi+PC_PROP_AMPLITUDE);
            if (amplitude) {
                g_eax=fc_props_offset(g_eax,amplitude);
                g_eax=2*g_eax+actor_i16(g_esi+PC_PROP_HEADING);
            }
        }
    } else if (stage==PROP_OFFSET) {
        g_eax=2*g_eax+actor_i16(g_esi+PC_PROP_HEADING);
    }
    if (stage!=PROP_MATRIX) {
        g_ecx=0;
        player_sub(g_eax,0);
        if (g_eax) {
            MEM32(sp-48)=g_edx=sp-16;
            MEM32(sp-52)=g_ecx=sp-12;
            MEM32(sp-56)=g_eax;
            actor_call(0x42ffbb,FC_ENTRY(fc_guest_sincos),sp-60,3);
            g_ecx=MEM32(sp-12);
            g_eax=MEM32(sp-16);
        } else g_eax=65536;
        actor_store(g_esi+28,g_ecx);
        g_ecx=0u-g_ecx;
    }
    g_edx=g_esi+PC_SHAPE_BASIS;
    actor_store(g_esi+36,g_eax);
    actor_store(g_esi+12,g_ecx);
    actor_store(g_edx,g_eax);
    g_eax=actor_al(g_eax,actor_byte(g_esi+PC_PROP_SOUND));
    player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,g_eax<<24,0);
    if (g_eax&255) {
        uint32_t frame=actor_i16(g_esi+PC_SHAPE_FRAME);
        uint32_t model=actor_word(g_esi+PC_SHAPE_MODEL);
        g_eax=actor_word(model+PC_MODEL_BOXES);
        g_ecx=pc_contact_boxes(g_eax,frame);
        player_shift(frame<<PC_BOX_POSE_SHIFT,(frame>>(32-PC_BOX_POSE_SHIFT))&1);
        MEM32(sp-48)=g_esi+PC_SHAPE_X;
        MEM32(sp-52)=g_ecx;
        MEM32(sp-56)=g_edx;
        actor_call(0x430002,FC_ENTRY(fc_guest_model_point),sp-60,3);
    }
}

static void prop_submit(uint32_t sp) {
    MEM32(sp-48)=1;
    MEM32(sp-52)=g_edx=sp-8;
    MEM32(sp-56)=g_esi;
    actor_call(0x430012,FC_ENTRY(fc_guest_admitmodel),sp-60,3);
    g_eax=actor_al(g_eax,actor_byte(g_esi+PC_PROP_SOUND));
    if (g_eax&255) {
        player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,g_eax<<24,0);
        MEM32(sp-48)=g_esi;
        actor_call(0x430022,FC_ENTRY(fc_guest_propsound),sp-52,1);
    }
}

static void prop_visible(uint32_t sp,enum PropStage stage) {
    if (stage==PROP_VISIT) {
        if (actor_byte(g_esi+PC_PROP_FLAGS)&FC_PROP_HIDDEN) return;
        /* Stamp before testing the subcell mask, even for a miss. */
        g_edi=actor_word(PC_PROP_GRID);
        g_ecx=actor_word(PC_MISSION_CLOCK);
        actor_store(g_edi+g_eax+PC_PROP_CELL_STAMP,g_ecx);
        g_eax=actor_half(g_esi+PC_PROP_SUBCELLS);
        if (!(g_edx&g_eax)) return;
        stage=prop_animation(sp);
        if (stage==PROP_SPEED) g_ecx=actor_word(PC_MISSION_CLOCK);
    }
    if (stage==PROP_TIME || stage==PROP_FRAME) {
        if (stage==PROP_TIME) g_ecx=actor_word(PC_MISSION_CLOCK);
        g_edx=actor_i16(g_esi+PC_SHAPE_FRAME);
        if (g_edi!=g_edx) {
            player_sub(g_edi,g_edx);
            MEM32(sp-48)=g_edi;
            MEM32(sp-52)=g_esi;
            actor_call(0x42ff17,FC_ENTRY(fc_guest_frame_bounds),sp-56,2);
            g_ecx=actor_word(PC_MISSION_CLOCK);
        }
        stage=PROP_SPEED;
    }
    prop_swing(sp,stage);
    prop_submit(sp);
}

static void prop_scan(uint32_t sp,enum PropStage stage) {
    for (;;) {
        if (stage==PROP_ROW) {
            MEM32(sp+12)=g_ecx=0;
            stage=PROP_CELL;
        }
        if (stage==PROP_CELL) {
            g_edx=actor_word(g_ebx);
            g_ebx+=20;
            MEM32(sp-24)=g_edx;
            MEM32(sp-4)=g_ebx;
            stage=PROP_COLUMN;
            if (g_edx) {
                uint32_t row=MEM32(sp+8)+g_edi;
                uint32_t index=row*actor_word(PC_PROP_COLUMNS)+g_ecx+MEM32(sp+4);
                MEM32(sp-20)=g_eax=index*PC_PROP_CELL_BYTES;
                g_esi=actor_word(actor_word(PC_PROP_GRID)+g_eax);
                if (g_esi) stage=PROP_VISIT;
            }
        }
        while (stage!=PROP_COLUMN) {
            if (stage==PROP_NEXT) {
                g_edx=MEM32(sp-24);
                g_eax=MEM32(sp-20);
                stage=PROP_VISIT;
            }
            prop_visible(sp,stage);
            g_esi=actor_word(g_esi+PC_PROP_NEXT);
            if (g_esi) stage=PROP_NEXT;
            else {
                g_ecx=MEM32(sp+12);
                g_edi=MEM32(sp-28);
                g_ebx=MEM32(sp-4);
                stage=PROP_COLUMN;
            }
        }
        MEM32(sp+12)=++g_ecx;
        if ((int32_t)g_ecx<5) stage=PROP_CELL;
        else {
            MEM32(sp-28)=++g_edi;
            if ((int32_t)g_edi>=5) break;
            stage=PROP_ROW;
        }
    }
    g_ebx=MEM32(sp-44);
    g_ebp=MEM32(sp-40);
    g_esi=MEM32(sp-36);
    g_edi=MEM32(sp-32);
    player_add(sp-28,28);
    g_esp=sp+4;
}

void fc_guest_resume_propupdate_0(void) { prop_scan(g_esp+44,PROP_ROW); }
void fc_guest_resume_propupdate_1(void) { prop_scan(g_esp+44,PROP_CELL); }
void fc_guest_resume_propupdate_2(void) { prop_scan(g_esp+44,PROP_NEXT); }
void fc_guest_resume_propupdate_3(void) { prop_scan(g_esp+44,PROP_VISIT); }
void fc_guest_resume_propupdate_4(void) { prop_scan(g_esp+44,PROP_TIME); }
void fc_guest_resume_propupdate_5(void) { prop_scan(g_esp+44,PROP_FRAME); }
void fc_guest_resume_propupdate_6(void) { prop_scan(g_esp+44,PROP_ROTATE); }
void fc_guest_resume_propupdate_7(void) { prop_scan(g_esp+44,PROP_OFFSET); }
void fc_guest_resume_propupdate_8(void) { prop_scan(g_esp+44,PROP_MATRIX); }
void fc_guest_resume_propupdate_9(void) { prop_scan(g_esp+44,PROP_COLUMN); }

void fc_guest_propupdate(void) {
    uint32_t sp=g_esp;
    g_eax=actor_word(PC_PROP_GRID);
    if (!g_eax) {
        player_add(sp-28,28);
        g_esp=sp+4;
        return;
    }
    MEM32(sp-32)=g_edi;
    MEM32(sp-36)=g_esi;
    MEM32(sp-40)=g_ebp;
    MEM32(sp-44)=g_ebx;
    g_ebx=MEM32(sp+12);
    MEM32(sp-8)=0;
    MEM32(sp-28)=g_edi=0;
    prop_scan(sp,PROP_ROW);
}

void fc_guest_platformregister(void) {
    g_eax=actor_word(PC_PLATFORM_SUPPORT_COUNT);
    if (g_eax==FC_PLATFORM_SUPPORTS) {
        g_eax=0;
        player_flags(FK_NARROW(FK_TEST,24),0,0,0);
    } else {
        g_ecx=MEM32(g_esp+4);
        g_edx=actor_al(g_edx,MEM8(g_esp+8));
        actor_store(PC_PLATFORM_SUPPORT_LIST+PC_PLATFORM_SUPPORT_BYTES*g_eax,g_ecx);
        actor_store8(PC_PLATFORM_SUPPORT_LIST+PC_PLATFORM_SUPPORT_BYTES*g_eax+
                     PC_PLATFORM_SUPPORT_MATERIAL,g_edx);
        player_flags(FK_INC,g_eax,1,g_eax<FC_PLATFORM_SUPPORTS);
        actor_store(PC_PLATFORM_SUPPORT_COUNT,g_eax+1);
        g_eax=actor_al(g_eax+1,1);
    }
    g_esp+=4;
}

#include "gameplay/scripts/rewrite_byte_command.h"

static void platform_set_direction(uint32_t slot) {
    actor_store8(g_ebx+PC_PLATFORM_DIRECTION,g_eax);
    actor_call(0x41e44d,FC_ENTRY(fc_guest_remove_pair),slot,2);
}

void fc_guest_platformlink(void) {
    uint32_t sp=g_esp;
    fc_frame_save_ebx_esi_edi(sp);
    g_ebx=MEM32(sp+4);
    g_esi=pc_inbox_slot(g_ebx,0);
    pc_consume_byte_command(sp,FC_PLATFORM_DIRECTION_COMMAND,actor_byte,platform_set_direction);
}

static void platform_finish(uint32_t sp) {
    uint32_t flags=actor_byte(g_esi+PC_PLATFORM_FLAGS);
    if (flags&FC_PLATFORM_FLOOR) {
        player_flags(FK_NARROW(FK_TEST,24),flags<<24,(uint32_t)FC_PLATFORM_FLOOR<<24,0);
        MEM32(sp-20)=0;
        MEM32(sp-24)=g_esi;
        actor_call(0x41e047,FC_ENTRY(fc_guest_platformregister),sp-28,2);
    }
    /* Registration may have changed the options or direction.
       Reverse the destination here without changing the starting pose. */
    if (actor_byte(g_esi+PC_PLATFORM_FLAGS)&FC_PLATFORM_REVERSE_START) {
        g_ecx=actor_al(g_ecx,fc_platform_reverse_start(actor_byte(g_esi+PC_PLATFORM_DIRECTION)));
        actor_store8(g_esi+PC_PLATFORM_DIRECTION,g_ecx);
    } else actor_store8(g_esi+PC_ACTOR_CHANNEL,0);
    player_test(g_eax=0);
    actor_return(sp);
}

void fc_guest_resume_platforminit_0(void) { platform_finish(g_esp+16); }

static void platform_center(uint32_t sp,int rotate) {
    uint32_t pose,model;
    if (rotate) {
        pose=actor_i16(g_esi+PC_PLATFORM_FRAME);
        model=actor_word(g_esi+PC_ACTOR_MODEL);
    } else {
        model=actor_word(g_esi+PC_ACTOR_MODEL);
        pose=actor_i16(g_esi+PC_PLATFORM_FRAME);
    }
    g_edx=actor_word(model+PC_PLATFORM_MODEL_BOUNDS);
    g_ecx=pose<<4;
    player_shift(g_ecx,(pose>>28)&1);
    MEM32(sp-20)=g_esi+PC_ACTOR_BOUND_CENTER;
    MEM32(sp-24)=g_eax=g_edx+g_ecx+PC_PLATFORM_BOUNDS_DATA;
    MEM32(sp-28)=g_ebx;
    actor_call(rotate?0x41e033:0x41debe,FC_ENTRY(fc_guest_model_point),sp-32,3);
}

static void platform_linear(uint32_t sp) {
    if ((int32_t)actor_word(g_esi+PC_PLATFORM_SPEED)<=0) actor_store(g_esi+PC_PLATFORM_SPEED,0);
    if (actor_word(g_edi+PC_PLATFORM_DEF_TRAVEL)>>31)
        actor_store(g_esi+PC_PLATFORM_SPEED,0u-actor_word(g_esi+PC_PLATFORM_SPEED));
    for (unsigned j=0;j<12;j+=4)
        actor_store(g_esi+PC_PLATFORM_FROM_X+j,actor_word(g_ebp+j));
    platform_center(sp,0);
    uint32_t mode=actor_byte(g_esi+PC_PLATFORM_MODE);
    /* Preserve the original fallthrough for unrecognized modes. */
    g_eax=mode-FC_PLATFORM_LIFT;
    if (mode==FC_PLATFORM_LIFT) {
        g_ecx=actor_word(g_esi+PC_PLATFORM_FROM_X);
        g_edx=actor_word(g_esi+PC_PLATFORM_FROM_Z);
        g_eax=actor_word(g_esi+PC_PLATFORM_FROM_Y);
        actor_store(g_esi+PC_PLATFORM_TO_X,g_ecx);
        actor_store(g_esi+PC_PLATFORM_TO_Z,g_edx);
        g_ecx=actor_word(g_edi+PC_PLATFORM_DEF_TRAVEL);
        g_eax+=g_ecx;
        actor_store(g_esi+PC_PLATFORM_TO_Y,g_eax);
    } else if (fc_platform_motion(mode)==FC_PLATFORM_SLIDE) {
        g_eax=mode==FC_PLATFORM_SLIDE_FIRST?0:g_esi+PC_PLATFORM_THIRD;
        player_flags(FK_DEC,1,1,0);
        g_edx=actor_word(g_edi+PC_PLATFORM_DEF_TRAVEL);
        MEM32(sp-20)=g_ecx=g_esi+PC_PLATFORM_TO_X;
        MEM32(sp-24)=g_edx;
        MEM32(sp-28)=mode==FC_PLATFORM_SLIDE_FIRST?g_ebx:g_eax;
        MEM32(sp-32)=g_ebp;
        actor_call(0x41df20,FC_ENTRY(fc_guest_advance),sp-36,4);
    }
    if (actor_byte(g_edi+PC_PLATFORM_DEF_FLAGS)&FC_PLATFORM_START_FAR) {
        actor_store8(g_esi+PC_PLATFORM_DIRECTION,1);
        g_ecx=actor_word(g_esi+PC_PLATFORM_TO_X);
        actor_store(g_ebp,g_ecx);
        g_edx=actor_word(g_esi+PC_PLATFORM_TO_Y);
        actor_store(g_ebp+4,g_edx);
        g_eax=actor_word(g_esi+PC_PLATFORM_TO_Z);
        actor_store(g_ebp+8,g_eax);
    } else actor_store8(g_esi+PC_PLATFORM_DIRECTION,0);
}

static void platform_rotate(uint32_t sp,unsigned mode) {
    if (mode==FC_PLATFORM_TURN_FIRST) {
        g_ecx=actor_i16(g_edi+PC_PLATFORM_DEF_HEADING);
        actor_store(g_esi+PC_PLATFORM_FROM_ANGLE,g_ecx);
        g_edx=actor_word(g_edi+PC_PLATFORM_DEF_TRAVEL);
        g_ecx=actor_lo(g_ecx,actor_half(g_edi+PC_PLATFORM_DEF_HEADING));
        g_edx=fc_platform_end_angle(mode,g_ecx,g_edx);
        actor_store(g_esi+PC_PLATFORM_TO_ANGLE,g_edx);
    } else {
        actor_store(g_esi+PC_PLATFORM_FROM_ANGLE,0);
        g_edx=actor_i16(g_edi+PC_PLATFORM_DEF_HEADING);
        actor_store(g_esi+PC_PLATFORM_HEADING,g_edx);
        g_ecx=fc_platform_end_angle(mode,0,actor_word(g_edi+PC_PLATFORM_DEF_TRAVEL));
        actor_store(g_esi+PC_PLATFORM_TO_ANGLE,g_ecx);
    }
    if (actor_byte(g_edi+PC_PLATFORM_DEF_FLAGS)&FC_PLATFORM_START_FAR) {
        g_ecx=actor_word(g_esi+PC_PLATFORM_TO_ANGLE);
        actor_store(g_esi+PC_PLATFORM_ANGLE,g_ecx);
        actor_store8(g_esi+PC_PLATFORM_DIRECTION,1);
        uint32_t compare=mode==FC_PLATFORM_TURN_SECOND?FC_PLATFORM_TURN_SECOND:FC_PLATFORM_TURN_THIRD;
        player_flags(FK_NARROW(FK_CMP,24),mode<<24,compare<<24,mode<compare);
        MEM32(sp-20)=g_ebx;
        FcPlatformAngles angles=fc_platform_angles(mode,0,g_ecx);
        MEM32(sp-24)=angles.third;
        MEM32(sp-28)=angles.second;
        uint32_t site=0x41dfff;
        if (mode==FC_PLATFORM_TURN_SECOND) {
            angles.first=g_edx=actor_word(g_esi+PC_PLATFORM_HEADING);
            site=0x41dfd7;
        } else if (mode==FC_PLATFORM_TURN_THIRD) {
            angles.first=g_eax=actor_word(g_esi+PC_PLATFORM_HEADING);
            site=0x41dff0;
        }
        MEM32(sp-32)=angles.first;
        actor_call(site,FC_ENTRY(fc_guest_worldbasis),sp-36,4);
    } else {
        g_ecx=actor_word(g_esi+PC_PLATFORM_FROM_ANGLE);
        actor_store8(g_esi+PC_PLATFORM_DIRECTION,0);
        actor_store(g_esi+PC_PLATFORM_ANGLE,g_ecx);
    }
    platform_center(sp,1);
}

void fc_guest_platforminit(void) {
    uint32_t sp=g_esp;
    actor_save(sp);
    MEM32(sp-20)=g_eax=MEM32(sp+12);
    MEM32(sp-24)=g_edi=MEM32(sp+8);
    MEM32(sp-28)=g_esi=MEM32(sp+4);
    MEM32(sp-32)=2;
    actor_call(0x41ddb5,FC_ENTRY(fc_guest_common_actor_method),sp-36,4);
    g_edi=actor_word(g_edi+PC_PLATFORM_DEF);
    uint32_t layer=actor_i8(g_edi+PC_PLATFORM_DEF_LAYER);
    actor_layer(layer);
    MEM32(sp-20)=g_eax;
    MEM32(sp-24)=g_ebp=g_esi+PC_ACTOR_X;
    actor_call(0x41dde1,FC_ENTRY(fc_guest_floorshift),sp-28,2);
    g_ecx=(actor_i16(g_edi+PC_PLATFORM_DEF_HEIGHT)<<4)+g_eax;
    actor_store(g_esi+PC_ACTOR_Y,g_ecx);
    MEM32(sp-20)=g_ebx=g_esi+PC_ACTOR_BASIS;
    MEM32(sp-24)=0;
    MEM32(sp-28)=0;
    MEM32(sp-32)=g_edx=actor_i16(g_edi+PC_PLATFORM_DEF_HEADING);
    actor_call(0x41de02,FC_ENTRY(fc_guest_worldbasis),sp-36,4);
    g_ecx=actor_word(g_edi+PC_PLATFORM_DEF_RATE);
    g_edx=fc_platform_rate(g_ecx);
    uint32_t state=actor_byte(g_esi+PC_ACTOR_CHANNEL);
    actor_store(g_esi+PC_PLATFORM_SPEED,g_edx);
    actor_store8(g_esi+PC_PLATFORM_MODE,actor_byte(g_edi+PC_PLATFORM_DEF_MODE));
    g_edx=actor_al(g_edx,actor_byte(g_edi+PC_PLATFORM_DEF_STOP));
    actor_store8(g_esi+PC_PLATFORM_LOOP,state);
    g_eax=actor_byte(g_esi+PC_PLATFORM_MODE);
    actor_store8(g_esi+PC_PLATFORM_STOP,g_edx);
    g_ecx=actor_al(g_ecx,actor_byte(g_edi+PC_PLATFORM_DEF_FLAGS));
    actor_store8(g_esi+PC_PLATFORM_FLAGS,g_ecx);
    if (fc_platform_motion(g_eax)==FC_PLATFORM_ROTATE) platform_rotate(sp,g_eax);
    else platform_linear(sp);
    platform_finish(sp);
}

/* One-shot actor retirement. The script can change the pending sound. */
#include "native_linkstate.h"
#include "gameplay/scripts/native_commands.h"
#include "rewrite_actor_layout.h"
#include "actor_callbacks.h"
#include "rewrite_behavior_frame.h"
#include "core/abi/rewrite_transfer.h"

/* Retirement scripts (including objective counters) run with the
   actor's live identity as context. Command flags select their mode. */
static void retire_script(uint32_t frame,uint32_t actor) {
    uint32_t flags=g_eax=behavior_word(actor+PC_ACTOR_FLAGS);
    enum FcRetirementScript mode=fc_retirement_script(flags);
    if (mode==FC_RETIRE_SCRIPT_BLOCKED) return;
    uint32_t script=g_ecx=behavior_word(actor+PC_ACTOR_RETIRE_SCRIPT);
    if (!script) return;
    player_flags(FK_TEST,~flags>>26,1,0);
    g_eax=mode;
    BEHAVIOR_INVOKE(frame,0x43b19d,FC_ENTRY(fc_guest_mission_expression),script,mode,UINT32_MAX,actor);
}

/* Both the voice and its owner can change during the script. The stop
   routine receives even a negative handle. */
static void retire_voice(uint32_t frame,uint32_t actor) {
    uint32_t flags=behavior_word(actor+PC_ACTOR_FLAGS);
    player_flags(FK_TEST,flags,FC_ACTOR_CHANNEL_ACTIVE,0);
    if (!(flags&FC_ACTOR_CHANNEL_ACTIVE)) return;
    uint32_t handle=g_eax=behavior_i8(actor+PC_ACTOR_CHANNEL_HANDLE);
    uint32_t owner=g_ecx=behavior_word(actor+PC_ACTOR_ID);
    BEHAVIOR_INVOKE(frame,0x43b1b7,FC_ENTRY(fc_guest_channelstop),owner,handle);
}

void fc_guest_retireactor(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    uint32_t actor=g_esi=MEM32(sp+4);
    uint32_t identity=g_eax=behavior_word(actor+PC_ACTOR_ID);
    player_test(identity);
    /* Any nonzero identity counts. Clear it last so a second
       retirement cannot count the same objective twice. */
    if (identity) {
        retire_script(sp-4,actor);
        retire_voice(sp-4,actor);
        behavior_store(actor+PC_ACTOR_ID,0);
    }
    fc_frame_return_esi(sp);
}

void fc_guest_framebegin(void) {
    uint32_t sp=g_esp;
    uint32_t view=g_eax=MEM32(sp+4);
    uint32_t model=g_ecx=MEM32(sp+8);
    MEM32(sp-4)=g_ebx;
    behavior_store(view,model);
    if (model) {
        uint32_t data=behavior_word(model+52);
        behavior_store(view+64,behavior_i16(data+20)<<4);
        data=behavior_word(model+52);
        behavior_store16(view+68,behavior_half(data+16));
        data=behavior_word(model+52);
        behavior_store16(view+70,behavior_half(data+22));
    } else {
        behavior_store(view+64,0);
        behavior_store16(view+68,0);
        behavior_store16(view+70,0);
    }
    g_edx=MEM32(sp+12);
    uint32_t mode=fc_frame_mode(g_edx);
    behavior_store16(view+72,0);
    behavior_store8(view+74,0);
    if (mode&16) behavior_store8(view+74,16);
    if (mode&8) behavior_store8(view+74,behavior_byte(view+74)|8);
    if (mode&4) behavior_store8(view+74,behavior_byte(view+74)|4);
    player_sub(model,0);
    if (model) {
        uint32_t flags=behavior_word(model+12);
        player_flags(FK_TEST,flags,0x40000000,0);
        if (flags&0x40000000) {
            uint32_t v=behavior_byte(view+74)|64;
            behavior_store8(view+74,v);
            player_flags(FK_NARROW(FK_TEST,24),v<<24,v<<24,0);
        }
    }
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_framepose(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    MEM32(sp-12)=g_eax=MEM32(sp+12);
    MEM32(sp-16)=g_ecx=MEM32(sp+8);
    MEM32(sp-20)=g_esi=MEM32(sp+4);
    behavior_call(0x426e91,FC_ENTRY(fc_guest_framebegin),sp-24,3);
    behavior_copy(g_esi+4,0x48c158,9);
    g_ecx=0;
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_triggerstart(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    g_eax=behavior_al(g_eax,behavior_byte(g_esi+32));
    if ((uint8_t)g_eax) {
        player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,g_eax<<24,0);
        MEM32(sp-8)=g_esi;
        behavior_call(0x42bd5d,FC_ENTRY(fc_guest_effectslot),sp-12,1);
        MEM8(sp+4)=(uint8_t)g_eax;
    }
    player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,g_eax<<24,0);
    if ((uint8_t)g_eax) {
        MEM32(sp-8)=0;
        MEM32(sp-12)=g_esi;
        behavior_call(0x42bd70,FC_ENTRY(fc_guest_matches_player_impact),sp-16,1);
        MEM32(sp-12)=g_eax;
        MEM32(sp-16)=0;
        MEM32(sp-20)=g_eax=MEM32(sp+4);
        MEM32(sp-24)=g_esi;
        behavior_call(0x42bd81,FC_ENTRY(fc_guest_effectrequest),sp-28,5);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_coordbase(void) {
    uint32_t list=g_eax=MEM32(g_esp+4);
    uint32_t node=g_ecx=MEM32(g_esp+8);
    g_edx=behavior_word(list+16);
    behavior_store(node,g_edx);
    behavior_store(list+16,node);
    uint32_t count=behavior_word(list+12);
    behavior_store(list+12,count+1);
    player_flags(FK_INC,count,1,g_flag_cf);
    g_esp+=4;
}

/* The small handoff and the fallback descriptor share a scratch frame.
   Leave the unused fields alone. The handler may retain or amend them. */
static int remains_prop(uint32_t frame,uint32_t duration) {
    uint32_t local=frame+24;
    g_ecx=behavior_word(g_esi+PC_ACTOR_ID)+0x10000;
    g_edx=g_esi+PC_ACTOR_BASIS;
    MEM32(frame-4)=g_edx;
    MEM32(local)=g_ecx;
    player_add(duration-FC_REMAINS_TIME,FC_REMAINS_TIME);
    g_ecx=local;
    MEM32(frame-8)=duration;
    MEM32(frame-12)=g_eax=behavior_word(g_esi+PC_ACTOR_REMAINS);
    MEM32(frame-16)=local;
    MEM8(local+29)=0;
    MEM8(local+30)=0;
    MEM8(local+34)=0;
    behavior_call(0x41fb6d,FC_ENTRY(fc_guest_propcreate),frame-20,4);
    return (uint8_t)g_eax!=0;
}

static void remains_descriptor(uint32_t frame) {
    /* A failed prop creation can change both the reference and flags. */
    uint32_t actor=g_esi,request=frame+8,desc=frame+60;
    uint32_t source=behavior_word(actor+PC_ACTOR_REMAINS);
    MEM32(request+8)=desc;
    uint32_t flags=behavior_word(actor+PC_ACTOR_FLAGS);
    g_esi=actor+PC_ACTOR_X;
    MEM32(desc+36)=source;
    uint32_t x=behavior_word(g_esi);
    MEM32(desc+40)=actor+PC_ACTOR_BASIS;
    MEM32(desc+8)=x;
    g_ecx=behavior_word(actor+PC_ACTOR_Y);
    g_eax=request;
    uint32_t descriptor_flags=fc_remains_descriptor_flags(flags);
    player_shift(descriptor_flags,0);
    MEM32(desc+20)=descriptor_flags;
    g_edx=behavior_word(actor+PC_ACTOR_Z);
    MEM32(frame-4)=request;
    /* EBX carries the zero for the individual descriptor fields. */
    MEM32(request)=pc_constructed_callback(FC_CLASS_REMAINS);
    MEM32(request+4)=g_ebx;
    MEM32(request+12)=g_ebx;
    MEM8(desc+4)=FC_CLASS_REMAINS;
    MEM8(desc+33)=g_ebx;
    MEM8(desc+32)=g_ebx;
    MEM32(desc)=g_ebx;
    for (unsigned i=29;i<32;i++) MEM8(desc+i)=g_ebx;
    MEM8(desc+34)=g_ebx;
    MEM8(desc+35)=g_ebx;
    MEM16(desc+24)=g_ebx;
    MEM16(desc+26)=g_ebx;
    MEM32(desc+12)=g_ecx;
    MEM32(desc+16)=g_edx;
    behavior_call(0x41fc09,FC_ENTRY(fc_guest_assignidentity),frame-8,1);
}

void fc_guest_actorremains(void) {
    uint32_t frame=g_esp-104;
    MEM32(frame+4)=g_ebx;
    MEM32(frame)=g_esi;
    g_esi=MEM32(frame+108);
    g_ebx=0;
    uint32_t duration=fc_remains_duration(behavior_word(g_esi+PC_ACTOR_FLAGS));
    if (duration && remains_prop(frame,duration)) g_eax=UINT32_MAX;
    else remains_descriptor(frame);
    g_esi=MEM32(frame);
    g_ebx=MEM32(frame+4);
    player_add(frame+8,96);
    g_esp=frame+108;
}

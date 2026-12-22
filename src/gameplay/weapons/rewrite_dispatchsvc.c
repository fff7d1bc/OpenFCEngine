/* Actor effects. All dimensions below are in game units. */
#include "native_dispatchsvc.h"
#include "gameplay/actors/actor_class.h"
#include "rewrite_weapon_layout.h"
#include "rewrite_dispatchsvc_frame.h"

/* Width occupies only the low half of its argument. Both allocation
   outcomes acknowledge the request, even with no free line records. */
void fc_guest_segmentquery(void) {
    uint32_t sp=g_esp;
    uint32_t width=MEM16(sp+8);
    MEM16(sp+8)=(uint16_t)((int16_t)width>>1);
    player_shift((uint32_t)MEM16(sp+8)<<16,width&1);
    DISPATCHSVC_INVOKE(sp,0x43c12a,FC_ENTRY(fc_guest_recordtake),0x4a2aa0);
    player_test(g_eax);
    if (g_eax) {
        g_ecx=MEM32(sp+8);
        g_edx=MEM32(sp+4);
        DISPATCHSVC_INVOKE(sp,0x43c155,FC_ENTRY(fc_guest_lineinit),g_eax,g_edx,g_ecx,
                           MEM32(sp+12),MEM32(sp+16),MEM32(sp+20),MEM32(sp+24));
    }
    g_eax=fc_frame_low8(g_eax,1);
    g_esp=sp+4;
}

/* The third slot can retire an earlier generation instead of starting
   a new one. Only live peers with both matching tags are affected. */
static uint32_t trigger_retire_group(uint32_t state,uint32_t item) {
    uint32_t owner=dispatchsvc_half(item+PC_ACTOR_NUMBER);
    uint32_t kind=dispatchsvc_byte(item+PC_ACTOR_CLASS);
    uint32_t last_tag=kind;
    for (uint32_t peer=dispatchsvc_word(PC_ACTOR_HEAD);peer;peer=dispatchsvc_word(peer+PC_ACTOR_NEXT)) {
        if (!dispatchsvc_word(peer+PC_ACTOR_ID)) continue;
        last_tag=dispatchsvc_half(peer+PC_ACTOR_NUMBER);
        if (last_tag!=owner) continue;
        uint32_t peer_kind=dispatchsvc_byte(peer+PC_ACTOR_CLASS);
        last_tag=fc_frame_low8(last_tag,peer_kind);
        if (peer_kind!=kind) continue;
        if (kind==FC_CLASS_MINE) dispatchsvc_store(peer+196,0);
        else dispatchsvc_store16(peer+PC_ACTOR_HEALTH,0xffff);
    }
    dispatchsvc_store(state+PC_WEAPON_PENDING,0);
    return last_tag;
}

/* Return the PC caller's three scratch values. A depleted alternate leaves
   the two descriptor words here instead of the usual burst and delay. */
typedef struct { uint32_t eax,ecx,edx; } TriggerResult;

static TriggerResult commit_shot(uint32_t player,uint32_t slot,uint32_t definition,
                                 uint32_t variant,uint32_t count,uint8_t alternate) {
    uint32_t side=dispatchsvc_i8(player+PC_PLAYER_INDEX);
    uint8_t override=dispatchsvc_byte(PC_PLAYER_OVERRIDE+side);
    enum FcAmmoBank bank=alternate?FC_AMMO_BOOST:FC_AMMO_PRIMARY;
    FcShotCost shot=fc_shot_cost(count,bank,override);
    uint32_t rounds=pc_ammo(player,slot,bank);
    dispatchsvc_store16(rounds,shot.remaining);

    uint32_t burst_at=pc_weapon_burst(player,slot);
    FcBurstStep burst=fc_burst_step(dispatchsvc_byte(burst_at));
    dispatchsvc_store8(burst_at,burst.countdown);
    if (burst.reload) dispatchsvc_store8(burst_at,dispatchsvc_byte(variant+PC_VARIANT_BURST));
    /* The final boosted round still pays its own reload or interval.
       Only the next shot uses the primary burst and restored descriptor. */
    uint32_t delay=dispatchsvc_i16(pc_weapon_delay(variant,burst));
    uint32_t cooldown=pc_weapon_cooldown(player,slot);
    dispatchsvc_store(cooldown,dispatchsvc_word(cooldown)+delay);
    if (!shot.restore_primary)
        return (TriggerResult){burst_at,player,fc_frame_low8(delay,alternate)};

    dispatchsvc_store16(rounds,0);
    uint32_t primary=pc_variant(definition,FC_AMMO_PRIMARY);
    uint8_t reset=dispatchsvc_byte(primary+PC_VARIANT_BURST);
    dispatchsvc_store8(burst_at,reset);
    uint32_t first=dispatchsvc_word(definition+PC_WEAPON_DESCRIPTOR_A);
    uint32_t second=dispatchsvc_word(definition+PC_WEAPON_DESCRIPTOR_B);
    dispatchsvc_store(definition+PC_WEAPON_DESCRIPTOR_B,first);
    dispatchsvc_store(definition+PC_WEAPON_DESCRIPTOR_A,second);
    return (TriggerResult){first,fc_frame_low8(player,reset),second};
}

void fc_guest_triggercheck(void) {
    uint32_t sp=g_esp,f=sp-24;
    fc_frame_save(sp-8);
    g_esi=MEM32(sp+8);
    g_edx=0;
    MEM8(sp-5)=1;
    if (g_esi>=FC_WEAPON_SLOTS) goto done;
    g_ecx=MEM32(sp+4);
    g_edi=dispatchsvc_word(g_ecx+PC_ACTOR_PLAYER);
    MEM32(sp-4)=g_edi;
    if (g_esi==FC_WEAPON_SPECIAL) {
        g_eax=dispatchsvc_word(g_edi+PC_WEAPON_PENDING);
        if (g_eax) {
            g_ebx=dispatchsvc_word(g_edi+PC_WEAPON_GENERATION);
            g_ebp=dispatchsvc_word(g_eax+PC_ACTOR_ID);
            if (g_ebx==g_ebp) {
                g_ecx=trigger_retire_group(g_edi,g_eax);
                g_eax=0;
                goto done;
            }
            dispatchsvc_store(g_edi+PC_WEAPON_PENDING,0);
        }
    }
    if ((int32_t)dispatchsvc_word(pc_weapon_cooldown(g_edi,g_esi))>0) goto done;

    /* Prefer the alternate supply. The low byte of the input word
       becomes the selected bank and remains visible to the caller. */
    g_ebp=dispatchsvc_i16(pc_ammo(g_edi,g_esi,FC_AMMO_BOOST));
    g_ebx=fc_ready_bank((int16_t)g_ebp);
    MEM8(sp+8)=(uint8_t)g_ebx;
    if (!g_ebx) {
        g_ebp=dispatchsvc_i16(pc_ammo(g_edi,g_esi,FC_AMMO_PRIMARY));
        if ((int32_t)g_ebp<=0) {
            player_sub(g_ebp,0);
            DISPATCHSVC_INVOKE(f,0x458f57,FC_ENTRY(fc_guest_soundevent),13,g_ecx);
            goto done;
        }
    }
    player_sub(g_ebp,5);
    if (g_ebp==5)
        DISPATCHSVC_INVOKE(f,0x458f6f,FC_ENTRY(fc_guest_soundevent),14,g_ecx);
    /* The equipped menu ID selects a definition. The chosen variant
       then supplies the kind for special dispatch or fc_guest_fireselect. */
    g_edx=fc_frame_low8(g_edx,dispatchsvc_byte(pc_weapon_id(g_edi,g_esi)));
    DISPATCHSVC_INVOKE(f,0x458f7f,FC_ENTRY(fc_guest_firelookup),g_edx);
    g_edi=g_eax;
    g_ebx=pc_variant(g_edi,g_ebx?FC_AMMO_BOOST:FC_AMMO_PRIMARY);
    uint8_t kind=dispatchsvc_byte(g_ebx+PC_VARIANT_KIND);
    g_eax=fc_frame_low8(g_eax,kind);
    if (fc_trigger_special(kind)) {
        g_ecx=MEM32(sp+4);
        g_eax=dispatchsvc_byte(g_ebx+PC_VARIANT_SPECIAL);
        player_test(0);
        DISPATCHSVC_INVOKE(f,0x458fad,FC_ENTRY(fc_guest_specialdispatch),g_ecx,g_esi,g_eax);
        g_eax=fc_frame_low8(g_eax,MEM8(sp-5));
    } else {
        fc_frame_cmp8(kind,kind<10?10:14);
        g_edx=MEM32(sp+4);
        DISPATCHSVC_INVOKE(f,0x458fc1,FC_ENTRY(fc_guest_fireselect),g_edx,g_esi);
    }
    if (!(uint8_t)g_eax) goto done;

    /* The request can modify both the player and the shared weapon.
       Charge the count we sampled before dispatch, then use live timers. */
    TriggerResult result=commit_shot(MEM32(sp-4),g_esi,g_edi,g_ebx,g_ebp,MEM8(sp+8));
    g_eax=result.eax;
    g_ecx=result.ecx;
    g_edx=result.edx;
done:
    fc_frame_return(sp-8);
    player_add(sp-8,8);
    g_esp=sp+4;
}

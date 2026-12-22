/* Actor helpers with PC guest call frames. Keep independent writes in
 * their observed order, even when final values appear redundant. */
#include "core/play_session.h"
#include "rewrite_gameaux_frame.h"
#include "resources/rewrite_resource_layout.h"
#include "input/rewrite_input_layout.h"
#include "rewrite_actor_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "actor_callbacks.h"
#include "gameplay/combat/native_health.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "rewrite_prop_layout.h"
#include "native_props.h"

/* Monochrome face lighting uses a wrapping 32-bit dot product, then a
 * signed right shift before the brightness multiply. Only cap the top. */
void fc_guest_monoshade(void) {
    uint32_t sp=g_esp,n=MEM32(sp+4);
    uint32_t x=aux_i16(n);
    g_edx=aux_i16(n+4);
    x*=aux_word(0x4a0f60);
    g_ecx=aux_i16(n+2);
    g_edx*=aux_word(0x4a0f68);
    g_ecx*=aux_word(0x4a0f64);
    uint32_t xz=x+g_edx;
    player_add(xz,g_ecx);
    int32_t dot=(int32_t)(xz+g_ecx);
    if (dot<0) g_eax=32;
    else {
        uint32_t raw=(uint32_t)(dot>>16)*MEM32(sp+8);
        int32_t level=((int32_t)raw>>12)+32;
        player_sub((uint32_t)level,255);
        g_eax=level>255?255:(uint32_t)level;
    }
    g_esp=sp+4;
}

/* Drain the two trailing components first. An empty first channel
 * suppresses the entire operation, including reads of the others. */
void fc_guest_spritefade(void) {
    uint32_t sp=g_esp,owner=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    uint32_t shade=aux_word(owner+108);
    g_eax=fc_frame_low8(g_eax,aux_byte(shade+9));
    aux_test8(g_eax);
    if ((uint8_t)g_eax) {
        g_eax=MEM32(sp+8);
        for (unsigned i=11;i>=9;--i) {
            if (i<11) shade=aux_word(owner+108);
            if (i==9) g_edx=shade;
            uint32_t channel=aux_byte(shade+i);
            g_ecx=fc_frame_low8(g_ecx,channel);
            aux_test8(channel);
            if (!channel) continue;
            if (i>9) g_edx=channel;
            if ((int32_t)g_eax<=(int32_t)channel) {
                player_flags(FK_NARROW(FK_CMP,24),channel<<24,g_eax<<24,channel<(uint8_t)g_eax);
                g_ecx=fc_frame_low8(g_ecx,channel-g_eax);
                aux_store8(shade+i,g_ecx);
                break;
            }
            player_sub(g_eax,channel);
            if (i>9) g_eax-=channel;
            aux_store8(shade+i,0);
        }
    }
    g_esp=sp+4;
}

void fc_guest_rangemix(void) {
    uint32_t sp=g_esp,span=aux_word(0x50e368);
    aux_store(MEM32(sp+4),(uint32_t)((int32_t)(span<<8)/608));
    g_eax=MEM32(sp+8);
    if ((int32_t)span<0x1a000) {
        g_ecx=span;
        g_edx=0;
        player_test(0);
    } else {
        int32_t v=(int32_t)((span-0x1a000u)<<8);
        g_edx=(uint32_t)(v/192);
        g_ecx=v<0;
        player_add(g_edx-g_ecx,g_ecx);
    }
    aux_store(g_eax,g_edx);
    g_esp=sp+4;
}

void fc_guest_stancebox(void) {
    uint32_t sp=g_esp,actor=MEM32(sp+4);
    uint32_t state=aux_word(actor+PC_ACTOR_PLAYER);
    uint32_t centre=MEM32(sp+8)?204:294;
    g_ecx=aux_word(state+PC_PLAYER_BOX)+PC_BOX_FIRST;
    g_edx=centre+25;
    g_eax=centre-25;
    player_add(centre,0u-25);
    aux_store16(g_ecx+PC_BOX_CENTER+2,g_edx);
    aux_store16(g_ecx+PC_BOX_EXTENT+2,g_eax);
    g_esp=sp+4;
}

/* First match in roster order. Compare the unsigned 16-bit actor number
 * to the entire request. A signed carrier number of -1 cannot match 65535. */
void fc_guest_find_actor_by_number(void) {
    uint32_t sp=g_esp;
    g_eax=aux_word(PC_ACTOR_HEAD);
    while (g_eax) {
        g_ecx=MEM32(sp+4);
        g_edx=aux_half(g_eax+PC_ACTOR_NUMBER);
        if (g_edx==g_ecx) break;
        g_eax=aux_word(g_eax+PC_ACTOR_NEXT);
    }
    if (g_eax) player_sub(g_edx,g_ecx);
    else player_test(0);
    g_esp=sp+4;
}

void fc_guest_codemix(void) {
    uint32_t x=MEM32(g_esp+4);
    for (unsigned i=0;i<10;++i) {
        x<<=1;
        x^=(x>>3)&0x800;
        x^=(x>>5)&0x40;
        x^=(x>>2)&0x8000;
        g_edx=(x>>16)&1;
        x^=g_edx;
    }
    g_eax=x;
    g_ecx=0;
    player_flags(FK_DEC,1,1,0);
    g_esp+=4;
}

/* Directional area query. Clear both gates even if another query had
 * already armed them. The vertical component stays with the caller. */
void fc_guest_areacone(void) {
    uint32_t sp=g_esp,in=MEM32(sp+20);
    aux_store16(0x4a13c0,(uint32_t)((int32_t)aux_word(in)>>4));
    uint32_t z=aux_word(in+8);
    aux_store16(0x4a13c4,(uint32_t)((int32_t)z>>4));
    g_eax=(uint32_t)((int32_t)MEM32(sp+24)>>4);
    aux_store16(0x4a13cc,g_eax);
    aux_store(0x4a13e8,MEM32(sp+16));
    g_eax=MEM32(sp+12);
    g_ecx=MEM32(sp+8);
    g_edx=MEM32(sp+4);
    aux_store8(0x4a13ec,1);
    player_shift((uint32_t)((int32_t)MEM32(sp+24)>>4),(MEM32(sp+24)>>3)&1);
    AUX_CALL(sp,0x42f43f,FC_ENTRY(fc_guest_effectarea),g_edx,g_ecx,g_eax,MEM32(sp+28));
    g_eax=0;
    aux_store8(0x4a13ec,0);
    aux_store(0x4a13e8,0);
    g_esp=sp+4;
}

void fc_guest_distancexz(void) {
    uint32_t sp=g_esp,a=MEM32(sp+4),b=MEM32(sp+8);
    MEM32(sp-12)=g_esi;
    uint32_t z=aux_word(a+8);
    g_esi=aux_word(b+8);
    uint32_t x=aux_word(a);
    MEM32(sp-8)=z-g_esi;
    g_edx=aux_word(b);
    g_ecx=sp-8;
    g_eax=x-g_edx;
    MEM32(sp-4)=g_eax;
    player_sub(x,g_edx);
    AUX_CALL(sp-12,0x457c07,FC_ENTRY(fc_guest_distance2),g_ecx);
    g_esi=MEM32(sp-12);
    player_add(sp-8,8);
    g_esp=sp+4;
}

/* After campaign loss the player and proxy forward only the later sweep
   release to their original handlers. See pba_campaign_loss. */
static void aux_forward(uint32_t site,recomp_func_t callback) {
    uint32_t sp=g_esp;
    if (MEM32(sp+4)==FC_ACTOR_RELEASE_METHOD) {
        g_eax=MEM32(sp+16);
        g_ecx=MEM32(sp+12);
        g_edx=MEM32(sp+8);
        player_sub(FC_ACTOR_RELEASE_METHOD,FC_ACTOR_RELEASE_METHOD);
        AUX_CALL(sp,site,callback,FC_ACTOR_RELEASE_METHOD,g_edx,g_ecx,g_eax);
    } else {
        g_eax=0;
        player_test(0);
    }
    g_esp=sp+4;
}
void fc_guest_forwardpilot(void) { aux_forward(0x44788b,FC_ENTRY(fc_guest_player_mech_method)); }
void fc_guest_forwardactor(void) { aux_forward(0x4478bb,FC_ENTRY(fc_guest_common_actor_method)); }

/* The input boundary samples both slots, always in player order. */
void fc_guest_sampleplayers(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_sample_input();
#endif
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    player_test(0);
    for (g_edi=0;g_edi<PC_INPUT_PLAYERS;++g_edi) {
        g_esi=pc_input_word(g_edi);
        AUX_CALL(sp-8,0x44660a,FC_ENTRY(fc_guest_inputactions),g_edi);
        aux_store(g_esi,g_eax);
        player_sub(g_esi+4,pc_input_word(PC_INPUT_PLAYERS));
    }
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* The optional finalizer can change the links. Reread them afterwards.
 * The duplicated end-node updates are observable memory operations. */
void fc_guest_descriptordrop(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    g_eax=aux_word(g_esi+8);
    if (g_eax) {
        player_test(g_eax);
        AUX_CALL(sp-4,0x44ac6d,NULL,g_esi);
    }
    g_eax=aux_word(g_esi+16);
    if (g_eax) {
        g_ecx=aux_word(g_esi+12);
        aux_store(g_eax+12,g_ecx);
    } else {
        g_eax=aux_word(g_esi+12);
        aux_store(0x4a2c4c,g_eax);
        if (g_eax) aux_store(g_eax+16,0);
    }
    g_eax=aux_word(g_esi+12);
    player_test(g_eax);
    if (g_eax) {
        g_edx=aux_word(g_esi+16);
        aux_store(g_eax+16,g_edx);
        AUX_CALL(sp-4,0x44aca2,FC_ENTRY(fc_guest_poolfree),g_esi);
    } else {
        g_eax=aux_word(g_esi+16);
        aux_store(0x4a2c48,g_eax);
        player_test(g_eax);
        if (g_eax) aux_store(g_eax+12,0);
        AUX_CALL(sp-4,0x44acc0,FC_ENTRY(fc_guest_poolfree),g_esi);
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_descriptorclear(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=aux_word(0x4a2c4c);
    while (g_esi) {
        player_test(g_esi);
        g_eax=g_esi;
        g_esi=aux_word(g_eax+12);
        AUX_CALL(sp-4,0x44ace1,FC_ENTRY(fc_guest_descriptordrop),g_eax);
    }
    player_test(0);
    aux_store(0x4a2c4c,0);
    aux_store(0x4a2c48,0);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* The incoming RPNS descriptor supersedes the old descriptor with the
 * same key. Publish the new data pointer only after registration. */
void fc_guest_register_rpns(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    AUX_CALL(sp-4,0x43b136,FC_ENTRY(fc_guest_descriptorhas),g_esi);
    aux_test8(g_eax);
    if ((uint8_t)g_eax) {
        g_eax=aux_word(g_esi+28);
        g_ecx=aux_word(g_esi+24);
        AUX_CALL(sp-4,0x43b14a,FC_ENTRY(fc_guest_descriptorfind),g_ecx,g_eax);
        AUX_CALL(sp-4,0x43b153,FC_ENTRY(fc_guest_descriptordrop),g_eax);
    }
    AUX_CALL(sp-4,0x43b15c,FC_ENTRY(fc_guest_descriptoradd),g_esi);
    g_edx=aux_word(g_esi);
    aux_store(PC_RPNS_BASE,g_edx);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* Apply player health loss and the separate screen shake and meter scales.
 * Keep the original division domain. Zero capacity is invalid game data. */
#ifdef FC_DESKTOP_PLAYER
extern int fc_dev_block_player(unsigned actor);
#endif
static inline int aux_protected(uint32_t actor) {
#ifdef FC_DESKTOP_PLAYER
    return fc_dev_block_player(actor);
#else
    (void)actor;
    return 0;
#endif
}
void fc_guest_reducehealth(void) {
    uint32_t sp=g_esp;
    g_ecx=MEM32(sp+8);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    g_esi=MEM32(sp+4);
    player_test(g_ecx);
    g_eax=fc_frame_low16(g_eax,aux_half(g_esi+PC_ACTOR_HEALTH));
    MEM32(sp-12)=g_edi;
    g_ebx=(uint32_t)(int16_t)g_eax;
    if ((int32_t)g_ecx<=0) goto done;
    g_edx=aux_word(g_esi+PC_ACTOR_PLAYER);
    g_edi=aux_i8(g_edx+PC_PLAYER_INDEX);
    uint32_t gate=aux_byte(PC_PLAYER_OVERRIDE+g_edi);
    player_flags(FK_NARROW(FK_CMP,24),gate<<24,0,0);
    if (gate || aux_protected(g_esi)) goto done;
    uint32_t shield=aux_half(g_edx+PC_PLAYER_PROTECTION);
    player_flags(FK_NARROW(FK_CMP,16),shield<<16,0,0);
    FcPlayerDeduction loss=fc_player_deduction(g_eax,g_ecx,(int16_t)shield);
    if (!loss.apply) goto done;
    uint32_t proxy=aux_word(g_esi+PC_ACTOR_PROXY);
    g_eax=loss.remaining;
    aux_store16(g_esi+PC_ACTOR_HEALTH,g_eax);
    aux_store16(proxy+PC_ACTOR_HEALTH,g_eax);
    int16_t maximum=(int16_t)aux_half(g_esi+PC_ACTOR_MAX_HEALTH);
    g_edi=aux_word(g_esi+PC_ACTOR_PLAYER);
    int16_t previous=(int16_t)aux_half(g_edi+PC_PLAYER_IMPACT);
    FcDamageFeedback feedback=fc_damage_feedback(g_ecx,maximum,previous);
    g_ecx=feedback.stored;
    aux_store16(g_edi+PC_PLAYER_IMPACT,g_ecx);
    g_ecx=aux_word(PC_SESSION);
    g_edx=aux_word(g_ecx+PC_SESSION_MODE);
    g_eax=fc_damage_shake(feedback,g_edx!=0);
    player_test(g_edx);
    if (g_edx) {
        g_edx=0;
        player_shift(g_eax,feedback.shake&1);
    }
    AUX_CALL(sp-12,0x4467d1,FC_ENTRY(fc_guest_viewshake),g_esi,g_eax);
    g_eax=fc_frame_low8(g_eax,aux_byte(g_esi+PC_ACTOR_BANDS));
    aux_test8(g_eax);
    if ((uint8_t)g_eax) {
        uint32_t flags=aux_word(g_esi+PC_ACTOR_FLAGS);
        player_flags(FK_TEST,flags,FC_ACTOR_SKIP_BANDS,0);
        if (!(flags&FC_ACTOR_SKIP_BANDS)) AUX_CALL(sp-12,0x4467eb,FC_ENTRY(fc_guest_healthrefresh),g_esi,g_ebx);
    }
done:
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* Rider, support and history are held in the actor call frame. Read
   positions in observed order. The position callbacks below may move the
   rider again after the first translation. */
static void carry_translation(void) {
    uint32_t support_x=aux_word(g_ebx+PC_ACTOR_X);
    uint32_t last_x=aux_word(g_edi+PC_LAST_SUPPORT_X);
    uint32_t rider_x=aux_word(g_esi+PC_ACTOR_X);
    FcCarryAxis x=fc_carry_axis(rider_x,last_x,support_x);
    g_eax=x.delta;
    g_edx=aux_word(g_esi+PC_ACTOR_Z);
    g_ecx=x.position;
    aux_store(g_esi+PC_ACTOR_X,g_ecx);
    uint32_t support_z=aux_word(g_ebx+PC_ACTOR_Z);
    g_ebp=aux_word(g_edi+PC_LAST_SUPPORT_Z);
    FcCarryAxis z=fc_carry_axis(g_edx,g_ebp,support_z);
    g_ecx=z.delta;
    player_add(g_edx,g_ecx);
    g_edx=z.position;
    aux_store(g_esi+PC_ACTOR_Z,g_edx);
}

static void carry_rotation(uint32_t sp) {
    AUX_CALL(sp-32,0x443d8e,NULL,15,g_ebx,0,0);
    g_edx=aux_i16(g_edi+PC_LAST_SUPPORT_YAW);
    g_ebp=fc_carry_turn((int16_t)g_edx,g_eax);
    MEM32(sp+4)=g_eax;
    if (!g_ebp) return;

    g_ecx=g_esi+0xa8;
    g_edx=g_esi+0xa0;
    FcRiderHeading heading=fc_carry_heading((uint16_t)aux_half(g_esi+PC_ACTOR_HEADING),g_ebp);
    player_flags(FK_TEST,fc_frame_low16(g_eax,heading.combined),FC_YAW_MASK,0);
    g_eax=heading.heading;
    aux_store16(g_esi+PC_ACTOR_HEADING,g_eax);
    AUX_CALL(sp-32,0x443dce,FC_ENTRY(fc_guest_sincos),g_eax,g_edx,g_ecx);

    /* Rotate the previous separation in place, keeping a second copy
       for subtraction. Neither copy can be cached across the call. */
    g_eax=aux_word(g_edi+PC_LAST_RIDER_X);
    g_ecx=aux_word(g_edi+PC_LAST_SUPPORT_X);
    g_edx=aux_word(g_edi+PC_LAST_SUPPORT_Z);
    g_eax-=g_ecx;
    g_ecx=aux_word(g_edi+PC_LAST_RIDER_Z)-g_edx;
    MEM32(sp-8)=MEM32(sp-16)=g_eax;
    MEM32(sp-4)=MEM32(sp-12)=g_ecx;
    g_ecx=sp-16;
    player_sub(0,g_ebp);
    g_ebp=0u-g_ebp;
    AUX_CALL(sp-32,0x443dfe,FC_ENTRY(fc_guest_audio_rotate),g_ebp,g_ecx);
    g_ebp=aux_word(g_esi+PC_ACTOR_X);
    g_ecx=aux_word(g_esi+PC_ACTOR_Z);
    FcCarryAxis x=fc_carry_axis(g_ebp,MEM32(sp-8),MEM32(sp-16));
    FcCarryAxis z=fc_carry_axis(g_ecx,MEM32(sp-4),MEM32(sp-12));
    g_ebp=x.position;
    g_eax=z.delta;
    g_edx=MEM32(sp-4);
    g_ecx=z.position;
    aux_store(g_esi+PC_ACTOR_X,g_ebp);
    aux_store(g_esi+PC_ACTOR_Z,g_ecx);
}

static void carry_snapshot(uint32_t sp) {
    g_ecx=aux_word(g_ebx+PC_ACTOR_X);
    g_eax=MEM32(sp+4);
    aux_store(g_edi+PC_LAST_SUPPORT_X,g_ecx);
    g_edx=aux_word(g_ebx+PC_ACTOR_Z);
    aux_store(g_edi+PC_LAST_SUPPORT_Z,g_edx);
    /* A first contact samples here. A continuing contact whose earlier
       method returned exactly 9999 also requests the second sample. */
    if (g_eax==FC_SUPPORT_UNSAMPLED) {
        player_sub(g_eax,FC_SUPPORT_UNSAMPLED);
        AUX_CALL(sp-32,0x443e52,NULL,15,g_ebx,0,0);
        MEM32(sp+4)=g_eax;
    }
    aux_store16(g_edi+PC_LAST_SUPPORT_YAW,MEM32(sp+4));
    g_ecx=aux_word(g_esi+PC_ACTOR_X);
    aux_store(g_edi+PC_LAST_RIDER_X,g_ecx);
    g_edx=aux_word(g_esi+PC_ACTOR_Z);
    aux_store(g_edi+PC_LAST_RIDER_Z,g_edx);
}

void fc_guest_carrysupport(void) {
    uint32_t sp=g_esp;
    MEM32(sp-20)=g_ebx;
    g_ebx=MEM32(sp+8);
    MEM32(sp-24)=g_ebp;
    MEM32(sp-28)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-32)=g_edi;
    MEM32(sp+4)=FC_SUPPORT_UNSAMPLED;
    g_edi=aux_word(g_esi+PC_ACTOR_PLAYER)+PC_PLAYER_SUPPORT_HISTORY;
    if (g_ebx && aux_word(g_esi+PC_ACTOR_SUPPORT)==g_ebx) {
        carry_translation();
        carry_rotation(sp);
    }
    aux_store(g_esi+PC_ACTOR_SUPPORT,g_ebx);
    if (g_ebx) carry_snapshot(sp);
    g_edi=MEM32(sp-32);
    g_esi=MEM32(sp-28);
    g_ebp=MEM32(sp-24);
    g_ebx=MEM32(sp-20);
    player_add(sp-16,16);
    g_esp=sp+4;
}

/* The two local views share a pilot's yaw. Each live camera gets
   the same framing preset and its own distance and pitch limits. */
void fc_guest_paircamera(void) {
    const uint32_t sp=g_esp,top=sp-28;
    g_ecx=aux_word(PC_ACTIVATION_CENTER);
    g_eax=aux_i8(g_ecx+PC_CENTER_PRESET);
    MEM32(sp-16)=g_ebx;
    MEM32(sp-20)=g_ebp;
    g_ebp=aux_i16(g_ecx+0xee);
    MEM32(sp-24)=g_esi;
    MEM32(sp-28)=g_edi;
    g_edi=0x48c294+20*g_eax;
    g_ebx=fc_frame_low8(g_ebx,1);
    for (g_esi=0x511fd0;g_esi<0x511fd8;g_esi+=4) {
        g_eax=aux_word(g_esi);
        if (!g_eax) continue;
        g_eax=aux_word(g_eax+0xac);
        g_ecx+=0x50;
        uint32_t distance=aux_word(g_eax+0xbc);
        uint32_t limit=aux_i16(g_eax+0xa8);
        uint32_t focus=aux_word(g_edi+4);
        g_edx=aux_i16(g_edi);
        g_eax=aux_i16(g_edi+2);
        player_add(g_edx,g_ebp);
        g_edx+=g_ebp;
        AUX_CALL(top,0x4453b8,FC_ENTRY(fc_guest_viewpoint),g_ecx,g_ebp,g_edx,g_eax,focus,g_edi+8,top+16,limit,distance);
        g_eax=aux_word(g_esi);
        g_ecx=aux_word(g_eax+0xac);
        g_edx=aux_i8(g_ecx+0xac);
        AUX_CALL(top,0x4453d0,FC_ENTRY(fc_guest_viewselect),g_edx);
        g_eax=top+16;
        AUX_CALL(top,0x4453dd,FC_ENTRY(fc_guest_viewplace),g_eax);
        g_ecx=aux_i16(g_edi+2);
        AUX_CALL(top,0x4453ed,FC_ENTRY(fc_guest_vieworient),g_ebp,g_ecx,0);
        g_edx=aux_word(g_esi);
        g_eax=aux_word(g_edx+0xac);
        aux_store8(g_eax+0xa7,g_ebx);
        g_ecx=aux_word(g_esi);
        g_edx=aux_word(g_ecx+0xac);
        aux_store8(g_edx+0xa6,g_ebx);
        g_eax=aux_word(g_esi);
        g_ecx=aux_word(g_eax+0xac);
        aux_store16(g_ecx+0xaa,0);
        g_ecx=aux_word(PC_ACTIVATION_CENTER);
    }
    g_edi=MEM32(sp-28);
    g_esi=MEM32(sp-24);
    g_ebp=MEM32(sp-20);
    g_ebx=MEM32(sp-16);
    player_add(sp-12,12);
    g_esp=sp+4;
}

/* Fill the class-seven request in the caller's stack. Some bytes in
   this record are padding. Do not initialize unrelated spill slots. */
void fc_guest_spawnclassseven(void) {
    const uint32_t sp=g_esp,top=sp-100,req=top+8;
    MEM32(top+16)=top+24;
    uint32_t source=MEM32(sp+16);
    MEM32(sp-96)=g_ebx;
    g_edx=0;
    uint32_t kind=aux_half(source+0x14)|0x8000;
    uint32_t variant=aux_byte(source+0x16);
    MEM32(sp-100)=g_esi;
    MEM32(req)=pc_constructed_callback(FC_CLASS_SPLIT);
    MEM32(req+4)=0;
    MEM32(req+12)=0;
    MEM32(req+16)=kind;
    if (variant==18) MEM32(req+16)=kind|0x4000;
    uint32_t first=aux_byte(source+0x17);
    uint32_t props=aux_word(source+0x24);
    MEM8(top+0x35)=first;
    MEM8(top+0x34)=aux_byte(source+0x18);
    MEM32(top+0x2c)=(MEM32(sp+28)&~0x100u)|8|(props&0x100);
    uint32_t spec=MEM32(sp+4);
    MEM8(top+0x1c)=FC_CLASS_SPLIT;
    MEM16(top+0x30)=40;
    uint32_t id=aux_half(spec);
    uint32_t index=aux_byte(spec+14);
    MEM16(top+0x32)=id;
    MEM8(top+0x36)=0;
    MEM32(top+0x50)=aux_i16(spec+2)<<4;
    MEM8(top+0x3a)=0;
    MEM32(top+0x4c)=aux_i16(spec+10)<<4;
    MEM8(top+0x3b)=0;
    MEM8(top+0x37)=0;
    g_esi=aux_word(aux_word(MEM32(sp+8)));
    MEM8(top+0x60)=index;
    MEM32(top+0x5c)=source;
    g_ebx=aux_byte(spec+18);
    player_test(0);
    uint32_t pos=MEM32(sp+12);
    MEM32(top+0x58)=MEM32(sp+20);
    MEM32(top+0x3c)=g_esi;
    MEM32(top+0x54)=g_ebx;
    uint32_t x=aux_word(pos);
    MEM8(top+0x38)=0;
    MEM32(top+0x20)=x;
    MEM32(top+0x40)=0;
    uint32_t y=aux_word(pos+4);
    MEM32(top+0x44)=0;
    MEM32(top+0x24)=y;
    g_ecx=req;
    g_eax=aux_word(pos+8);
    MEM32(top+0x28)=g_eax;
    MEM32(top+0x48)=0;
    AUX_CALL(top,0x44d691,FC_ENTRY(fc_guest_createactor),req);
    g_esi=MEM32(sp-100);
    g_ebx=MEM32(sp-96);
    player_add(sp-92,92);
    g_esp=sp+4;
}

static inline uint32_t aux_last_cell(uint32_t rows) {
    int64_t product=(int64_t)(int32_t)rows*(int32_t)aux_word(PC_PROP_COLUMNS);
    /* DEC preserves the carry set by the signed product. */
    player_flags(FK_DEC,(uint32_t)product,1,product!=(int32_t)product);
    return (uint32_t)product-1;
}

static void aux_release_prop_voice(uint32_t sp) {
    g_eax=fc_frame_low8(g_eax,aux_byte(g_esi+PC_PROP_SOUND));
    aux_test8(g_eax);
    if (!(uint8_t)g_eax) return;
    g_ecx=aux_i8(g_esi+PC_PROP_VOICE_SLOT);
    player_test(g_ecx);
    if ((int32_t)g_ecx<0) return;
    g_edi=aux_word(g_ebp);
    g_edx=1u<<(g_ecx&31);
    g_edi|=g_edx;
    aux_store(g_ebp,g_edi);
    g_eax=aux_i8(g_ebp+8*g_ecx+10);
    g_ecx=aux_half(g_esi+PC_PROP_NUMBER)|0x40000000u;
    player_test(g_ecx);
    AUX_CALL(sp-20,0x42fbe8,FC_ENTRY(fc_guest_channelstop),g_ecx,g_eax);
    g_edx=MEM32(sp-4);
}

/* Find the predecessor again after releasing the voice. Under pressure
   keep draining the head, but stop the entire pass after the first
   removal behind a surviving prop. */
static int aux_unlink_expired(uint32_t sp) {
    g_eax=aux_word(PC_PROP_GRID);
    g_edi=aux_word(pc_prop_cell(g_eax,g_edx));
    player_sub(g_esi,g_edi);
    if (g_esi==g_edi) {
        g_ecx=aux_word(g_esi+PC_PROP_NEXT);
        g_eax=g_esi;
        g_esi=aux_word(PC_PROP_GRID);
        aux_store(pc_prop_cell(g_esi,g_edx),g_ecx);
        g_ecx=aux_word(PC_PROP_GRID);
        g_esi=aux_word(pc_prop_cell(g_ecx,g_edx));
        g_edx=aux_word(PC_PROP_POOL);
        AUX_CALL(sp-20,0x42fc1f,FC_ENTRY(fc_guest_coordbase),g_edx,g_eax);
    } else {
        for (;;) {
            g_eax=aux_word(g_edi+PC_PROP_NEXT);
            player_sub(g_eax,g_esi);
            if (g_eax==g_esi) break;
            g_edi=g_eax;
        }
        g_eax=aux_word(g_esi+PC_PROP_NEXT);
        aux_store(g_edi+PC_PROP_NEXT,g_eax);
        g_ecx=aux_word(PC_PROP_POOL);
        AUX_CALL(sp-20,0x42fc4b,FC_ENTRY(fc_guest_coordbase),g_ecx,g_esi);
        g_esi=g_edi;
        aux_test8(g_ebx);
        if ((uint8_t)g_ebx) return 1;
        g_esi=aux_word(g_esi+PC_PROP_NEXT);
    }
    g_edx=MEM32(sp-4);
    player_test(g_esi);
    return 0;
}

/* A future deadline skips one prop. A swing or a negative deadline
   ends this cell's scan, even if a later prop is already overdue. */
static int aux_expire_cell(uint32_t sp) {
    g_esi=aux_word(pc_prop_cell(g_eax,g_edx));
    player_test(g_esi);
    while (g_esi) {
        uint32_t flags=aux_byte(g_esi+PC_PROP_FLAGS);
        fc_frame_test8(flags,FC_PROP_SWING);
        if (flags&FC_PROP_SWING) break;
        g_eax=aux_word(g_esi+PC_PROP_DEADLINE);
        player_test(g_eax);
        if ((int32_t)g_eax<0) break;
        uint32_t tick=aux_word(PC_MISSION_CLOCK);
        player_sub(g_eax,tick);
        if ((int32_t)g_eax>(int32_t)tick) {
            g_esi=aux_word(g_esi+PC_PROP_NEXT);
            player_test(g_esi);
            continue;
        }
        aux_release_prop_voice(sp);
        if (aux_unlink_expired(sp)) return 1;
    }
    return 0;
}

void fc_guest_expireprops(void) {
    const uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    g_eax=aux_word(PC_PROP_GRID);
    MEM32(sp-8)=g_ebx;
    MEM32(sp-12)=g_ebp;
    MEM32(sp-16)=g_esi;
    MEM32(sp-20)=g_edi;
    player_test(g_eax);
    if (!g_eax) goto done;
    g_edx=aux_word(PC_PROP_ROWS);
    g_ebp=aux_word(PC_PROP_AUDIO);
    g_edx=aux_last_cell(g_edx);
    MEM32(sp-4)=g_edx;
    if ((int32_t)g_edx<0) goto done;
    g_ebx=fc_frame_low8(g_ebx,MEM8(sp+8));
    for (;;) {
        g_ecx=MEM32(sp+4);
        g_esi=aux_word(pc_prop_cell(g_eax,g_edx)+PC_PROP_CELL_STAMP);
        player_sub(g_esi,g_ecx);
        if ((int32_t)g_esi<=(int32_t)g_ecx && aux_expire_cell(sp)) break;
        player_flags(FK_DEC,g_edx,1,g_flag_cf);
        MEM32(sp-4)=--g_edx;
        if ((int32_t)g_edx<0) break;
        g_eax=aux_word(PC_PROP_GRID);
    }
done:
    g_edi=MEM32(sp-20);
    g_esi=MEM32(sp-16);
    g_ebp=MEM32(sp-12);
    g_ebx=MEM32(sp-8);
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

/* The first matching number wins. Search cells backwards, each chain
   forwards. Keep the matching prop in ECX and its predecessor in EAX. */
static int aux_find_prop(uint32_t sp) {
    g_ebx=aux_word(PC_PROP_GRID);
    g_edi=MEM32(sp+4);
    g_edx=pc_prop_cell(g_ebx,g_esi);
    do {
        g_ecx=aux_word(g_edx);
        g_eax=0;
        while (g_ecx) {
            g_ebp=aux_half(g_ecx+PC_PROP_NUMBER);
            player_sub(g_ebp,g_edi);
            if (g_ebp==g_edi) return 1;
            g_eax=g_ecx;
            g_ecx=aux_word(g_ecx+PC_PROP_NEXT);
        }
        --g_esi;
        g_edx-=PC_PROP_CELL_BYTES;
        player_test(g_esi);
    } while ((int32_t)g_esi>=0);
    return 0;
}

static void aux_remove_prop(uint32_t top) {
    player_test(g_eax);
    if (!g_eax) {
        g_eax=aux_word(g_ecx+PC_PROP_NEXT);
        aux_store(pc_prop_cell(g_ebx,g_esi),g_eax);
        g_eax=aux_word(PC_PROP_POOL);
        AUX_CALL(top,0x42fdc2,FC_ENTRY(fc_guest_coordbase),g_eax,g_ecx);
    } else {
        g_edx=aux_word(g_ecx+PC_PROP_NEXT);
        aux_store(g_eax+PC_PROP_NEXT,g_edx);
        g_eax=aux_word(PC_PROP_POOL);
        AUX_CALL(top,0x42fddc,FC_ENTRY(fc_guest_coordbase),g_eax,g_ecx);
    }
}

/* A negative lifetime disables expiry. A positive lifetime counts
   seconds from now. Both replace the swing parameters in place. */
static void aux_prop_lifetime(uint32_t sp) {
    g_edx=MEM32(sp+12);
    player_test(g_edx);
    if (!g_edx) {
        aux_remove_prop(sp-16);
        return;
    }
    if ((int32_t)g_edx<0) aux_store(g_ecx+PC_PROP_DEADLINE,UINT32_MAX);
    else {
        g_eax=aux_word(PC_MISSION_CLOCK);
        g_edx=g_eax+FC_PROP_HZ*g_edx;
        aux_store(g_ecx+PC_PROP_DEADLINE,g_edx);
    }
    g_eax=fc_frame_low8(g_eax,aux_byte(g_ecx+PC_PROP_FLAGS));
    fc_frame_test8(g_eax,~FC_PROP_SWING);
    g_eax&=~(uint32_t)FC_PROP_SWING;
    aux_store8(g_ecx+PC_PROP_FLAGS,g_eax);
}

static void aux_prop_animation_rate(uint32_t sp) {
    g_esi=MEM32(sp+12);
    g_eax=fc_frame_low8(g_eax,aux_byte(g_ecx+PC_PROP_FLAGS));
    FcPropRate rate=fc_props_script_rate((int32_t)g_esi);
    if (rate.paused) {
        g_eax|=FC_PROP_PAUSED;
        aux_test8(g_eax);
        aux_store8(g_ecx+PC_PROP_FLAGS,g_eax);
    } else {
        fc_frame_test8(g_eax,~FC_PROP_PAUSED);
        g_eax&=~(uint32_t)FC_PROP_PAUSED;
        aux_store8(g_ecx+PC_PROP_FLAGS,g_eax);
        g_eax=rate.interval;
        g_edx=rate.remainder;
        aux_store8(g_ecx+PC_PROP_ANIM_TICKS,g_eax);
    }
}

static void aux_prop_visibility(uint32_t sp) {
    g_eax=MEM32(sp+12);
    int enable=g_eax!=0;
    g_eax=fc_frame_low8(g_eax,aux_byte(g_ecx+PC_PROP_FLAGS));
    if (enable) {
        fc_frame_test8(g_eax,~FC_PROP_HIDDEN);
        g_eax&=~(uint32_t)FC_PROP_HIDDEN;
    } else {
        g_eax|=FC_PROP_HIDDEN;
        aux_test8(g_eax);
    }
    aux_store8(g_ecx+PC_PROP_FLAGS,g_eax);
}

static void aux_apply_prop_edit(uint32_t sp) {
    uint32_t command=MEM32(sp+8);
    player_sub(command,FC_PROP_LIFETIME);
    g_edx=command-FC_PROP_LIFETIME;
    if (command==FC_PROP_LIFETIME) {
        aux_prop_lifetime(sp);
        return;
    }
    player_flags(FK_DEC,g_edx,1,g_flag_cf);
    --g_edx;
    if (command==FC_PROP_ANIMATION_RATE) {
        aux_prop_animation_rate(sp);
        return;
    }
    player_flags(FK_DEC,g_edx,1,g_flag_cf);
    --g_edx;
    if (command==FC_PROP_VISIBILITY) aux_prop_visibility(sp);
}

void fc_guest_editprop(void) {
    const uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi;
    g_esi=aux_last_cell(aux_word(PC_PROP_ROWS));
    MEM32(sp-16)=g_edi;
    if ((int32_t)g_esi>=0 && aux_find_prop(sp)) aux_apply_prop_edit(sp);
    fc_frame_return(sp);
}

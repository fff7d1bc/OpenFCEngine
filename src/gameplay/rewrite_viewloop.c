/* The PC game loop. Both cameras share one simulation step.
   Use the guest's complete stack frames, including space for both prepared
   views, and preserve the original order of map inputs and submissions. */
#include "core/play_session.h"
#include "gameplay/actors/actor_class.h"
#include "gameplay/actors/rewrite_teleport_layout.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/scripts/rewrite_timer.h"
#include "gameplay/scripts/rewrite_schedule.h"
#include "rewrite_session_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rewrite_viewloop_frame.h"
#include "rendering/rewrite_draw_layout.h"
#ifdef FC_DESKTOP_PLAYER
#include "rendering/opengl/appearance.h"
#endif

enum {
    VL_MAP_SOUND=0x499670, VL_NOTICE=0x4996cc, VL_FROZEN=0x4996d0,
    VL_MENU_KEYS=0x4996e0, VL_EXIT_AGE=0x499730, VL_DISPLAY=0x4a0060,
    VL_MOVIE=0x511c08, VL_WIDTH=0x511d18, VL_HEIGHT=0x511d1c,
    VL_FORMAT=0x511ee0, VL_PAUSED=0x511f68,
    VL_LAYERS=0x511f90, VL_ROLE=0x511fa0
};

void fc_guest_triggerexit(void) {
    const uint32_t sp=g_esp;
    g_ecx=MEM32(sp+4);
    uint32_t state=vl_word(g_ecx+0xac);
    g_eax=vl_i8(state+0xc1);
    uint32_t age=VL_EXIT_AGE+2*g_eax;
    uint32_t started=vl_u16(age);
    fc_frame_cmp16(started,0);
    if (!started) {
        vl_store_half(age,1);
        g_ecx=vl_word(g_ecx+0xac);
        g_eax=vl_low(g_eax,vl_byte(g_ecx+0xde));
        vl_test_al();
        if (!(uint8_t)g_eax)
            VL_CALL(sp,0x405c2e,FC_ENTRY(fc_guest_soundpoint),24,0,0,UINT32_MAX);
    }
    g_esp=sp+4;
}

void fc_guest_flashrange(void) {
    const uint32_t sp=g_esp;
    g_eax=vl_word(PC_PLAYER_COUNT);
    MEM32(sp-4)=g_ebx;
    g_ebx=0;
    player_test(g_eax);
    if ((int32_t)g_eax>0) {
        MEM32(sp-8)=g_edi;
        MEM32(sp-12)=g_esi;
        MEM32(sp-16)=g_ebp;
        g_ebp=MEM32(sp+4);
        g_edi=pc_player_flash(0);
        g_esi=PC_PLAYER_ACTORS;
        do {
            g_eax=vl_word(g_esi);
            player_add(g_eax,PC_ACTOR_X);
            g_eax+=PC_ACTOR_X;
            VL_CALL(sp-16,0x405c64,FC_ENTRY(fc_guest_separation),g_ebp,g_eax);
            if ((int32_t)g_eax>=0x6000) g_ecx=(g_eax-0x6000u)>>8;
            vl_store_half(g_edi,vl_flash_power(g_eax));
            /* Re-read the count after each distance service. */
            g_eax=vl_word(PC_PLAYER_COUNT);
            g_ebx++;
            g_esi+=4;
            g_edi+=PC_PLAYER_FLASH_BYTES;
            player_sub(g_ebx,g_eax);
        } while ((int32_t)g_ebx<(int32_t)g_eax);
        g_ebp=MEM32(sp-16);
        g_esi=MEM32(sp-12);
        g_edi=MEM32(sp-8);
    }
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* Each axis is a signed short. Reversing clears the old velocity, then the
   new step wraps at 16 bits before its one-sided speed limit is applied. */
static void vl_accelerate(uint32_t speed,uint32_t positive,uint32_t negative) {
    if (!positive && !negative) {
        vl_store_half(speed,0);
        return;
    }
    int32_t old=(int16_t)vl_u16(speed);
    if (positive?old<0:old>0) vl_store_half(speed,0);
    uint32_t step=vl_u16(PC_MISSION_DELTA);
    uint32_t before=vl_u16(speed);
    vl_store_half(speed,positive?before+step:before-step);
    int32_t now=(int16_t)vl_u16(speed);
    if (positive?now>512:now<-512) vl_store_half(speed,positive?512u:0xfffffe00u);
}
void fc_guest_panmap(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_map(1);
#endif
    const uint32_t sp=g_esp;
    const uint32_t actor=MEM32(sp+4);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi;
    g_ebx=actor;
    g_esi=vl_word(actor+0xac);
    MEM32(sp-16)=g_edi;
    g_edi=g_esi+0x30;
    g_eax=vl_word(g_edi);
    player_flags(FK_TEST,g_eax,0x02000000,0);
    uint32_t center=g_esi+0x304;
    if (g_eax&0x02000000u) {
        vl_put(center,vl_word(actor+0x50));
        g_edx=vl_word(actor+0x54);
        vl_put(center+4,g_edx);
        g_eax=vl_word(actor+0x58);
        vl_put(center+8,g_eax);
    }
    g_ecx=MEM32(sp+8);
    VL_CALL(sp-16,0x405cea,FC_ENTRY(fc_guest_write_actor_action_mask),g_edi,g_ecx);
    uint32_t held=vl_word(g_edi);
    vl_accelerate(g_esi+0x314,held&0x20000000u,held&0x10000000u);
    vl_accelerate(g_esi+0x316,held&0x80000000u,held&0x40000000u);

    uint32_t y=vl_u16(g_esi+0x314);
    uint32_t dy=vl_xstep(y,vl_word(PC_MISSION_DELTA));
    g_ebp=vl_word(center);
    uint32_t z=vl_word(center+8);
    g_edi=center;
    uint32_t x=vl_u16(g_esi+0x316);
    vl_put(center+8,z+dy);
    g_ecx=vl_xstep(x,vl_word(PC_MISSION_DELTA));
    g_edx=actor+0xa0;
    g_eax=actor+0x50;
    player_add(g_ebp,g_ecx);
    g_ebp+=g_ecx;
    vl_put(center,g_ebp);
    VL_CALL(sp-16,0x405e41,FC_ENTRY(fc_guest_radarframe),actor,g_eax,g_edx);
    VL_CALL(sp-16,0x405e4b,FC_ENTRY(fc_guest_drawtactical),actor,g_edi);
    vl_restore(sp-16);
    g_esp=sp+4;
}

void fc_guest_flashrect(void) {
    const uint32_t sp=g_esp;
    const uint32_t start=vl_word(FC_DRAW_CURSOR),right=MEM32(sp+16)*8;
    vl_put(FC_DRAW_CURSOR,start+FC_DRAW_PACKET_BYTES);
    vl_store_half(start+44,right);
    vl_store_half(start+48,right);
    vl_put(start,0);
    vl_store_half(start+40,0);
    vl_store_half(start+42,0);
    vl_store_half(start+46,0);
    vl_store_half(start+50,1920);
    vl_store_half(start+52,0);
    uint32_t blue=MEM32(sp+12);
    vl_store_half(start+54,1920);
    uint32_t green=MEM32(sp+8);
    vl_store_byte(start+4,60);
    uint32_t red=MEM32(sp+4);
    vl_store_byte(start+6,2);
    vl_store_byte(start+5,7);
    g_eax=start;
    g_ecx=vl_packed(red,green,blue);
    g_edx=red&255;
    player_shift(g_ecx,(blue>>8)&1);
    /* This last store only colors the full-camera additive rectangle.
       Preserve its timing, the per-player flash level and return values. */
    uint32_t tint=g_ecx;
#ifdef FC_DESKTOP_PLAYER
    tint=fc_screen_flash(fc_appearance(),tint);
#endif
    vl_put(start+24,tint);
    g_esp=sp+4;
}

void fc_guest_viewfade(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-8)=g_edi;
    uint32_t age=VL_EXIT_AGE+2*g_esi;
    g_eax=vl_half(g_eax,vl_u16(age));
    if ((uint16_t)g_eax) {
        fc_frame_cmp16(g_eax,900);
        if ((int16_t)g_eax>=900) vl_put(PC_PHASE,FC_PHASE_RETRY);
        else {
            g_ecx=vl_word(PC_MISSION_DELTA);
            player_add(g_ecx,g_eax);
            g_ecx+=g_eax;
            vl_store_half(age,g_ecx);
        }
    } else {
        /* Range effects and teleports share a flash level. An active exit
           takes precedence and leaves this player's level untouched. */
        uint32_t intensity=pc_player_flash(g_esi);
        g_ecx=vl_half(g_ecx,vl_u16(intensity));
        vl_test_word(g_ecx);
        if ((uint16_t)g_ecx) {
            g_edi=vl_word(PC_MISSION_DELTA);
            g_edx=vl_half_time(g_edi);
            g_eax=vl_decay((uint32_t)(int16_t)g_ecx,g_edi);
            player_test(g_eax);
            vl_store_half(intensity,g_eax);
            if (g_eax) {
                g_eax=vl_shade(g_eax);
                g_ecx=MEM8(sp+8)?160:0;
                player_add(g_ecx,160);
                g_ecx+=160;
                VL_CALL(sp-8,0x407644,FC_ENTRY(fc_guest_flashrect),g_eax,g_eax,g_eax,g_ecx);
            }
        }
    }
    g_edi=MEM32(sp-8);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

/* A positive script countdown can cross zero here. Disable it before
   notifying actors, since their callbacks can affect what happens next.
   Campaign results and the Precinct Assault board follow different paths. */
static int vl_advance_mission_countdown(uint32_t frame) {
    g_eax=vl_low(g_eax,vl_byte(VL_FROZEN));
    vl_test_al();
    if ((uint8_t)g_eax) return 0;
    uint32_t phase=vl_word(PC_PHASE);
    player_sub(phase,FC_PHASE_PLAY);
    if (phase!=FC_PHASE_PLAY) return 0;
    VL_NOARGS(frame,0x407ffc,FC_ENTRY(fc_guest_streamservice));
    g_eax=vl_word(PC_MISSION_COUNTDOWN);
    player_test(g_eax);
    if ((int32_t)g_eax<=0) return 0;
    g_eax-=vl_word(PC_MISSION_DELTA);
    player_test(g_eax);
    vl_put(PC_MISSION_COUNTDOWN,g_eax);
    if ((int32_t)g_eax>0) return 0;
    g_eax=vl_word(PC_SESSION);
    vl_put(PC_MISSION_COUNTDOWN,UINT32_MAX);
    uint32_t mission=vl_word(g_eax+PC_SESSION_MODE);
    player_sub(mission,FC_SESSION_ASSAULT);
    if (mission!=FC_SESSION_ASSAULT) {
        vl_put(PC_PHASE,FC_PHASE_RESULT);
        return 0;
    }
    g_edi=128;
    /* Mark both active players and their proxies. Read each player
       slot after the notification, before changing either actor's flags. */
    for (g_esi=PC_PLAYER_ACTORS;g_esi<PC_PLAYER_ACTORS+8;g_esi+=4) {
        g_eax=vl_word(g_esi);
        player_test(g_eax);
        if (!g_eax) continue;
        VL_CALL(frame,0x408045,FC_ENTRY(fc_guest_soundloop),39,g_eax);
        g_eax=vl_word(g_esi);
        g_edx=vl_word(g_eax+PC_ACTOR_FLAGS)|g_edi;
        vl_put(g_eax+PC_ACTOR_FLAGS,g_edx);
        g_ecx=vl_word(g_esi);
        g_eax=vl_word(g_ecx+PC_ACTOR_PROXY);
        vl_put(g_eax+PC_ACTOR_FLAGS,vl_word(g_eax+PC_ACTOR_FLAGS)|g_edi);
    }
    player_sub(g_esi,PC_PLAYER_ACTORS+8);
    vl_put(PC_PHASE,FC_PHASE_BOARD);
    return 1;
}
void fc_guest_framefinish(void) {
    const uint32_t frame=g_esp-8;
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
    int expired=vl_advance_mission_countdown(frame);
    VL_NOARGS(frame,expired?0x408077:0x40808e,FC_ENTRY(fc_guest_drainresources));
    VL_NOARGS(frame,expired?0x40807c:0x408093,FC_ENTRY(fc_guest_presentonly));
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_esp=frame+12;
}

/* A local player may request pause. On a network session the low nibble
   chooses the permitted input slot, and only that edge clears bit 0x10. */
static int vl_pause_request(uint32_t frame) {
    g_eax=vl_word(PC_PLAYER_ACTORS);
    g_ecx=vl_word(g_eax+0xac);
    g_edx=vl_word(g_ecx+0x30);
    VL_CALL(frame,0x407da8,FC_ENTRY(fc_guest_action_sample),g_edx,VL_MENU_KEYS);
    g_eax=vl_word(PC_PLAYER_COUNT);
    g_ebx=1;
    player_sub(g_eax,1);
    if ((int32_t)g_eax>1) {
        g_eax=vl_word(PC_PLAYER_ACTORS+4);
        g_ecx=vl_word(g_eax+0xac);
        g_edx=vl_word(g_ecx+0x30);
        VL_CALL(frame,0x407dd2,FC_ENTRY(fc_guest_action_sample),g_edx,VL_MENU_KEYS+8);
    }
    g_ecx=vl_word(VL_MENU_KEYS+4);
    g_edx=vl_word(VL_MENU_KEYS+12);
    if (g_ecx) {
        uint32_t count=vl_word(PC_PLAYER_COUNT);
        player_sub(count,1);
        if (count==1) return 0;
        player_test(g_edx);
        if (g_edx) return 0;
    }
    g_esi=vl_word(VL_ROLE);
    player_test(g_esi);
    if ((int32_t)g_esi>=0) {
        g_eax=g_esi&15;
        if (!g_eax) player_test(g_ecx);
        if (g_eax || g_ecx) {
            player_sub(g_eax,1);
            if (g_eax!=1) return 0;
            player_test(g_edx);
            if (g_edx) return 0;
        }
        VL_CALL(frame,0x407e25,FC_ENTRY(fc_guest_resetsession),0);
        player_flags(FK_TEST,g_esi,~16u,0);
        g_esi&=~16u;
        vl_put(VL_ROLE,g_esi);
    }
    return 1;
}

static void vl_pause_surface(uint32_t frame,uint32_t check,uint32_t retry) {
    VL_NOARGS(frame,check,FC_ENTRY(fc_guest_pumpmessages));
    fc_frame_cmp8(g_eax,1);
    if ((uint8_t)g_eax==1) VL_CALL(frame,retry,FC_ENTRY(fc_guest_requestexit),UINT32_MAX);
}
static void vl_enter_menu(uint32_t frame) {
    VL_CALL(frame,0x407e38,FC_ENTRY(fc_guest_interruptunlessheld),0);
    g_ebp=vl_word(PC_PHASE);
    vl_put(PC_PHASE,FC_PHASE_PAUSE);
    vl_put(VL_PAUSED,g_ebx);
    VL_CALL(frame,0x407e58,FC_ENTRY(fc_guest_soundenable),0);
    g_eax=vl_low(g_eax,vl_byte(VL_FROZEN));
    vl_test_al();
    if (!(uint8_t)g_eax) VL_NOARGS(frame,0x407e69,FC_ENTRY(fc_guest_pausecounter));
    g_eax=vl_word(VL_LAYERS);
    player_test(g_eax);
    if ((int32_t)g_eax>0) VL_NOARGS(frame,0x407e77,FC_ENTRY(fc_guest_displaypause));

    g_eax=g_esi=vl_word(VL_WIDTH);
    g_ecx=g_edi=vl_word(VL_HEIGHT);
    int change=1;
    player_sub(g_eax,640);
    if (g_eax==640) {
        player_sub(g_ecx,480);
        if (g_ecx==480) {
            g_eax=vl_word(VL_LAYERS);
            player_test(g_eax);
            change=(int32_t)g_eax>0;
        }
    }
    if (change) {
        g_eax=vl_low(g_eax,vl_byte(VL_DISPLAY));
        VL_CALL(frame,0x407eb6,FC_ENTRY(fc_guest_displaysetup),640,480,16,g_eax,g_ebx);
    }
    VL_NOARGS(frame,0x407ebe,FC_ENTRY(fc_guest_displaygdi));
    VL_NOARGS(frame,0x407ec3,FC_ENTRY(fc_guest_cursorshow));
    g_ecx=vl_byte(VL_FORMAT)?0x67e6:0;
    player_add(g_ecx,0x1c2a);
    g_ecx+=0x1c2a;
    VL_CALL(frame,0x407edf,FC_ENTRY(fc_guest_displayfill),g_ecx);
    vl_pause_surface(frame,0x407ee7,0x407ef2);
    VL_NOARGS(frame,0x407efa,FC_ENTRY(fc_guest_dialogpause));
    fc_frame_cmp8(g_eax,1);
    if ((uint8_t)g_eax==1) {
        g_ebx=vl_low(g_ebx,5);
        return;
    }
    player_sub(g_esi,640);
    if (g_esi==640) player_sub(g_edi,480);
    if (g_esi!=640 || g_edi!=480) {
        g_edx=vl_low(g_edx,vl_byte(VL_DISPLAY));
        VL_CALL(frame,0x407f23,FC_ENTRY(fc_guest_displaysetup),g_esi,g_edi,16,g_edx,g_ebx);
    }
    g_eax=vl_low(g_eax,vl_byte(VL_DISPLAY));
    g_ebx=vl_low(g_ebx,0);
    vl_test_al();
    if ((uint8_t)g_eax) VL_NOARGS(frame,0x407f36,FC_ENTRY(fc_guest_cursorhide));
}

static void vl_resume_game(uint32_t frame) {
    vl_pause_surface(frame,0x407f3b,0x407f46);
    g_eax=vl_word(VL_LAYERS);
    player_test(g_eax);
    if ((int32_t)g_eax>0) {
        fc_frame_cmp8(g_ebx,5);
        if ((uint8_t)g_ebx!=5) VL_NOARGS(frame,0x407f5c,FC_ENTRY(fc_guest_displayresume));
    }
    fc_frame_test8(g_ebx,g_ebx);
    if (!(uint8_t)g_ebx) {
        VL_NOARGS(frame,0x407f65,FC_ENTRY(fc_guest_modefont));
        VL_CALL(frame,0x407f6b,FC_ENTRY(fc_guest_fontselect),g_eax);
    }
    g_eax=vl_low(g_eax,vl_byte(VL_FROZEN));
    vl_test_al();
    if (!(uint8_t)g_eax) VL_NOARGS(frame,0x407f7c,FC_ENTRY(fc_guest_resumecounter));
    /* Modal clock resampling never requests a map-clock override. */
    VL_NOARGS(frame,0x407f81,FC_ENTRY(fc_guest_playticks));
    vl_put(PC_MISSION_CLOCK,g_eax);
    vl_put(PC_MISSION_ACCOUNTED,g_eax);
    g_eax=vl_word(PC_PHASE);
    if (g_eax!=12) {
        g_eax=(uint8_t)g_ebx?5:g_ebp;
        vl_put(PC_PHASE,g_eax);
    }
    player_sub(g_eax,5);
    if (g_eax==5) {
        FC_VIEWLOOP_CLOCK_SOURCE(0x407fad,g_ecx);
        return;
    }
    player_sub(g_eax,12);
    if (g_eax==12) return;
    g_eax=vl_low(g_eax,vl_byte(VL_FROZEN));
    vl_test_al();
    if (!(uint8_t)g_eax) {
        VL_CALL(frame,0x407fbf,FC_ENTRY(fc_guest_soundenable),1);
        vl_put(VL_PAUSED,0);
    }
}

static void vl_pause_body(void) {
    uint32_t frame=g_esp-16;
    vl_save(frame);
    if (vl_pause_request(frame)) {
        vl_enter_menu(frame);
        vl_resume_game(frame);
    }
    vl_restore(frame);
    g_esp+=4;
}
void fc_guest_pausemenu(void) {
    uint32_t count=vl_word(PC_PLAYER_COUNT);
    player_sub(count,1);
    if (count==1) VL_CALL(g_esp,0x407d7b,FC_ENTRY(fc_guest_radioupdate),1);
    vl_pause_body();
}
void fc_guest_resume_pausemenu_0(void) { vl_pause_body(); }
void fc_guest_resume_pausemenu_1(void) {
    uint32_t frame=g_esp;
    vl_resume_game(frame);
    vl_restore(frame);
    g_esp+=4;
}

/* Script slots and rule rows can overlap the old outgoing words. Keep
   those stores and the flags visible to the next actor service, while
   passing the elapsed time directly to both mission updates. */
static inline uint32_t vl_script_frame(uint32_t frame,uint32_t elapsed) {
    MEM32(frame-4)=elapsed;
    MEM32(frame-8)=RECOMP_RETADDR;
    return frame-8;
}
static inline void vl_script_done(uint32_t frame) {
    player_add(frame-4,4);
    g_esp=frame;
}

/* Leave an alternate-view pause before the shared simulation step.
   Resampling the modal menu return is a separate clock contract. */
static void vl_update_world(uint32_t frame,int split) {
    uint32_t frozen=vl_byte(VL_FROZEN);
    if (split) {
        g_eax=vl_low(g_eax,frozen);
        vl_test_al();
    } else fc_frame_cmp8(frozen,0);
    if (frozen) {
        VL_NOARGS(frame,split?0x40786b:0x407441,FC_ENTRY(fc_guest_resumecounter));
        VL_NOARGS(frame,split?0x407870:0x407446,FC_ENTRY(fc_guest_playticks));
        MEM32(frame-4)=1;
        g_esp=frame-4;
#if defined(FC_DESKTOP_PLAYER)
        g_eax=fc_replay_map_clock(g_eax);
#endif
        vl_put(PC_MISSION_CLOCK,g_eax);
        vl_put(PC_MISSION_ACCOUNTED,g_eax);
        /* The argument is already in place when the clock is observed. */
        vl_call(frame-4,split?0x407881:0x407457,FC_ENTRY(fc_guest_soundenable),NULL,0,1);
    }
    uint32_t delta=vl_word(PC_MISSION_DELTA);
    vl_store_byte(VL_FROZEN,0);
    /* Advance timers, select actors around one or two centers and deliver
       queued commands. Both views share this single simulation step. */
    fc_update_script_timers(delta,vl_script_frame(frame,delta));
    vl_script_done(frame);
    if (split) VL_NOARGS(frame,0x40789f,FC_ENTRY(fc_guest_dualcamera));
    else VL_NOARGS(frame,0x407473,FC_ENTRY(fc_guest_actorselect));
    VL_NOARGS(frame,split?0x4078a4:0x407478,FC_ENTRY(fc_guest_process_commands));

    /* Each active actor gets method 6. The handlers run their own AI and
       movement here, including on replay. Reload the elapsed time between
       stages because the previous callback can write to the same word. */
    delta=vl_word(PC_MISSION_DELTA);
    if (split) g_edx=delta; else g_ecx=delta;
    VL_CALL(frame,split?0x4078b3:0x407487,FC_ENTRY(fc_guest_broadcastactive),FC_ACTOR_TICK_METHOD,delta,0);

    /* Regions can affect health. Deliver death and injury messages before
       advancing effects. Retirement happens later, after camera work. */
    delta=vl_word(PC_MISSION_DELTA);
    if (split) g_eax=delta; else g_edx=delta;
    VL_CALL(frame,split?0x4078c1:0x407496,FC_ENTRY(fc_guest_regionservice),delta);
    VL_NOARGS(frame,split?0x4078c9:0x40749e,FC_ENTRY(fc_guest_processactive));
    delta=vl_word(PC_MISSION_DELTA);
    if (split) g_ecx=delta; else g_eax=delta;
    VL_CALL(frame,split?0x4078d5:0x4074a9,FC_ENTRY(fc_guest_effecttick),delta);
}
/* Resolve contacts, service orders, run the mission scripts and sweep
   actors whose IDs have been cleared. Keep this order for both cameras. */
static void vl_after_views(uint32_t frame,int split) {
    VL_NOARGS(frame,split?0x407cca:0x40753a,FC_ENTRY(fc_guest_nearestcontact));
    g_ecx=vl_word(PC_MISSION_DELTA);
    VL_CALL(frame,split?0x407cd6:0x407546,FC_ENTRY(fc_guest_spawn_service),g_ecx);
    uint32_t elapsed=vl_word(PC_MISSION_DELTA);
    fc_update_mission_schedule(elapsed,vl_script_frame(frame,elapsed));
    vl_script_done(frame);
    VL_NOARGS(frame,split?0x407ced:0x40755d,FC_ENTRY(fc_guest_sweepactors));
    vl_put(VL_PAUSED,0);
}
static void vl_hold_world(uint32_t frame,int split) {
    uint32_t frozen=vl_byte(VL_FROZEN);
    if (split) {
        g_eax=vl_low(g_eax,frozen);
        vl_test_al();
    } else fc_frame_cmp8(frozen,0);
    if (!frozen) {
        VL_NOARGS(frame,split?0x407d09:0x407576,FC_ENTRY(fc_guest_pausecounter));
        if (split) FC_VIEWLOOP_CLOCK_SOURCE(0x407d0e,g_eax);
        else FC_VIEWLOOP_CLOCK_SOURCE(0x40757b,g_eax);
        VL_NOARGS(frame,split?0x407d0e:0x40757b,FC_ENTRY(fc_guest_soundclear));
        uint32_t slot=0;
        if (split) {
            g_eax=vl_word(PC_SESSION);
            if (!vl_word(g_eax+PC_SESSION_MODE)) {
                uint32_t other=(uint32_t)(int8_t)~MEM8(frame+16);
                player_flags(FK_TEST,other,1,0);
                slot=other&1;
            } else {
                /* A submission can have changed the mission descriptor
                   since the freeze decision was made. */
                g_ecx=vl_word(PC_PLAYER_ACTORS);
                g_edx=vl_word(g_ecx+0xac);
                g_ecx=vl_low(g_ecx,vl_byte(g_edx+0x312));
                fc_frame_test8(g_ecx,g_ecx);
                slot=(uint8_t)g_ecx!=0;
            }
        }
        g_eax=vl_word(PC_PLAYER_ACTORS+4*slot);
        VL_CALL(frame,split?0x407d4e:0x407588,FC_ENTRY(fc_guest_soundevent),62,g_eax);
    }
    vl_store_byte(VL_FROZEN,1);
    vl_put(VL_PAUSED,1);
}

static void vl_toggle_single(uint32_t frame) {
    g_edx=vl_word(g_esi+0x30);
    g_ecx=g_esi+0x31c;
    VL_CALL(frame,0x407381,FC_ENTRY(fc_guest_action_sample),g_edx,g_ecx);
    g_eax=vl_word(g_esi+0x320);
    if (g_eax || vl_word(PC_PHASE)!=FC_PHASE_PLAY) return;
    uint32_t key=vl_byte(g_esi+0x312);
    if (key!=255) return;
    fc_frame_cmp8(key,255);
    g_eax=vl_word(PC_PLAYER_ACTORS);
    VL_CALL(frame,0x4073ad,FC_ENTRY(fc_guest_soundevent),62,g_eax);
    vl_store_half(g_esi+0x316,0);
    vl_store_half(g_esi+0x314,0);
    g_ecx=vl_word(PC_PLAYER_ACTORS)+0x50;
    g_edx=g_esi+0x304;
    vl_put(g_edx,vl_word(g_ecx));
    vl_put(g_edx+4,vl_word(g_ecx+4));
    g_ecx=vl_word(g_ecx+8);
    vl_put(g_edx+8,g_ecx);
    g_edx=vl_low(g_edx,vl_byte(g_esi+0x310));
    g_eax=!(uint8_t)g_edx;
    vl_store_byte(g_esi+0x310,g_eax);
    if (!g_eax) {
        g_eax=vl_word(VL_MAP_SOUND);
        player_sub(g_eax,0);
        if (g_eax) {
            VL_CALL(frame,0x407403,FC_ENTRY(fc_guest_voice_stop_if),g_eax);
            vl_put(VL_MAP_SOUND,0);
        }
    }
}
static void vl_single_scene(uint32_t frame) {
    uint32_t basis=frame+12;
    VL_NOARGS(frame,0x4074cc,FC_ENTRY(fc_guest_viewlamp));
    g_eax=vl_word(PC_PLAYER_ACTORS);
    g_edx=basis;
    VL_CALL(frame,0x4074dd,FC_ENTRY(fc_guest_prepareview),0,g_eax,basis);
    player_sub(g_esi,0);
    if (!g_esi) VL_NOARGS(frame,0x4074e9,FC_ENTRY(fc_guest_preparecontacts));
    g_edx=vl_word(PC_PLAYER_ACTORS);
    g_ecx=basis;
    VL_CALL(frame,0x4074fb,FC_ENTRY(fc_guest_viewscene),0,g_edx,basis);
    VL_CALL(frame,0x407506,FC_ENTRY(fc_guest_viewfade),0,1);
    g_eax=vl_word(VL_MOVIE);
    player_sub(g_eax,0);
    if (g_eax) {
        uint32_t overlay=vl_byte(g_eax+0x11f);
        fc_frame_cmp8(overlay,0);
        if (overlay) return;
    }
    g_eax=vl_word(PC_PLAYER_ACTORS);
    VL_CALL(frame,0x407525,FC_ENTRY(fc_guest_gameplayhud),g_eax);
}
void fc_guest_singleview(void) {
    const uint32_t frame=g_esp-48;
    g_eax=vl_word(PC_PLAYER_ACTORS);
    MEM32(frame+4)=g_ebx;
    MEM32(frame)=g_esi;
    g_ebx=0;
    player_test(0);
    g_esi=vl_word(g_eax+0xac);
    MEM32(frame+8)=0;
    vl_toggle_single(frame);
    g_edx=vl_word(PC_PLAYER_ACTORS);
    if (!(vl_word(g_edx+0x24)&0x01000000u) && vl_byte(g_esi+0x310))
        MEM32(frame+8)=33;
    g_esi=MEM32(frame+8)&32;
    if (!g_esi) vl_update_world(frame,0);
    uint32_t map=MEM8(frame+8);
    fc_frame_test8(map,1);
    if (map&1) {
        g_ecx=vl_word(PC_PLAYER_ACTORS);
        VL_CALL(frame,0x4074c2,FC_ENTRY(fc_guest_panmap),g_ecx,0,g_esi,0);
    } else vl_single_scene(frame);
    VL_CALL(frame,0x40752e,FC_ENTRY(fc_guest_submitview),0);
    player_sub(g_esi,0);
    if (g_esi) vl_hold_world(frame,0);
    else vl_after_views(frame,0);
    g_esi=MEM32(frame);
    g_ebx=MEM32(frame+4);
    player_add(frame+8,40);
    g_esp=frame+52;
}

/* Each key edge updates a player's private tactical state before either
   viewport decides whether the shared world should stop. */
static void vl_toggle_split(uint32_t frame) {
    g_ebx=0;
    MEM32(frame+16)=0;
    g_edi=0;
    player_test(0);
    g_ebp=4;
    do {
        g_esi=vl_word(PC_PLAYER_ACTORS+g_edi);
        g_eax=vl_word(g_esi+0xac);
        g_edx=vl_word(g_eax+0x30);
        g_ecx=g_eax+0x31c;
        VL_CALL(frame,0x4076fb,FC_ENTRY(fc_guest_action_sample),g_edx,g_ecx);
        g_eax=vl_word(g_esi+0xac);
        if (!vl_word(g_eax+0x320) && vl_word(PC_PHASE)==FC_PHASE_PLAY && vl_byte(g_eax+0x312)==255) {
            vl_store_half(g_eax+0x316,0);
            g_eax=vl_word(g_esi+0xac);
            vl_store_half(g_eax+0x314,0);
            g_edx=vl_word(g_esi+0xac)+0x304;
            vl_put(g_edx,vl_word(g_esi+0x50));
            vl_put(g_edx+4,vl_word(g_esi+0x54));
            g_ecx=vl_word(g_esi+0x58);
            vl_put(g_edx+8,g_ecx);
            g_eax=vl_word(g_esi+0xac);
            g_ecx=vl_low(g_ecx,vl_byte(g_eax+0x310));
            g_edx=!(uint8_t)g_ecx;
            vl_store_byte(g_eax+0x310,g_edx);
            g_eax=vl_word(g_esi+0xac);
            g_ecx=vl_low(g_ecx,vl_byte(g_eax+0x310));
            int cue=1;
            if (!(uint8_t)g_ecx) {
                g_eax=vl_word(VL_MAP_SOUND+g_edi);
                player_sub(g_eax,0);
                if (g_eax) {
                    VL_CALL(frame,0x407795,FC_ENTRY(fc_guest_voice_stop_if),g_eax);
                    vl_put(VL_MAP_SOUND+g_edi,0);
                }
            } else {
                g_eax=vl_word(PC_SESSION);
                cue=vl_word(g_eax+PC_SESSION_MODE)==1 && vl_word(g_eax+12)==2;
                if (cue) player_sub(2,2);
            }
            if (cue) VL_CALL(frame,0x4077b9,FC_ENTRY(fc_guest_soundevent),62,g_esi);
        }
        g_edi+=4;
        player_sub(g_edi,8);
    } while (g_edi<8);
}

/* Bits zero and one select the tactical producer independently. Bit five
   suppresses the shared update and the common collision grid rebuild. */
static void vl_split_choices(uint32_t frame) {
    g_ecx=vl_word(PC_PLAYER_ACTORS);
    g_eax=0x01000000u;
    uint32_t status=vl_word(g_ecx+0x24);
    g_edx=vl_word(VL_ROLE);
    if (!(status&g_eax)) {
        g_ecx=vl_word(g_ecx+0xac);
        if (vl_byte(g_ecx+0x310)) {
            g_ecx=vl_word(PC_SESSION);
            MEM32(frame+16)=1;
            if (vl_freeze_local(vl_word(g_ecx+PC_SESSION_MODE),g_edx))
                MEM32(frame+16)=33;
        }
    }
    g_ecx=vl_word(PC_PLAYER_ACTORS+4);
    g_ebp=32;
    if (!(vl_word(g_ecx+0x24)&g_eax)) {
        g_eax=vl_word(g_ecx+0xac);
        if (vl_byte(g_eax+0x310)) {
            g_eax=vl_word(PC_SESSION);
            g_edi=MEM32(frame+16)|2;
            g_esi=vl_word(g_eax+PC_SESSION_MODE);
            MEM32(frame+16)=g_edi;
            if (vl_freeze_local(g_esi,g_edx)) {
                g_eax=g_edi|32;
                MEM32(frame+16)=g_eax;
            }
        }
    }
    g_edi=MEM32(frame+16)&32;
    MEM32(frame+20)=g_edi;
    if (!g_edi) {
        vl_update_world(frame,1);
        g_ecx=vl_word(PC_PLAYER_ACTORS+4);
    }
}

static void vl_prepare_split(uint32_t frame) {
    g_eax=vl_word(PC_PLAYER_ACTORS);
    if (g_eax && !(MEM8(frame+16)&1)) {
        fc_frame_test8(MEM8(frame+16),1);
        g_edx=frame+24;
        VL_CALL(frame,0x4078fa,FC_ENTRY(fc_guest_prepareview),0,g_eax,g_edx);
        g_ecx=vl_word(PC_PLAYER_ACTORS+4);
    }
    if (g_ecx && !(MEM8(frame+16)&2)) {
        fc_frame_test8(MEM8(frame+16),2);
        g_eax=frame+60;
        VL_CALL(frame,0x40791b,FC_ENTRY(fc_guest_prepareview),1,g_ecx,g_eax);
        g_ecx=vl_word(PC_PLAYER_ACTORS+4);
    }
    player_sub(g_edi,0);
    if (!g_edi) {
        VL_NOARGS(frame,0x40792d,FC_ENTRY(fc_guest_preparecontacts));
        g_ecx=vl_word(PC_PLAYER_ACTORS+4);
    }
}

/* Bit 0x20 belongs to the peer's actor and child. Restore it only if
   the parent did not have it on entering this viewport. The first restore
   precedes its HUD call, while the second restore follows its HUD calls. */
static void vl_mask_peer(uint32_t slot) {
    g_edx=vl_word(g_ecx+0xac);
    uint32_t visible=vl_u16(g_edx+0x324);
    fc_frame_cmp16(visible,0);
    if ((int16_t)visible>0) {
        uint32_t flags=vl_word(g_ecx+0x24);
        g_esi=flags&32;
        vl_put(g_ecx+0x24,flags|32);
        g_eax=vl_word(slot);
        g_eax=vl_word(g_eax+0xdc);
        uint32_t child=vl_word(g_eax+0x24)|32;
        vl_put(g_eax+0x24,child);
        player_test(child);
    }
}
static void vl_unmask_peer(uint32_t slot) {
    g_eax=vl_word(slot);
    g_edx=vl_word(g_eax+0x24)&g_edi;
    vl_put(g_eax+0x24,g_edx);
    g_eax=vl_word(slot);
    g_eax=vl_word(g_eax+0xdc);
    uint32_t flags=vl_word(g_eax+0x24);
    player_flags(FK_TEST,flags,g_edi,0);
    vl_put(g_eax+0x24,flags&g_edi);
}

static void vl_camera_bank(uint32_t frame,uint32_t slot,uint32_t site) {
    g_ecx=vl_word(slot);
    g_edx=vl_word(g_ecx+0xac);
    g_eax=vl_i8(g_edx+0xac);
    VL_CALL(frame,site,FC_ENTRY(fc_guest_viewselect),g_eax);
}

/* The countdown is shared, but it advances once per submission. A notice
   that expires on the left still draws there and is skipped on the right. */
static void vl_notice(uint32_t frame,int second) {
    g_eax=vl_word(VL_NOTICE);
    player_test(g_eax);
    if (!second) g_ebx=vl_low(g_ebx,64);
    if ((int32_t)g_eax<=0) return;
    uint32_t delta=vl_word(PC_MISSION_DELTA);
    uint32_t before=vl_word(VL_NOTICE);
    g_edx=(int32_t)delta<0?UINT32_MAX:0;
    g_eax=0u-vl_half_time(delta);
    g_ecx=before+g_eax;
    vl_put(VL_NOTICE,g_ecx);
    if ((int32_t)g_ecx<0) vl_put(VL_NOTICE,0);
    uint32_t session=vl_byte(VL_ROLE);
    fc_frame_test8(session,g_ebx);
    int urgent=(session&64)!=0;
    uint32_t site=urgent?(second?0x407bff:0x407a59):(second?0x407c30:0x407a88);
    VL_NOARGS(frame,site,FC_ENTRY(fc_guest_session_clock_60hz));
    g_eax&=63;
    uint32_t color=vl_notice_color(g_eax);
    int compact=vl_byte(PC_SPLIT)!=0;
    uint32_t x=vl_notice_x(urgent,compact),base=vl_notice_x(urgent,0);
    player_add(x-base,base);
    if (!second && urgent) {
        g_eax=x;
        g_edx=color;
    } else {
        g_edx=x;
        g_ecx=color;
    }
    VL_CALL(frame,second?0x407c5f:0x407ab7,FC_ENTRY(fc_guest_textdraw),
            urgent?0x487404u:0x4873f0u,x,120,color);
}

static void vl_first_camera(uint32_t frame) {
    g_esi=1;
    player_sub(g_ecx,0);
    if (g_ecx) vl_mask_peer(PC_PLAYER_ACTORS+4);
    vl_camera_bank(frame,PC_PLAYER_ACTORS,0x40798a);
    VL_NOARGS(frame,0x407992,FC_ENTRY(fc_guest_viewlamp));
    uint32_t flags=MEM8(frame+16);
    fc_frame_test8(flags,1);
    if (flags&1) {
        g_edx=vl_word(PC_SESSION);
        uint32_t mission=vl_word(g_edx+PC_SESSION_MODE);
        player_sub(mission,FC_SESSION_ASSAULT);
        g_eax=vl_word(PC_PLAYER_ACTORS);
        g_ecx=mission==FC_SESSION_ASSAULT;
        VL_CALL(frame,0x4079b8,FC_ENTRY(fc_guest_panmap),g_eax,0,g_edi,g_ecx);
        g_eax=vl_low(g_eax,vl_byte(PC_SPLIT));
        vl_test_al();
        if ((uint8_t)g_eax)
            VL_CALL(frame,0x4079d9,FC_ENTRY(fc_guest_meterpanel),1,318,0,2,480,0);
    } else {
        g_edx=vl_word(PC_PLAYER_ACTORS);
        g_ecx=frame+24;
        VL_CALL(frame,0x4079f0,FC_ENTRY(fc_guest_viewscene),0,g_edx,g_ecx);
        g_eax=vl_word(PC_PLAYER_ACTORS);
        VL_CALL(frame,0x4079fe,FC_ENTRY(fc_guest_gameplayhud),g_eax);
    }
    g_eax=vl_low(g_eax,vl_byte(PC_SPLIT));
    vl_test_al();
    g_ecx=!(uint8_t)g_eax;
    VL_CALL(frame,0x407a14,FC_ENTRY(fc_guest_viewfade),0,g_ecx);
    vl_notice(frame,0);
    player_test(g_esi);
    g_edi=~32u;
    if (!g_esi) vl_unmask_peer(PC_PLAYER_ACTORS+4);
    VL_CALL(frame,0x407ae5,FC_ENTRY(fc_guest_radiostrips),0);
    VL_CALL(frame,0x407aef,FC_ENTRY(fc_guest_submitview),0);
}

static void vl_second_camera(uint32_t frame) {
    g_eax=vl_word(PC_PLAYER_ACTORS+4);
    g_esi=1;
    if (g_eax) {
        g_ecx=vl_word(PC_PLAYER_ACTORS);
        vl_mask_peer(PC_PLAYER_ACTORS);
        vl_camera_bank(frame,PC_PLAYER_ACTORS+4,0x407b4d);
        VL_NOARGS(frame,0x407b55,FC_ENTRY(fc_guest_viewlamp));
        uint32_t flags=MEM8(frame+16);
        fc_frame_test8(flags,2);
        if (flags&2) {
            g_edx=vl_word(PC_SESSION);
            g_eax=MEM32(frame+20);
            uint32_t mission=vl_word(g_edx+PC_SESSION_MODE);
            player_sub(mission,FC_SESSION_ASSAULT);
            g_ecx=vl_word(PC_PLAYER_ACTORS+4);
            VL_CALL(frame,0x407b7f,FC_ENTRY(fc_guest_panmap),g_ecx,1,g_eax,mission==FC_SESSION_ASSAULT);
        } else {
            g_eax=vl_word(PC_PLAYER_ACTORS+4);
            g_edx=frame+60;
            VL_CALL(frame,0x407b96,FC_ENTRY(fc_guest_viewscene),1,g_eax,g_edx);
            g_ecx=vl_word(PC_PLAYER_ACTORS+4);
            VL_CALL(frame,0x407ba5,FC_ENTRY(fc_guest_gameplayhud),g_ecx);
        }
    }
    g_eax=vl_low(g_eax,vl_byte(PC_SPLIT));
    vl_test_al();
    g_edx=!(uint8_t)g_eax;
    VL_CALL(frame,0x407bbc,FC_ENTRY(fc_guest_viewfade),1,g_edx);
    vl_notice(frame,1);
    VL_CALL(frame,0x407c69,FC_ENTRY(fc_guest_radiostrips),1);
    VL_CALL(frame,0x407c73,FC_ENTRY(fc_guest_radioupdate),1);
    player_test(g_esi);
    if (!g_esi) vl_unmask_peer(PC_PLAYER_ACTORS);
    VL_CALL(frame,0x407c9c,FC_ENTRY(fc_guest_submitview),1);
    g_edi=MEM32(frame+20);
    g_ebx=0;
    player_test(0);
}

void fc_guest_splitview(void) {
    uint32_t frame=g_esp-96;
    vl_save(frame);
    vl_toggle_split(frame);
    vl_split_choices(frame);
    vl_prepare_split(frame);
    uint32_t first=vl_word(PC_PLAYER_ACTORS);
    player_sub(first,0);
    if (first) {
        vl_first_camera(frame);
        vl_second_camera(frame);
    }
    /* The original always reselects slot zero. Callers must still own its
       actor, even if an earlier service has unregistered the second one. */
    vl_camera_bank(frame,PC_PLAYER_ACTORS,0x407cbe);
    player_sub(g_edi,g_ebx);
    if (g_edi!=g_ebx) vl_hold_world(frame,1);
    else vl_after_views(frame,1);
    vl_restore(frame);
    player_add(frame+16,80);
    g_esp=frame+100;
}

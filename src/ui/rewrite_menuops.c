/* Front-end lifecycle and menu-driven mission transitions.
   These functions preserve guest frames because callbacks may consume
   saved values or publish a new page before the caller resumes. */
#include "core/play_session.h"
#include "gameplay/rewrite_session_layout.h"
#include "rewrite_menu_layout.h"
#include "rewrite_menuops_frame.h"
#include "rewrite_front_wait.h"

enum {
    MO_MOVIE=0x48c894, MO_PEER_MASK=0x499624, MO_FONT=0x499a78, MO_CARD=0x499a7c,
    MO_LAST_X=0x499a80, MO_LAST_Y=0x499a84, MO_LAST_HELD=0x499a88,
    MO_X=0x499a90, MO_Y=0x499a94, MO_HELD=0x499a98, MO_ACTIVE=0x499a9c,
    MO_ATLAS=0x499aa4, MO_ACTION=0x499aa8,
    MO_LAX=0x499abc, MO_PROGRESS=0x499ac0, MO_WINDOW=0x4a0054, MO_WINDOWED=0x4a0060,
    MO_PATH=0x4cdb00, MO_WIDTH=0x511d18, MO_HEIGHT=0x511d1c,
    MO_RENDERER=0x511f90,
    MO_ROLE=0x511fa0, MO_GLIDE=0x511fa4, MO_THRASH=0x511fe4,
    MO_RESTORE=0x512064, MO_ASSAULT_ROWS=0x488250, MO_CRIME_ROWS=0x4882e0,
    MO_BKCOLOR=0x514470, MO_BKMODE=0x514474, MO_COLOR=0x514478, MO_SELECT=0x51447c,
    MO_NEWFONT=0x514480, MO_DELETE=0x514490, MO_WAIT=0x51449c, MO_MESSAGE=0x51464c,
    MO_SHOW=0x51465c, MO_GETDC=0x5146ec, MO_RELEASEDC=0x5146f8,
    MO_SOUND=0x51473c, MO_CLOCK=0x514740
};

void fc_guest_selectedmission(void) {
    g_eax=mo_low(g_eax,mo_byte(PC_SAVE_MODE));
    mo_test_al();
    if ((uint8_t)g_eax) {
        uint32_t level=mo_i8(PC_SAVE_CW);
        g_ecx=3*level;
        g_eax=mo_row_address(MO_CRIME_ROWS,level);
    } else g_eax=mo_row_address(MO_ASSAULT_ROWS,mo_byte(PC_SAVE_PA));
    g_esp+=4;
}

static void mo_draw_progress(uint32_t sp) {
    g_eax=mo_word(MO_ATLAS);
    MO_CALL(sp,0x40c9cb,FC_ENTRY(fc_guest_imageat),g_eax,177);
    player_test(g_eax);
    if (g_eax) {
        g_ecx=mo_word(MO_PROGRESS);
        player_test(g_ecx);
        if (g_ecx) MO_CALL(sp,0x40c9f1,FC_ENTRY(fc_guest_bitmapblit),g_eax,0,220,274,g_ecx,0);
    }
    g_esp=sp+4;
}
void fc_guest_drawprogress(void) { mo_draw_progress(g_esp); }
void fc_guest_setprogress(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_loading_bar(MEM32(g_esp+4));
#endif
    g_eax=MEM32(g_esp+4);
    mo_put(MO_PROGRESS,g_eax);
    mo_draw_progress(g_esp);
}

/* Both loaders scan through the terminator, then copy full words followed
   by the remaining bytes. Keep the two passes and the count in EDX. */
static void mo_mission_path(uint32_t path) {
    uint32_t n=0;
    while (mo_byte(path+n++)) {}
    g_eax=0;
    g_edx=n;
    g_esi=path;
    g_edi=MO_PATH;
    for (uint32_t words=n/4;words;--words) {
        mo_put(g_edi,mo_word(g_esi));
        g_edi+=4;
        g_esi+=4;
    }
    player_flags(FK_TEST,n,3,0);
    for (g_ecx=n%4;g_ecx;--g_ecx) mo_store_byte(g_edi++,mo_byte(g_esi++));
}

static int mo_change_size(uint32_t width) {
    player_sub(width,640);
    if (width!=640) return 1;
    uint32_t height=mo_word(MO_HEIGHT);
    player_sub(height,480);
    return height!=480;
}
static void mo_resize(uint32_t frame,uint32_t site,uint32_t width,uint32_t height) {
    g_eax=mo_low(g_eax,mo_byte(MO_WINDOWED));
    MO_CALL(frame,site,FC_ENTRY(fc_guest_displaysetup),width,height,16,g_eax,1);
}

/* The ordinary loading card changes resolution first. LAX stage two
   loads its bitmap and only then considers a display mode change. */
static void mo_loading_art(uint32_t frame,int second) {
    player_test(g_eax);
    if (g_eax) MO_CALL(frame,second?0x40a74c:0x409993,FC_ENTRY(fc_guest_blitimage),g_eax,0,0,0,0,0);
    uint32_t atlas=mo_word(MO_ATLAS);
    if (second) g_ecx=atlas;
    else g_eax=atlas;
    MO_CALL(frame,second?0x40a760:0x4099a6,FC_ENTRY(fc_guest_imageat),atlas,176);
    player_test(g_eax);
    if (g_eax) MO_CALL(frame,second?0x40a77d:0x4099c3,FC_ENTRY(fc_guest_blitimage),g_eax,0,216,270,0,0);
    MO_CALL(frame,second?0x40a787:0x4099cd,FC_ENTRY(fc_guest_setprogress),0);
}

void fc_guest_loadingcard(void) {
    uint32_t sp=g_esp;
    if (mo_change_size(mo_word(MO_WIDTH))) mo_resize(sp,0x40995c,640,480);
    g_ecx=MEM32(sp+4);
    g_edx=mo_word(g_ecx+16);
    MO_CALL(sp,0x40996e,FC_ENTRY(fc_guest_datapath),1,g_edx);
    MO_CALL(sp,0x409977,FC_ENTRY(fc_guest_bitmapload),g_eax);
    mo_put(MO_CARD,g_eax);
    mo_loading_art(sp,0);
    g_esp=sp+4;
}

static int mo_lax_pending(void) {
    g_eax=mo_low(g_eax,mo_byte(PC_SAVE_MODE));
    /* Do not consult the campaign slot on an Assault launch. */
    if ((uint8_t)g_eax!=FC_MENU_CAMPAIGN || !fc_lax_slot(g_eax,mo_byte(PC_SAVE_CW))) return 0;
    g_eax=mo_word(PC_SESSION);
    g_ecx=mo_word(g_eax+PC_SESSION_STATUS);
    if (g_ecx!=FC_STATUS_SUCCESS) return 0;
    g_eax=mo_low(g_eax,mo_byte(MO_LAX));
    mo_test_al();
    return !(uint8_t)g_eax;
}
void fc_guest_nextstage(void) {
    uint32_t frame=g_esp-8;
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
    g_esp=frame;
    if (!mo_lax_pending()) {
        mo_store_byte(MO_LAX,0);
        g_eax=mo_low(g_eax,0);
        mo_test_al();
    } else {
#if defined(FC_DESKTOP_PLAYER) || defined(FC_MENUOPS_PREVIEW)
        if (!fc_mission_start_ok(1)) goto unavailable;
#endif
        MO_NOARGS(frame,0x40a6a9,FC_ENTRY(fc_guest_selectedmission));
        MO_CALL(frame,0x40a6b3,FC_ENTRY(fc_guest_missionpath),0x488c5c);
        player_test(g_eax);
        if (g_eax) {
            mo_mission_path(g_eax);
            MO_CALL(frame,0x40a6ec,FC_ENTRY(fc_guest_datapath),1,0x488c50);
            MO_CALL(frame,0x40a6f5,FC_ENTRY(fc_guest_bitmapload),g_eax);
            g_ecx=mo_word(MO_WIDTH);
            mo_put(MO_CARD,g_eax);
            if (mo_change_size(g_ecx)) {
                mo_resize(frame,0x40a730,640,480);
                g_eax=mo_word(MO_CARD);
            }
            mo_loading_art(frame,1);
        } else {
#if defined(FC_DESKTOP_PLAYER) || defined(FC_MENUOPS_PREVIEW)
unavailable:
#endif
            mo_store_byte(MO_PATH,0);
        }
        mo_store_byte(MO_LAX,1);
        g_eax=mo_low(g_eax,1);
    }
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_esp=frame+12;
}

/* Crime War's two-player setup shares the greater signed modifier.
   Assault separately transfers the chosen level in single-player mode. */
static void mo_publish_players(void) {
    uint8_t paired=(uint8_t)g_eax;
    g_ecx=2;
    g_eax=mo_word(PC_SESSION);
    if (paired) {
        mo_put(g_eax+PC_SESSION_PLAYERS,g_ecx);
        g_eax=g_ecx;
        mo_store_byte(PC_SAVE_PLAYERS,g_ecx);
        mo_put(PC_PLAYER_COUNT,g_eax);
    } else {
        g_edx=mo_word(PC_PLAYER_COUNT);
        mo_put(g_eax+PC_SESSION_PLAYERS,g_edx);
        g_eax=mo_word(PC_PLAYER_COUNT);
        mo_store_byte(PC_SAVE_PLAYERS,g_eax);
    }
    if (mo_byte(PC_SAVE_MODE)==FC_MENU_CAMPAIGN && g_eax==g_ecx) {
        g_eax=mo_low(g_eax,mo_byte(PC_SAVE_OPTION));
        g_ecx=mo_low(g_ecx,mo_byte(PC_SAVE_OPTION+1));
        if ((uint8_t)g_eax!=(uint8_t)g_ecx) {
            g_eax=(uint32_t)fc_coop_option((int8_t)g_eax,(int8_t)g_ecx);
            mo_store_byte(PC_SAVE_OPTION+1,g_eax);
            mo_store_byte(PC_SAVE_OPTION,g_eax);
        }
    } else g_eax=mo_low(g_eax,mo_byte(PC_SAVE_OPTION));
    g_edx=mo_word(PC_SESSION);
    g_ecx=(uint32_t)(int8_t)g_eax;
    mo_put(g_edx+PC_SESSION_OPTION_ONE,g_ecx);
    g_ecx=mo_word(PC_SESSION);
    g_eax=mo_i8(PC_SAVE_OPTION+1);
    mo_put(g_ecx+PC_SESSION_OPTION_TWO,g_eax);
    g_eax=mo_low(g_eax,mo_byte(PC_SAVE_MODE));
    mo_test_al();
    if (!(uint8_t)g_eax) {
        uint32_t count=mo_word(PC_PLAYER_COUNT);
        player_sub(count,1);
        if (count==1) {
            g_edx=mo_i8(PC_SAVE_PA);
            g_ecx=mo_word(PC_SESSION);
            g_eax=mo_i8(PC_SAVE_SELECTED+g_edx);
            mo_put(g_ecx+PC_SESSION_LEVEL,g_eax);
        }
    }
}
void fc_guest_launchmission(void) {
    uint32_t frame=g_esp-12;
    MEM32(frame+8)=g_ebp;
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
    MO_NOARGS(frame,0x40b593,FC_ENTRY(fc_guest_selectedmission));
    g_ebp=g_eax;
    mo_store_byte(0x486248,1);
    g_eax=mo_word(g_ebp+4);
    MO_CALL(frame,0x40b5a5,FC_ENTRY(fc_guest_missionpath),g_eax);
    mo_store_byte(MO_LAX,0);
    player_test(g_eax);
    if (g_eax) {
        mo_mission_path(g_eax);
        MO_CALL(frame,0x40b5db,FC_ENTRY(fc_guest_loadingcard),g_ebp);
    } else mo_store_byte(MO_PATH,0);
    MO_CALL(frame,0x40b5ee,FC_ENTRY(fc_guest_gearcommit),0);
    MO_CALL(frame,0x40b5f8,FC_ENTRY(fc_guest_gearcommit),1);
    MO_CALL(frame,0x40b602,FC_ENTRY(fc_guest_optionsread),0);
    MO_CALL(frame,0x40b60c,FC_ENTRY(fc_guest_optionsread),1);
    MO_NOARGS(frame,0x40b614,FC_ENTRY(fc_guest_sessionready));
    mo_publish_players();
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_ebp=MEM32(frame+8);
    g_esp=frame+16;
}

/* The movie uses the same presentation rectangle in both modes. Keep the
   original callers separate in the trace and leave decoding to the player. */
static void mo_outro(uint32_t frame,int assault) {
    MO_CALL(frame,assault?0x40973c:0x4098a6,FC_ENTRY(fc_guest_displayfill),0);
    mo_put(MO_MOVIE,0);
    g_edx=mo_word(g_esi+12);
    MO_CALL(frame,assault?0x409762:0x4098cc,FC_ENTRY(fc_guest_requestmovie),g_edx,0,0,41,640,398);
}

static void mo_campaign_result(uint32_t frame) {
    g_ecx=mo_word(PC_SESSION);
    g_edx=mo_word(g_ecx+PC_SESSION_STATUS);
    g_eax=g_edx==FC_STATUS_SUCCESS;
    player_sub(g_eax,1);
    if (g_eax) {
        MO_CALL(frame,0x409865,FC_ENTRY(fc_guest_nextstage),MO_PATH);
        mo_test_al();
        if ((uint8_t)g_eax) {
            g_eax=mo_low(g_eax,mo_byte(MO_PATH));
            mo_test_al();
            if (!(uint8_t)g_eax) {
                g_eax=mo_low(g_eax,1);
                return;
            }
            MO_NOARGS(frame,0x40987e,FC_ENTRY(fc_guest_displaypause));
            player_test(g_eax);
            if (g_eax) MO_CALL(frame,0x40988d,FC_ENTRY(fc_guest_processexit),UINT32_MAX);
            g_eax=mo_low(g_eax,0);
            mo_test_al();
            return;
        }
        MO_NOARGS(frame,0x40989d,FC_ENTRY(fc_guest_selectedmission));
        g_esi=g_eax;
        mo_outro(frame,0);
        g_ecx=mo_low(g_ecx,mo_byte(PC_SAVE_CW));
        g_eax=mo_low(g_eax,mo_byte(PC_SAVE_UNLOCKED));
        FcCampaignAdvance next=fc_campaign_advance((int8_t)g_ecx,(int8_t)g_eax);
        if (next.action==FC_PROGRESS_COMPLETE) {
            mo_store_byte(PC_SAVE_UNLOCKED,next.unlocked);
        } else if (next.action==FC_PROGRESS_NEXT) {
            /* The last INC retains carry from comparing the prior unlock
               byte against the index of the last campaign slot. */
            unsigned carry=(uint8_t)g_eax<FC_CAMPAIGN_SLOTS-1;
            g_eax=mo_low(g_eax,next.unlocked);
            player_flags(FK_NARROW(FK_INC,24),g_ecx<<24,1u<<24,carry);
            g_ecx=mo_low(g_ecx,next.selected);
            mo_store_byte(PC_SAVE_UNLOCKED,g_eax);
            g_eax=(uint32_t)(int8_t)g_ecx;
            mo_store_byte(PC_SAVE_CW,g_ecx);
            MO_CALL(frame,0x409909,FC_ENTRY(fc_guest_campaignmap),g_eax,0);
        }
    }
    g_ecx=mo_word(PC_SESSION);
    uint32_t status=mo_word(g_ecx+PC_SESSION_STATUS);
    player_sub(status,FC_STATUS_RETRY);
    g_eax=mo_low(g_eax,status!=FC_STATUS_RETRY);
    if (status==FC_STATUS_RETRY) mo_test_al();
}

static int mo_assault_finale(uint32_t frame) {
    g_edi=mo_word(MO_WIDTH);
    g_ebp=mo_word(MO_HEIGHT);
    MO_NOARGS(frame,0x4096c2,FC_ENTRY(fc_guest_selectedmission));
    g_esi=g_eax;
    g_eax=mo_i8(PC_SAVE_PA);
    mo_store_byte(PC_SAVE_RANK+g_eax,FC_ASSAULT_LEVELS);
    mo_store_byte(PC_SAVE_COMPLETE,1);
    /* Only the first five ranks participate in the all-maps flag. */
    for (unsigned index=0;index<FC_ASSAULT_REQUIRED;index++) {
        if ((int8_t)mo_byte(PC_SAVE_RANK+index)<=(int8_t)g_ebx) {
            mo_store_byte(PC_SAVE_COMPLETE,0);
            break;
        }
    }
    g_eax=mo_word(MO_RENDERER);
    player_test(g_eax);
    if ((int32_t)g_eax>0) MO_NOARGS(frame,0x409700,FC_ENTRY(fc_guest_displaypause));
    if (mo_change_size(mo_word(MO_WIDTH))) {
        g_ecx=mo_low(g_ecx,mo_byte(MO_WINDOWED));
        MO_CALL(frame,0x409732,FC_ENTRY(fc_guest_displaysetup),640,480,16,g_ecx,1);
    }
    mo_outro(frame,1);
    MO_NOARGS(frame,0x40976a,FC_ENTRY(fc_guest_movieactive));
    mo_test_al();
    while ((uint8_t)g_eax) {
        MO_NOARGS(frame,0x409773,FC_ENTRY(fc_guest_pumpmessages));
        mo_compare_byte(g_eax,1);
        if ((uint8_t)g_eax==1) {
            mo_store_byte(MO_ACTIVE,0);
            MO_CALL(frame,0x409785,FC_ENTRY(fc_guest_requestexit),UINT32_MAX);
        }
        MO_NOARGS(frame,0x40978d,FC_ENTRY(fc_guest_movieactive));
        mo_test_al();
    }
    if (mo_word(PC_PHASE)==FC_PHASE_RELOAD) {
        uint32_t level=mo_byte(PC_SAVE_PA);
        mo_compare_byte(level,FC_ASSAULT_SLOTS-1);
        if (level==FC_ASSAULT_SLOTS-1) {
            mo_put(PC_PHASE,FC_PHASE_RESULT);
            g_eax=mo_low(g_eax,1);
            return 1;
        }
    }
    g_eax=mo_low(g_eax,MEM8(frame+19));
    mo_test_al();
    if (!(uint8_t)g_eax) {
        player_sub(g_edi,640);
        if (g_edi==640) player_sub(g_ebp,480);
        if (g_edi!=640 || g_ebp!=480) mo_resize(frame,0x4097de,g_edi,g_ebp);
        g_eax=mo_word(MO_RENDERER);
        player_test(g_eax);
        if ((int32_t)g_eax>0) MO_NOARGS(frame,0x4097ef,FC_ENTRY(fc_guest_displayresume));
    }
    return 0;
}
static void mo_assault_result(uint32_t frame) {
    uint32_t state=mo_word(PC_PHASE);
    player_sub(state,FC_PHASE_RELOAD);
    if (state!=FC_PHASE_RELOAD) {
        g_eax=mo_word(PC_SESSION);
        uint32_t status=mo_word(g_eax+PC_SESSION_STATUS);
        player_sub(status,FC_STATUS_RETRY);
        MEM8(frame+19)=status!=FC_STATUS_RETRY;
    } else MEM8(frame+19)=0;
    MO_CALL(frame,0x409662,FC_ENTRY(fc_guest_leavesession),1);
    g_ecx=mo_i8(PC_SAVE_PA);
    g_esi=mo_word(PC_SESSION);
    g_eax=mo_low(g_eax,mo_byte(PC_SAVE_SELECTED+g_ecx));
    uint32_t live=mo_word(g_esi+PC_SESSION_LEVEL);
    g_edx=live-1;
    g_edi=(uint32_t)(int8_t)g_eax;
    if (fc_level_advanced((int8_t)g_edi,live) && mo_word(PC_PLAYER_COUNT)==1) {
        g_edx=mo_low(g_edx,mo_byte(PC_SAVE_RANK+g_ecx));
        enum FcAdvance advance=fc_assault_advance((int8_t)g_eax,(int8_t)g_edx);
        if (advance!=FC_PROGRESS_KEEP) {
            g_ebx=mo_low(g_ebx,FC_LAST_DIFFICULTY);
            mo_compare_byte(g_edx,g_ebx);
            if (advance==FC_PROGRESS_COMPLETE) {
                if (mo_assault_finale(frame)) return;
            } else {
                g_eax=mo_low(g_eax,g_eax+1);
                mo_store_byte(PC_SAVE_SELECTED+g_ecx,g_eax);
                g_eax=mo_i8(PC_SAVE_PA);
                uint32_t rank=PC_SAVE_RANK+g_eax;
                mo_store_byte(rank,mo_byte(rank)+1);
                g_ecx=mo_i8(PC_SAVE_PA);
                g_edx=mo_i8(PC_SAVE_SELECTED+g_ecx);
                mo_put(g_esi+PC_SESSION_LEVEL,g_edx);
            }
        }
    }
    state=mo_word(PC_PHASE);
    player_sub(state,FC_PHASE_RELOAD);
    if (state==FC_PHASE_RELOAD) {
        MO_NOARGS(frame,0x409825,FC_ENTRY(fc_guest_selectedmission));
        MO_CALL(frame,0x40982b,FC_ENTRY(fc_guest_loadingcard),g_eax);
    }
    g_eax=mo_low(g_eax,MEM8(frame+19));
    mo_test_al();
}
void fc_guest_missionresult(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_mission_result();
#endif
    uint32_t frame=g_esp-20;
    MEM32(frame+16)=g_ecx;
    MEM32(frame+12)=g_ebx;
    MEM32(frame+8)=g_ebp;
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
    g_eax=mo_low(g_eax,mo_byte(PC_SAVE_MODE));
    if ((uint8_t)g_eax) mo_campaign_result(frame);
    else mo_assault_result(frame);
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_ebp=MEM32(frame+8);
    g_ebx=MEM32(frame+12);
    g_ecx=MEM32(frame+16);
    g_esp=frame+24;
}

void fc_guest_drawpanel(void) {
    uint32_t frame=g_esp-16;
    g_ecx=mo_word(MO_ATLAS);
    MEM32(frame+12)=g_ebx;
    MEM32(frame+8)=g_ebp;
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
    g_esi=MEM32(frame+24);
    g_eax=mo_word(g_esi+8);
    MO_CALL(frame,0x40b2e3,FC_ENTRY(fc_guest_imageat),g_ecx,g_eax);
    player_test(g_eax);
    if (g_eax) {
        g_edx=mo_word(g_esi+4);
        g_ecx=mo_word(g_esi);
        MO_CALL(frame,0x40b2fd,FC_ENTRY(fc_guest_blitimage),g_eax,0,g_ecx,g_edx,0,0);
    }
    g_eax=mo_word(g_esi+32);
    player_test(g_eax);
    if (g_eax) {
        MO_CACHED(frame,0x40b30d,g_eax,g_esi);
        mo_drop(1);
    }
    g_eax=mo_word(g_esi+16);
    g_ebp=MEM32(frame+20);
    g_edi=0;
    if ((int32_t)g_eax>0) {
        g_ebx=0;
        do {
            g_edx=mo_word(g_esi+12);
            player_add(g_edx,g_ebx);
            g_edx+=g_ebx;
            MO_PENDING(frame,0x40b329,FC_ENTRY(fc_guest_buttondraw),g_ebp,g_esi,g_edx);
            /* A child may resize the list. */
            g_eax=mo_word(g_esi+16);
            mo_drop(3);
            ++g_edi;
            g_ebx+=44;
        } while ((int32_t)g_edi<(int32_t)g_eax);
    }
    g_eax=mo_word(g_esi+20);
    player_test(g_eax);
    if (g_eax) {
        g_ecx=mo_word(g_esi+24);
        MO_CALL(frame,0x40b349,FC_ENTRY(fc_guest_drawrows),g_ebp,g_eax,g_ecx);
    }
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_ebp=MEM32(frame+8);
    g_ebx=MEM32(frame+12);
    g_esp=frame+20;
}

void fc_guest_repaintpanel(void) {
    uint32_t sp=g_esp;
    MO_NOARGS(sp,0x40c690,FC_ENTRY(fc_guest_menuvisibility));
    g_eax=MEM32(sp+4);
    g_ecx=mo_word(g_eax+12);
    MO_CALL(sp,0x40c69e,FC_ENTRY(fc_guest_drawpanel),g_eax,g_ecx);
    g_esp=sp+4;
}

static void mo_draw_page(uint32_t sp) {
    static const uint32_t sites[]={0x40b26b,0x40b281,0x40b2a1,0x40b2c1};
    g_eax=mo_low(g_eax,mo_byte(MO_ACTIVE));
    mo_test_al();
    if ((uint8_t)g_eax) {
        MO_NOARGS(sp,0x40b259,FC_ENTRY(fc_guest_menuvisibility));
        g_eax=mo_word(PC_PAGE_LAYOUT);
        for (unsigned i=0;i<4;i++) {
            g_ecx=mo_word(g_eax+4*i);
            player_test(g_ecx);
            if (!g_ecx) continue;
            MO_PENDING(sp,sites[i],FC_ENTRY(fc_guest_drawpanel),g_eax,g_ecx);
            if (!i) g_eax=mo_word(PC_PAGE_LAYOUT);
            mo_drop(2);
            if (i==1 || i==2) {
                MO_PENDING(sp,i==1?0x40b28b:0x40b2ab,FC_ENTRY(fc_guest_resetgear),i-1);
                g_eax=mo_word(PC_PAGE_LAYOUT);
                mo_drop(1);
            }
        }
    }
    g_esp=sp+4;
}
void fc_guest_redrawmenu(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_return_to_menu();
#endif
    mo_draw_page(g_esp);
}

static int mo_inside(uint32_t button,uint32_t cursor,uint32_t size) {
    g_eax=mo_word(button);
    g_ecx=mo_word(cursor);
    player_sub(g_ecx,g_eax);
    if ((int32_t)g_ecx<(int32_t)g_eax) return 0;
    g_edx=MEM32(size)+g_eax;
    player_sub(g_ecx,g_edx);
    return (int32_t)g_ecx<(int32_t)g_edx;
}
static void mo_hover_button(uint32_t frame) {
    if (!mo_inside(g_esi+8,MO_X,frame+16) || !mo_inside(g_esi+12,MO_Y,frame+20)) {
        MO_CALL(frame,0x40b8c5,FC_ENTRY(fc_guest_buttonleave),g_edi,g_esi);
        g_ebx=mo_low(g_ebx,g_eax);
        return;
    }
    MO_CALL(frame,0x40b891,FC_ENTRY(fc_guest_buttonenter),g_edi,g_esi);
    g_ebx=mo_low(g_ebx,g_eax);
    uint32_t down=mo_byte(MO_HELD);
    mo_test_byte(down,1);
    if (down&1) {
        MO_CALL(frame,0x40b8a6,FC_ENTRY(fc_guest_buttonpress),g_edi,g_esi);
        MEM8(frame+40)=1;
    } else MO_CALL(frame,0x40b8b7,FC_ENTRY(fc_guest_buttonrelease),g_edi,g_esi);
    g_ebx|=(uint8_t)g_eax;
}
/* Non-map radio groups do not consult the campaign limit. */
static int mo_choice_allowed(uint32_t frame) {
    uint32_t action=mo_word(g_esi+32);
    player_sub(action,0x40a7f0);
    if (action!=0x40a7f0) return 1;
    uint32_t mode=mo_byte(PC_SAVE_MODE);
    mo_compare_byte(mode,1);
    if (mode==1) {
        g_eax=mo_word(g_esi);
        MO_PENDING(frame,0x40b901,FC_ENTRY(fc_guest_mapindex),MO_CRIME_ROWS,8,g_eax);
        g_ecx=mo_i8(PC_SAVE_UNLOCKED);
        mo_drop(3);
        player_sub(g_eax,g_ecx);
        return (int32_t)g_eax<=(int32_t)g_ecx;
    }
    MO_NOARGS(frame,0x40b916,FC_ENTRY(fc_guest_sessionready));
    mo_test_al();
    if (!(uint8_t)g_eax) return 1;
    MO_NOARGS(frame,0x40b91f,FC_ENTRY(fc_guest_sessionhost));
    mo_test_al();
    return (uint8_t)g_eax!=0;
}
static int mo_update_button(uint32_t frame) {
    g_eax=frame+20;
    g_ecx=frame+16;
    MO_PENDING(frame,0x40b851,FC_ENTRY(fc_guest_buttonsize),g_esi,g_ecx,g_eax);
    g_edi=MEM32(frame+36);
    mo_drop(3);
    if ((uint8_t)g_eax==1) mo_hover_button(frame);
    g_ebp=mo_word(g_esi+24);
    g_eax=MEM32(frame+24);
    if (g_eax!=g_ebp) {
        g_eax=mo_low(g_eax,mo_byte(g_esi+28));
        mo_test_al();
        if ((uint8_t)g_eax) {
            if (!mo_choice_allowed(frame)) {
                MO_CALL(frame,0x40b92a,FC_ENTRY(fc_guest_menuchime),3);
                mo_put(g_esi+24,0);
                return 0;
            }
            MO_CALL(frame,0x40b946,FC_ENTRY(fc_guest_panelfill),g_edi,0);
            mo_put(g_esi+24,g_ebp);
        }
        g_edx=MEM32(frame+32);
        MO_CALL(frame,0x40b958,FC_ENTRY(fc_guest_buttondraw),g_edx,g_edi,g_esi);
    }
    mo_test_byte(g_ebx,g_ebx);
    if ((uint8_t)g_ebx) {
        MO_CALL(frame,0x40b966,FC_ENTRY(fc_guest_menuchime),0);
        MO_SLOT(frame,0x40b971,g_esi+32,g_esi,0);
        mo_drop(2);
    }
    return 1;
}
void fc_guest_pressbutton(void) {
    uint32_t frame=g_esp-28;
    MEM32(frame+12)=g_ebx;
    MEM32(frame+8)=g_ebp;
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
    g_esi=MEM32(frame+40);
    g_ebx=mo_low(g_ebx,0);
    g_eax=mo_word(g_esi+24);
    /* The button argument becomes a held byte. A blocked radio can leave
       that byte set, while returning zero to the calling panel. */
    MEM8(frame+40)=0;
    MEM32(frame+24)=g_eax;
    mo_test_byte(g_eax,12);
    g_esp=frame;
    int admitted=!(g_eax&12);
#if defined(FC_DESKTOP_PLAYER) || defined(FC_MENUOPS_PREVIEW)
    if (admitted && fc_custom_blocks_button(g_esi)) admitted=0;
#endif
    int handled=admitted && mo_update_button(frame);
    g_eax=mo_low(g_eax,handled?MEM8(frame+40):0);
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_ebp=MEM32(frame+8);
    g_ebx=MEM32(frame+12);
    player_add(frame+16,12);
    g_esp=frame+32;
}

void fc_guest_scanpanel(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ecx;
    MEM8(sp-1)=0;
    MO_NOARGS(sp-4,0x40b7c6,FC_ENTRY(fc_guest_dialogready));
    mo_test_al();
    if ((uint8_t)g_eax) {
        g_eax=mo_low(g_eax,0);
        mo_test_al();
    } else {
        MEM32(sp-8)=g_edi;
        MEM32(sp-12)=g_esi;
        g_esi=MEM32(sp+8);
        g_edi=0;
        g_eax=mo_word(g_esi+16);
        player_test(g_eax);
        if ((int32_t)g_eax>0) {
            MEM32(sp-16)=g_ebp;
            MEM32(sp-20)=g_ebx;
            g_ebx=MEM32(sp+4);
            g_ebp=0;
            do {
                g_eax=mo_word(g_esi+12);
                player_add(g_eax,g_ebp);
                g_eax+=g_ebp;
                MO_PENDING(sp-20,0x40b7f2,FC_ENTRY(fc_guest_pressbutton),g_ebx,g_esi,g_eax);
                g_ecx=mo_low(g_ecx,MEM8(sp-1));
                mo_drop(3);
                g_ecx|=(uint8_t)g_eax;
                g_eax=mo_word(g_esi+16);
                ++g_edi;
                g_ebp+=44;
                player_sub(g_edi,g_eax);
                MEM8(sp-1)=(uint8_t)g_ecx;
            } while ((int32_t)g_edi<(int32_t)g_eax);
            g_ebx=MEM32(sp-20);
            g_ebp=MEM32(sp-16);
        }
        g_eax=mo_low(g_eax,MEM8(sp-1));
        g_esi=MEM32(sp-12);
        g_edi=MEM32(sp-8);
    }
    g_ecx=MEM32(sp-4);
    g_esp=sp+4;
}

/* Re-fetch the active layout after panel callbacks. They can change the
   page and invalidate the next panel address. Only clicks accumulate AL. */
static void mo_scan_page(uint32_t frame,int clicking) {
    static const uint32_t motion[]={0x40bb8d,0x40bba3,0x40bbb9,0x40bbcf};
    static const uint32_t clicks[]={0x40bc6c,0x40bc84,0x40bc9c,0x40bcb4};
    for (unsigned i=0;i<4;i++) {
        g_ecx=mo_word(g_eax+4*i);
        player_test(g_ecx);
        if (!g_ecx) continue;
        MO_PENDING(frame,clicking?clicks[i]:motion[i],FC_ENTRY(fc_guest_scanpanel),g_eax,g_ecx);
        if (clicking) {
            if (!i) g_ebx=mo_low(g_ebx,g_eax);
            mo_drop(2);
            if (i) g_ebx|=(uint8_t)g_eax;
            if (i!=3) g_eax=mo_word(PC_PAGE_LAYOUT);
        } else {
            if (i!=3) g_eax=mo_word(PC_PAGE_LAYOUT);
            mo_drop(2);
        }
    }
}

void fc_guest_dispatchmenu(void) {
    uint32_t frame=g_esp-4;
    MEM32(frame)=g_esi;
    MO_NOARGS(frame,0x40bb41,FC_ENTRY(fc_guest_movieactive));
    mo_test_al();
    if (!(uint8_t)g_eax) {
        g_eax=mo_word(MO_X);
        g_ecx=MEM32(frame+8);
        g_edx=MEM32(frame+12);
        g_esi=mo_word(MO_Y);
        player_sub(g_eax,g_ecx);
        if (g_eax==g_ecx) player_sub(g_esi,g_edx);
        if (g_eax!=g_ecx || g_esi!=g_edx) {
            mo_put(MO_LAST_X,g_eax);
            g_eax=mo_word(PC_PAGE_LAYOUT);
            mo_put(MO_LAST_Y,g_esi);
            mo_put(MO_X,g_ecx);
            mo_put(MO_Y,g_edx);
            mo_scan_page(frame,0);
        }
    }
    g_esi=MEM32(frame);
    g_esp=frame+8;
}

static void mo_dismiss(uint32_t frame) {
    MO_NOARGS(frame,0x40bc20,FC_ENTRY(fc_guest_sessionbit));
    MO_CALL(frame,0x40bc26,FC_ENTRY(fc_guest_clearready),g_eax);
    MO_NOARGS(frame,0x40bc2e,FC_ENTRY(fc_guest_sendready));
    g_eax=mo_low(g_eax,mo_byte(MO_PEER_MASK));
    MO_CALL(frame,0x40bc3b,FC_ENTRY(fc_guest_rowmask),g_eax,1);
    MO_NOARGS(frame,0x40bc43,FC_ENTRY(fc_guest_refreshmenu));
    MO_NOARGS(frame,0x40bc48,FC_ENTRY(fc_guest_redrawmenu));
}
static void mo_click_changed(uint32_t frame) {
    g_ebx=mo_low(g_ebx,0);
    mo_test_byte(0,0);
    MO_NOARGS(frame,0x40bc17,FC_ENTRY(fc_guest_dialogready));
    mo_test_al();
    if ((uint8_t)g_eax) mo_dismiss(frame);
    g_ecx=mo_word(MO_HELD);
    g_eax=mo_word(PC_PAGE_LAYOUT);
    mo_put(MO_LAST_HELD,g_ecx);
    mo_put(MO_HELD,g_esi);
    mo_scan_page(frame,1);
    g_eax=mo_low(g_eax,MEM8(frame+16));
    mo_test_al();
    if ((uint8_t)g_eax) {
        mo_test_byte(g_ebx,g_ebx);
        if (!(uint8_t)g_ebx) MO_CALL(frame,0x40bccc,FC_ENTRY(fc_guest_menuchime),3);
    }
}
void fc_guest_menumouse(void) {
    uint32_t frame=g_esp-8;
    MEM32(frame+4)=g_ebx;
    MEM32(frame)=g_esi;
    MO_NOARGS(frame,0x40bbe2,FC_ENTRY(fc_guest_movieactive));
    mo_test_al();
    if ((uint8_t)g_eax) {
        MO_NOARGS(frame,0x40bcd7,FC_ENTRY(fc_guest_stopmovie));
        uint32_t state=mo_word(PC_PHASE);
        player_sub(state,5);
        if (state==5) {
            g_edx=mo_word(MO_WINDOW);
            MO_SLOT(frame,0x40bcf6,MO_SHOW,g_edx,0);
        } else MO_NOARGS(frame,0x40bce5,FC_ENTRY(fc_guest_redrawmenu));
    } else {
        uint32_t down=MEM8(frame+16);
        g_esi=MEM32(frame+12);
        g_eax=mo_word(MO_HELD);
        g_esi=mo_change_buttons(g_eax,g_esi,down);
        player_sub(g_esi,g_eax);
        if (g_esi!=g_eax) mo_click_changed(frame);
    }
    g_esi=MEM32(frame);
    g_ebx=MEM32(frame+4);
    g_esp=frame+12;
}

static void mo_peer_layout(uint32_t sp) {
    g_ecx=mo_word(PC_SESSION);
    g_eax=2;
    mo_put(PC_PLAYER_COUNT,g_eax);
    mo_store_byte(PC_SAVE_PLAYERS,g_eax);
    mo_put(g_ecx+PC_SESSION_PLAYERS,g_eax);
    g_edx=mo_word(PC_PLAYER_COUNT);
    g_eax=mo_word(PC_PAGE_LAYOUT);
    player_flags(FK_DEC,g_edx,1,g_flag_cf);
    --g_edx;
    MO_PENDING(sp,0x40c468,FC_ENTRY(fc_guest_rowselect),g_eax,0x4879f4,g_edx);
    g_ecx=mo_word(PC_PLAYER_COUNT);
    g_edx=mo_word(PC_PAGE_LAYOUT);
    mo_drop(3);
    player_flags(FK_DEC,g_ecx,1,g_flag_cf);
    --g_ecx;
    MO_CALL(sp,0x40c484,FC_ENTRY(fc_guest_rowselect),g_edx,0x4876d4,g_ecx);
    MO_NOARGS(sp,0x40c48c,FC_ENTRY(fc_guest_sessionhost));
    mo_test_al();
    if ((uint8_t)g_eax) MO_PENDING(sp,0x40c4a1,FC_ENTRY(fc_guest_buttonrestore),0x487a70);
    else MO_PENDING(sp,0x40c49a,FC_ENTRY(fc_guest_buttonhide),0x487a70);
    g_eax=mo_low_half(g_eax,mo_i8(PC_SAVE_MODE));
    g_ecx=mo_word(PC_PAGE_LAYOUT);
    mo_drop(1);
    MO_PENDING(sp,0x40c4be,FC_ENTRY(fc_guest_rowselect),g_ecx,0x4879e0,g_eax);
    g_edx=mo_low_half(g_edx,mo_i8(PC_SAVE_MODE));
    g_eax=mo_word(PC_PAGE_LAYOUT);
    mo_drop(3);
    MO_CALL(sp,0x40c4da,FC_ENTRY(fc_guest_rowselect),g_eax,0x4876c0,g_edx);
}
/* S-4 contains the final button argument in both dispatch predecessors.
   A blocked peer selection returns through the normal page repaint tail. */
static void mo_finalize_layout(void) {
    mo_drop(1);
    uint32_t sp=g_esp;
    MO_NOARGS(sp,0x40c5df,FC_ENTRY(fc_guest_sessionready));
    mo_test_al();
    if ((uint8_t)g_eax) {
        MO_NOARGS(sp,0x40c5e8,FC_ENTRY(fc_guest_dialogready));
        mo_test_al();
        if ((uint8_t)g_eax) {
            MO_CALL(sp,0x40c5f6,FC_ENTRY(fc_guest_buttonhide),0x487a9c);
            mo_draw_page(sp);
            return;
        }
        MO_CALL(sp,0x40c608,FC_ENTRY(fc_guest_buttonrestore),0x487a9c);
    } else MO_CALL(sp,0x40c608,FC_ENTRY(fc_guest_buttonrestore),0x48798c);
    g_esp=sp+4;
}
void fc_guest_resume_refreshmenu_0(void) { mo_finalize_layout(); }
void fc_guest_refreshmenu(void) {
    uint32_t sp=g_esp;
    MO_NOARGS(sp,0x40c430,FC_ENTRY(fc_guest_sessionready));
    mo_test_al();
    int peer=(uint8_t)g_eax!=0;
    if (peer) {
        mo_peer_layout(sp);
        MO_NOARGS(sp,0x40c4e2,FC_ENTRY(fc_guest_sessionhost));
        mo_test_al();
    }
    if (peer && (uint8_t)g_eax) {
        MO_CALL(sp,0x40c4ef,FC_ENTRY(fc_guest_menusides),0,1);
        MO_CALL(sp,0x40c4fb,FC_ENTRY(fc_guest_menusides),1,0);
        MO_CALL(sp,0x40c505,FC_ENTRY(fc_guest_menuaux),1);
        MO_CALL(sp,0x40c512,FC_ENTRY(fc_guest_buttonenable),0x487f90);
        MO_CALL(sp,0x40c51f,FC_ENTRY(fc_guest_buttonenable),0x487fbc);
        MO_CALL(sp,0x40c52c,FC_ENTRY(fc_guest_buttondisable),0x4880f0);
        MO_PENDING(sp,0x40c539,FC_ENTRY(fc_guest_buttondisable),0x48811c);
    } else {
        if (peer) {
            MO_CALL(sp,0x40c545,FC_ENTRY(fc_guest_menusides),1,1);
            MO_CALL(sp,0x40c551,FC_ENTRY(fc_guest_menusides),0,0);
            MO_CALL(sp,0x40c55b,FC_ENTRY(fc_guest_menuaux),0);
            MO_CALL(sp,0x40c568,FC_ENTRY(fc_guest_buttondisable),0x487f90);
            MO_CALL(sp,0x40c575,FC_ENTRY(fc_guest_buttondisable),0x487fbc);
        } else {
            MO_CALL(sp,0x40c580,FC_ENTRY(fc_guest_menusides),0,1);
            MO_CALL(sp,0x40c58c,FC_ENTRY(fc_guest_menusides),1,1);
            MO_CALL(sp,0x40c596,FC_ENTRY(fc_guest_menuaux),1);
            MO_CALL(sp,0x40c5a3,FC_ENTRY(fc_guest_buttonenable),0x487908);
            MO_CALL(sp,0x40c5b0,FC_ENTRY(fc_guest_buttonenable),0x487f90);
            MO_CALL(sp,0x40c5bd,FC_ENTRY(fc_guest_buttonenable),0x487fbc);
        }
        MO_CALL(sp,0x40c5ca,FC_ENTRY(fc_guest_buttonenable),0x4880f0);
        MO_PENDING(sp,0x40c5d7,FC_ENTRY(fc_guest_buttonenable),0x48811c);
    }
    mo_finalize_layout();
}

/* Read the signed choice through the current icon pointer before clearing
   each pending byte. The menu tick tests the change flag separately. */
void fc_guest_consume_pending_weapon_rows(void) {
    uint32_t frame=g_esp-12;
    MEM32(frame+8)=g_ebx;
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
    g_ebx=PC_MENU_WEAPON_PENDING;
    for (unsigned player=0;player<2;player++) {
        for (unsigned group=0;group<3;group++) {
            unsigned slot=pc_menu_weapon_slot(player,group);
            g_edi=pc_menu_weapon_icon_pointer(slot);
            g_esi=group;
            uint32_t pending=mo_byte(g_ebx+g_esi);
            if (pending) {
                mo_compare_byte(pending,0);
                g_eax=mo_word(g_edi);
                MO_CALL(frame,0x40c748,FC_ENTRY(fc_guest_choicevalue),g_eax);
                mo_store_byte(g_ebx+g_esi,0);
            }
        }
        g_ebx+=3;
    }
    player_sub(g_edi+4,pc_menu_weapon_icon_pointer(6));
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_ebx=MEM32(frame+8);
    g_esp=frame+16;
}

/* ESI carries a pending action and the top stack slot saves the caller's
   ESI. A launch rejected by the preview consumes the pending action. */
static void mo_consume_action(void) {
    const uint32_t frame=g_esp;
#if defined(FC_DESKTOP_PLAYER) || defined(FC_MENUOPS_PREVIEW)
    if (g_esi==4 && !fc_mission_start_ok(0)) g_esi=0;
#endif
    player_sub(g_esi,4);
    mo_put(MO_ACTION,0);
    if (g_esi==4) MO_NOARGS(frame,0x40b471,FC_ENTRY(fc_guest_launchmission));
    g_eax=g_esi;
    g_esi=MEM32(frame);
    g_esp=frame+8;
}
void fc_guest_resume_menuaction_0(void) { mo_consume_action(); }
static void mo_tick_panels(uint32_t frame) {
    static const uint32_t sites[]={0x40b3ed,0x40b404,0x40b41b,0x40b432};
    g_eax=mo_word(PC_PAGE_LAYOUT);
    g_esi=MEM32(frame+8);
    for (unsigned i=0;i<4;i++) {
        g_ecx=mo_word(g_eax+4*i);
        player_test(g_ecx);
        if (g_ecx) {
            MO_PENDING(frame,sites[i],FC_ENTRY(fc_guest_paneltick),g_esi,g_eax,g_ecx);
            g_eax=mo_word(PC_PAGE_LAYOUT);
            mo_drop(3);
        }
    }
    g_ecx=mo_low(g_ecx,mo_byte(PC_MENU_WEAPON_CHANGED));
    mo_test_byte(g_ecx,g_ecx);
    if ((uint8_t)g_ecx) {
        MO_NOARGS(frame,0x40b449,FC_ENTRY(fc_guest_consume_pending_weapon_rows));
        g_eax=mo_word(PC_PAGE_LAYOUT);
    }
    g_ecx=mo_word(g_eax+16)&~1u;
    mo_put(g_eax+16,g_ecx);
    g_esi=mo_word(MO_ACTION);
}
void fc_guest_menuaction(void) {
    uint32_t frame=g_esp-4;
    g_eax=mo_low(g_eax,mo_byte(MO_ACTIVE));
    MEM32(frame)=g_esi;
    g_esp=frame;
    mo_test_al();
    if (!(uint8_t)g_eax) g_eax=mo_word(MO_ACTION);
    else {
        g_ecx=mo_word(PC_PHASE);
        g_eax=5;
        player_sub(g_ecx,5);
        if (g_ecx!=5) {
            MO_CALL(frame,0x40b3b6,mo_poll,0);
            MO_NOARGS(frame,0x40b3be,FC_ENTRY(fc_guest_sessionlocked));
            mo_test_al();
            if ((uint8_t)g_eax) {
                MO_CALL(frame,0x40b3c9,FC_ENTRY(fc_guest_locksession),0);
                g_esi=4;
            } else mo_tick_panels(frame);
            mo_consume_action();
            return;
        }
    }
    g_esi=MEM32(frame);
    g_esp=frame+8;
}

void fc_guest_menuatlas(void) {
    g_eax=mo_word(MO_ATLAS);
    g_esp+=4;
}
void fc_guest_menuidle(void) { g_esp+=4; }

static void mo_menu_font(uint32_t frame) {
    MO_SLOT(frame,0x40ae19,MO_GETDC,g_eax);
    g_esi=g_eax;
    MO_SLOT(frame,0x40ae40,MO_NEWFONT,16,12,0,0,400,0,0,0,0,0,0,1,49,0);
    g_edi=mo_word(MO_SELECT);
    mo_put(MO_FONT,g_eax);
    MO_CACHED(frame,0x40ae53,g_edi,g_esi,g_eax);
    g_ebp=g_eax;
    MO_SLOT(frame,0x40ae5a,MO_BKMODE,g_esi,1);
    MO_SLOT(frame,0x40ae63,MO_BKCOLOR,g_esi,0);
    MO_SLOT(frame,0x40ae6f,MO_COLOR,g_esi,0xffc4c4);
    MO_CACHED(frame,0x40ae77,g_edi,g_esi,g_ebp);
    g_ecx=mo_word(MO_WINDOW);
    MO_SLOT(frame,0x40ae81,MO_RELEASEDC,g_ecx,g_esi);
}
static void mo_menu_defaults(uint32_t frame) {
    MO_CALL(frame,0x40aeaf,FC_ENTRY(fc_guest_menulayout),0);
    g_edx=mo_word(PC_SESSION);
    mo_put(g_edx+PC_SESSION_OPTION_ONE,1);
    g_eax=mo_word(PC_SESSION);
    mo_put(g_eax+PC_SESSION_OPTION_TWO,1);
    MO_CALL(frame,0x40aed5,FC_ENTRY(fc_guest_optionswrite),0);
    MO_PENDING(frame,0x40aedf,FC_ENTRY(fc_guest_optionswrite),1);
    g_ebp=mo_word(PC_PLAYER_COUNT);
    g_ecx=mo_word(PC_PAGE_LAYOUT);
    mo_drop(1);
    player_sub(g_ebp,1);
    g_eax=g_ebp!=1;
    MO_PENDING(frame,0x40af02,FC_ENTRY(fc_guest_rowselect),g_ecx,0x4876d4,g_eax);
    g_edx=mo_low_half(g_edx,mo_i8(PC_SAVE_MODE));
    g_eax=mo_word(PC_PAGE_LAYOUT);
    mo_drop(3);
    MO_PENDING(frame,0x40af1e,FC_ENTRY(fc_guest_rowselect),g_eax,0x4876c0,g_edx);
    for (unsigned crime=0;crime<2;crime++) {
        g_eax=mo_i8(crime?PC_SAVE_CW:PC_SAVE_PA);
        mo_drop(3);
        g_ecx=g_eax*3;
        g_eax=mo_word(PC_PAGE_LAYOUT);
        uint32_t description=crime?MO_CRIME_ROWS:MO_ASSAULT_ROWS;
        g_edx=mo_low_half(g_edx,mo_u16(description+8*g_ecx+20));
        MO_PENDING(frame,crime?0x40af6a:0x40af44,FC_ENTRY(fc_guest_rowselect),
                   g_eax,crime?0x488228:0x488200,g_edx);
    }
    mo_drop(3);
    MO_NOARGS(frame,0x40af72,FC_ENTRY(fc_guest_menuidle));
    MO_NOARGS(frame,0x40af77,FC_ENTRY(fc_guest_refreshmenu));
}
void fc_guest_menuinit(void) {
    uint32_t frame=g_esp-12;
    g_eax=mo_word(MO_WINDOW);
    MEM32(frame+8)=g_ebp;
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
    mo_menu_font(frame);
    MO_CALL(frame,0x40ae89,FC_ENTRY(fc_guest_settingsinit),1);
    MO_CALL(frame,0x40ae96,FC_ENTRY(fc_guest_bitmaploadlist),0x488c80);
    mo_put(MO_ATLAS,g_eax);
    player_test(g_eax);
    if (g_eax) {
        mo_menu_defaults(frame);
        g_eax=mo_low(g_eax,1);
    } else mo_test_al();
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_ebp=MEM32(frame+8);
    g_esp=frame+16;
}

static int mo_hardware_selected(void) {
    g_eax=mo_low(g_eax,mo_byte(MO_GLIDE));
    mo_test_al();
    if (!(uint8_t)g_eax) {
        g_eax=mo_low(g_eax,mo_byte(MO_THRASH));
        mo_test_al();
    }
    return (uint8_t)g_eax!=0;
}
static int mo_restore_display(uint32_t sp) {
    g_eax=mo_word(MO_CARD);
    player_test(g_eax);
    if (g_eax) {
        MO_CALL(sp,0x40afaa,FC_ENTRY(fc_guest_bitmaprelease),g_eax);
        mo_put(MO_CARD,0);
        MO_CALL(sp,0x40afbe,FC_ENTRY(fc_guest_displayfill),0);
    }
    if (mo_hardware_selected()) {
        MO_NOARGS(sp,0x40afd8,FC_ENTRY(fc_guest_displayresume));
        player_test(g_eax);
        if (g_eax) {
            g_eax=mo_word(MO_WINDOW);
            MO_SLOT(sp,0x40aff3,MO_MESSAGE,g_eax,0x488cdc,0x488d18,48);
            return 0;
        }
    }
    /* Consult both options again after the device transition. */
    int hardware=mo_hardware_selected();
    g_eax=mo_low(g_eax,mo_byte(MO_WINDOWED));
    mo_test_al();
    if ((uint8_t)g_eax) MO_NOARGS(sp,hardware?0x40b054:0x40b017,FC_ENTRY(fc_guest_cursorhide));
    if (hardware) return 1;
    g_ecx=mo_low(g_ecx,mo_byte(MO_RESTORE));
    MO_CALL(sp,0x40b023,FC_ENTRY(fc_guest_modeselect),g_ecx);
    mo_compare_byte(g_eax,1);
    if ((uint8_t)g_eax==1) return 1;
    g_edx=mo_word(MO_WINDOW);
    MO_SLOT(sp,0x40b042,MO_MESSAGE,g_edx,0x488c8c,0x488ccc,48);
    return 0;
}
void fc_guest_menuclose(void) {
    uint32_t sp=g_esp;
    int success=mo_restore_display(sp);
    g_eax=mo_low(g_eax,success);
    if (!success) mo_test_al();
    g_esp=sp+4;
}

void fc_guest_menurelease(void) {
    uint32_t sp=g_esp;
    g_eax=mo_low(g_eax,mo_byte(PC_SAVE_EFFECTS+2));
    g_ecx=mo_low(g_ecx,mo_byte(PC_SAVE_MUSIC));
    g_edx=mo_low(g_edx,mo_byte(PC_SAVE_EFFECTS));
    MO_CALL(sp,0x40b074,FC_ENTRY(fc_guest_volumesave),g_edx,g_ecx,g_eax);
    g_eax=mo_word(MO_ATLAS);
    player_test(g_eax);
    if (g_eax) MO_CALL(sp,0x40b086,FC_ENTRY(fc_guest_bitmapfreelist),g_eax);
    g_eax=mo_word(MO_FONT);
    player_test(g_eax);
    if (g_eax) MO_SLOT(sp,0x40b098,MO_DELETE,g_eax);
    g_eax=mo_word(MO_CARD);
    player_test(g_eax);
    if (g_eax) {
        MO_CALL(sp,0x40b0a8,FC_ENTRY(fc_guest_bitmaprelease),g_eax);
        mo_put(MO_CARD,0);
    }
    g_eax=mo_low(g_eax,1);
    g_esp=sp+4;
}

static void mo_menu_session(uint32_t frame) {
    g_ebp=0;
    player_test(0);
    MO_PENDING(frame,0x40bd07,FC_ENTRY(fc_guest_leavesession),1);
    g_eax=mo_word(PC_SESSION);
    mo_drop(1);
    g_ecx=mo_low(g_ecx,mo_byte(g_eax+PC_SESSION_REWARDS));
    mo_store_byte(PC_SAVE_REWARDS,g_ecx);
    g_edx=mo_low(g_edx,mo_byte(g_eax+PC_SESSION_REWARDS+4));
    mo_store_byte(PC_SAVE_REWARDS+1,g_edx);
    g_ecx=mo_low(g_ecx,mo_byte(g_eax+PC_SESSION_REWARDS+8));
    g_edx=mo_word(PC_PAGE_LAYOUT);
    mo_store_byte(PC_SAVE_REWARDS+2,g_ecx);
    mo_store_byte(MO_PEER_MASK,0);
    mo_put(MO_ROLE,UINT32_MAX);
    g_esi=mo_word(g_eax+PC_SESSION_LEVEL);
    MO_PENDING(frame,0x40bd59,FC_ENTRY(fc_guest_rowselect),g_edx,0x488800,g_esi);
    g_eax=mo_word(PC_PAGE_LAYOUT);
    mo_drop(3);
    MO_CALL(frame,0x40bd6d,FC_ENTRY(fc_guest_rowselect),g_eax,0x488814,g_esi);
    MO_NOARGS(frame,0x40bd75,FC_ENTRY(fc_guest_sessionbit));
    MO_CALL(frame,0x40bd7b,FC_ENTRY(fc_guest_clearready),g_eax);
    MO_NOARGS(frame,0x40bd83,FC_ENTRY(fc_guest_refreshmenu));
    MO_NOARGS(frame,0x40bd88,FC_ENTRY(fc_guest_restoremenu));
    g_ecx=mo_low(g_ecx,mo_byte(MO_PEER_MASK));
    MO_CALL(frame,0x40bd95,FC_ENTRY(fc_guest_rowmask),g_ecx,g_ebp);
    MO_NOARGS(frame,0x40bd9d,FC_ENTRY(fc_guest_audioclose));
}
static void mo_begin_presentation(uint32_t frame) {
    g_eax=mo_low(g_eax,mo_byte(MO_GLIDE));
    g_edx=mo_low(g_edx,mo_byte(MO_WINDOWED));
    mo_test_al();
    mo_store_byte(MO_RESTORE,g_edx);
    mo_store_byte(MO_ACTIVE,1);
    if (!(uint8_t)g_eax) {
        g_eax=mo_low(g_eax,mo_byte(MO_THRASH));
        mo_test_al();
    }
    if ((uint8_t)g_eax) {
        MO_NOARGS(frame,0x40bdc7,FC_ENTRY(fc_guest_displaypause));
        player_test(g_eax);
        if (g_eax) MO_CALL(frame,0x40bdd2,FC_ENTRY(fc_guest_processexit),UINT32_MAX);
    }
    if (mo_change_size(mo_word(MO_WIDTH))) mo_resize(frame,0x40be06,640,480);
    MO_NOARGS(frame,0x40be0e,FC_ENTRY(fc_guest_displaygdi));
    MO_NOARGS(frame,0x40be13,FC_ENTRY(fc_guest_cursorshow));
    MO_NOARGS(frame,0x40be18,FC_ENTRY(fc_guest_movieactive));
    mo_test_al();
    if (!(uint8_t)g_eax) MO_NOARGS(frame,0x40be21,FC_ENTRY(fc_guest_redrawmenu));
}
static void mo_wait_for_action(uint32_t frame) {
    /* The menu caches one clock import. Each action computes a delta from
       the previous post-tick reading, then samples again before exit. */
    FcMenuPacing pace={0};
    g_edi=mo_word(MO_CLOCK);
    mo_method(0x40be2c,g_edi,1);
    g_esi=g_eax;
    do {
        MO_NOARGS(frame,0x40be30,FC_ENTRY(fc_guest_pumpmessages));
        mo_compare_byte(g_eax,1);
        if ((uint8_t)g_eax==1) MO_CALL(frame,0x40be3b,FC_ENTRY(fc_guest_requestexit),UINT32_MAX);
        MO_NOARGS(frame,0x40be43,FC_ENTRY(fc_guest_movieactive));
        mo_test_al();
        if (!(uint8_t)g_eax) {
            mo_method(0x40be4c,g_edi,1);
            uint32_t last_ms=g_esi,begin_ms=g_eax;
            player_sub(g_eax,g_esi);
            g_eax=fc_menu_elapsed(last_ms,begin_ms);
            MO_CALL(frame,0x40be51,FC_ENTRY(fc_guest_menuaction),g_eax);
            g_ebp=g_eax;
            uint32_t remaining_ms=fc_preview_remaining_ms();
            if (fc_menu_picture_wait(pace,remaining_ms,begin_ms,g_ebp)) fc_wait_frontend();
            mo_method(0x40be5b,g_edi,1);
            if (g_ebp) FC_MENUOPS_CLOCK_SOURCE(0x40be5d,g_eax);
            g_esi=g_eax;
            fc_menu_observe(&pace,remaining_ms,begin_ms,g_esi);
            if (fc_menu_idle(last_ms,begin_ms,g_esi,g_ebp) && !fc_menu_expiring(pace,g_esi))
                fc_wait_frontend();
        }
        player_test(g_ebp);
    } while (!g_ebp);
}
static void mo_end_presentation(uint32_t frame) {
    mo_store_byte(MO_ACTIVE,0);
    MO_SLOT(frame,0x40be6f,MO_WAIT,500);
    MO_SLOT(frame,0x40be7b,MO_SOUND,0,0,0);
    MO_NOARGS(frame,0x40be81,FC_ENTRY(fc_guest_audioopen));
    MO_NOARGS(frame,0x40be86,FC_ENTRY(fc_guest_rasterinit));
    player_test(0);
    g_ecx=mo_byte(PC_SAVE_EFFECTS);
    MO_PENDING(frame,0x40be94,FC_ENTRY(fc_guest_effectslevel),g_ecx);
    g_edx=0;
    mo_drop(1);
    g_edx=mo_byte(PC_SAVE_MUSIC);
    MO_PENDING(frame,0x40bea5,FC_ENTRY(fc_guest_musicmaster),g_edx);
    g_eax=0;
    mo_drop(1);
    g_eax=mo_byte(PC_SAVE_EFFECTS+2);
    MO_CALL(frame,0x40beb5,FC_ENTRY(fc_guest_speechlevel),g_eax);
}
void fc_guest_frontend(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_load_failure();
#endif
    uint32_t frame=g_esp-12;
    MEM32(frame+8)=g_ebp;
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
    mo_menu_session(frame);
    mo_begin_presentation(frame);
    mo_wait_for_action(frame);
    mo_end_presentation(frame);
    g_eax=g_ebp;
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_ebp=MEM32(frame+8);
    g_esp=frame+16;
}

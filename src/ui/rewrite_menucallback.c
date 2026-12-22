/* PC menu callbacks. A nonzero event word suppresses the button
   action. The button address stays in the first argument; the second is
   also the parallel row pointer once an equipment choice is admitted. */
#include "core/play_session.h"
#include "gameplay/rewrite_session_layout.h"
#include "rewrite_menu_layout.h"
#include "rewrite_menucallback_frame.h"

enum {
    MC_SOUNDS=0x4875e8, MC_MODE_ROW=0x4876c0, MC_PLAYERS_ROW=0x4876d4,
    MC_PLAYERS_VALUE=0x48791e, MC_OTHER_MODE=0x4879e0,
    MC_PA_TITLE=0x488200, MC_PA_SIDEBAR=0x488214,
    MC_CW_TITLE=0x488228, MC_CW_SIDEBAR=0x48823c,
    MC_PA_MAPS=0x488250, MC_CW_MAPS=0x4882e0,
    MC_LEVEL=0x488800, MC_LEVEL_SIDE=0x488814,
    MC_MOVIE=0x48c894, MC_PEER_MASK=0x499624, MC_FONT=0x499a78,
    MC_ATLAS=0x499aa4, MC_ACTION=0x499aa8,
    MC_WINDOW=0x4a0054, MC_COMPACT=0x4a0060,
    MC_CARRY=0x511f78,
    MC_TEXTOUT=0x51446c, MC_BGCOLOR=0x514470, MC_BGMODE=0x514474,
    MC_COLOR=0x514478, MC_FONT_SELECT=0x51447c, MC_METRICS=0x514484,
    MC_BOX=0x51464c, MC_GETDC=0x5146ec, MC_RELEASEDC=0x5146f8, MC_SOUND=0x51473c
};

static inline int mc_pressed(uint32_t sp) {
    g_eax=MEM32(sp+8);
    player_test(g_eax);
    return !g_eax;
}
static inline void mc_close_packet(uint32_t sp) {
    player_add(sp-32,32);
    g_esp=sp+4;
}

static void mc_restore(uint32_t sp);

void fc_guest_menunew(void) {
    const uint32_t sp=g_esp;
    if (mc_pressed(sp)) {
        g_eax=mc_word(MC_WINDOW);
        MC_SLOT(sp,0x4099fa,MC_BOX,g_eax,0x488bd0,0x488bfc,4);
        player_sub(g_eax,6);
        if (g_eax==6) {
            MC_CALL(sp,0x409a07,FC_ENTRY(fc_guest_settingsinit),0);
            mc_restore(sp);
            return;
        }
    }
    g_esp=sp+4;
}
void fc_guest_menuload(void) {
    const uint32_t sp=g_esp;
    if (mc_pressed(sp)) {
        MC_CALL(sp,0x409b1d,FC_ENTRY(fc_guest_dialogload),PC_PROGRESS);
        mc_test_al();
        if ((uint8_t)g_eax) {
            mc_restore(sp);
            return;
        }
    }
    g_esp=sp+4;
}
void fc_guest_menusave(void) {
    const uint32_t sp=g_esp;
    if (mc_pressed(sp)) {
        g_eax=mc_low(g_eax,mc_byte(PC_PLAYER_COUNT));
        mc_store_byte(PC_SAVE_PLAYERS,g_eax);
        MC_CALL(sp,0x409b44,FC_ENTRY(fc_guest_gearcommit),0);
        MC_CALL(sp,0x409b4e,FC_ENTRY(fc_guest_gearcommit),1);
        MC_CALL(sp,0x409b5b,FC_ENTRY(fc_guest_dialogsave),PC_PROGRESS);
    }
    g_esp=sp+4;
}

static void mc_connect(void (*dialog)(void),uint32_t site) {
    const uint32_t sp=g_esp;
    if (mc_pressed(sp)) {
        MC_NOARGS(sp,site,dialog);
        mc_test_al();
        if ((uint8_t)g_eax) {
            g_eax=mc_word(PC_SESSION);
            mc_store_byte(PC_SAVE_MODE,0);
            mc_put(g_eax+PC_SESSION_MODE,FC_SESSION_ASSAULT);
            MC_CALL(sp,site+30,FC_ENTRY(fc_guest_applymode),0);
        }
    }
    g_esp=sp+4;
}
void fc_guest_menuhost(void) { mc_connect(FC_ENTRY(fc_guest_dialoghost),0x409b78); }
void fc_guest_menujoin(void) { mc_connect(FC_ENTRY(fc_guest_dialogjoin),0x409ba8); }

void fc_guest_menusettings(void) {
    const uint32_t sp=g_esp;
    if (mc_pressed(sp)) {
        MC_NOARGS(sp,0x409bd8,FC_ENTRY(fc_guest_dialogprefs));
        g_eax=mc_word(PC_PHASE);
        mc_put(MC_ACTION,g_eax);
    }
    g_esp=sp+4;
}
void fc_guest_menuhelp(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_help(MEM32(g_esp+8));
#endif
    const uint32_t sp=g_esp;
    if (mc_pressed(sp)) {
        g_eax=mc_byte(PC_SAVE_MODE);
        mc_put(MC_MOVIE,UINT32_MAX);
        unsigned crime=g_eax==1;
        uint32_t compact=mc_byte(MC_COMPACT);
        player_add(compact?0xfffffffcu:0,64);
        uint32_t y=mc_media_top(compact);
        if (crime) g_eax=y;
        else g_ecx=y;
        MC_CALL(sp,crime?0x409c2d:0x409c4e,FC_ENTRY(fc_guest_requestmovie),
                crime?0x488c08:0x488bb8,0,y,30,512,288);
    }
    g_esp=sp+4;
}
void fc_guest_menuquit(void) {
    const uint32_t sp=g_esp;
    if (mc_pressed(sp)) {
        g_eax=mc_word(MC_WINDOW);
        MC_SLOT(sp,0x409c7a,MC_BOX,g_eax,0x488c14,0x488c30,4);
        player_sub(g_eax,6);
        if (g_eax==6) mc_put(MC_ACTION,5);
    }
    g_esp=sp+4;
}
void fc_guest_menuplayers(void) {
    const uint32_t sp=g_esp;
    if (mc_pressed(sp)) {
        g_eax=mc_word(PC_PAGE_LAYOUT);
        MC_CALL(sp,0x409ca3,FC_ENTRY(fc_guest_choicenext),g_eax,MC_PLAYERS_ROW);
        MC_CALL(sp,0x409cb0,FC_ENTRY(fc_guest_choicevalue),MC_PLAYERS_ROW);
        g_ecx=mc_i16(MC_PLAYERS_VALUE);
        g_edx=mc_word(PC_SESSION);
        player_flags(FK_INC,g_eax,1,g_flag_cf);
        mc_put(PC_PLAYER_COUNT,++g_eax);
        mc_put(g_edx+PC_SESSION_PLAYERS,g_ecx);
        MC_CALL(sp,0x409cd0,FC_ENTRY(fc_guest_menulayout),1);
        MC_CALL(sp,0x409cda,FC_ENTRY(fc_guest_menuchime),7);
    }
    g_esp=sp+4;
}

void fc_guest_menuchime(void) {
    const uint32_t sp=g_esp;
    g_ecx=MEM32(sp+4);
    player_test(0);
    g_eax=mc_u16(MC_SOUNDS+4*g_ecx);
    MC_SLOT(sp,0x409d06,MC_SOUND,g_eax,0,0x40005);
    g_esp=sp+4;
}
void fc_guest_choicevalue(void) {
    g_eax=mc_i16(MEM32(g_esp+4)+PC_MENU_ROW_CHOICE);
    g_esp+=4;
}
/* The intermediate value is observable even when wrapping. If the row
   is suppressed (bit 2), leave both the row and its parent clean. */
static void mc_step_choice(unsigned forward) {
    const uint32_t sp=g_esp;
    g_ecx=MEM32(sp+8);
    uint32_t old=mc_u16(g_ecx+PC_MENU_ROW_CHOICE);
    mc_store_half(g_ecx+PC_MENU_ROW_CHOICE,forward?old+1:old-1);
    uint32_t current=mc_u16(g_ecx+PC_MENU_ROW_CHOICE);
    uint32_t bound=forward?mc_u16(g_ecx+PC_MENU_CHOICE_COUNT):0;
    if (mc_needs_wrap(current,bound,forward)) {
        if (!forward) bound=mc_u16(g_ecx+PC_MENU_CHOICE_COUNT);
        mc_store_half(g_ecx+PC_MENU_ROW_CHOICE,mc_wrap(bound,forward));
    }
    g_eax=mc_word(g_ecx+16);
    mc_test_byte(g_eax,4);
    if (!(g_eax&4)) {
        g_eax|=1;
        mc_put(g_ecx+16,g_eax);
        g_eax=MEM32(sp+4);
        uint32_t dirty=mc_word(g_eax+16)|1;
        mc_put(g_eax+16,dirty);
        player_test(dirty);
    }
    g_esp=sp+4;
}
void fc_guest_choicenext(void) { mc_step_choice(1); }
void fc_guest_choiceprev(void) { mc_step_choice(0); }

void fc_guest_menumode(void) {
    const uint32_t sp=g_esp,frame=sp-32;
    if (mc_pressed(sp)) {
        g_esp=frame;
#if defined(FC_DESKTOP_PLAYER)
        /* Same point as the preview guard. A true result has already
           established a custom selection and needs just the normal click. */
        if (fc_custom_cycle()) {
            player_test(0);
            goto chime;
        }
#endif
        g_edx=mc_low(g_edx,mc_byte(PC_SAVE_MODE));
        mc_test_byte(g_edx,g_edx);
        g_eax=!(uint8_t)g_edx;
        MC_CALL(frame,0x409d69,FC_ENTRY(fc_guest_applymode),g_eax);
        MC_NOARGS(frame,0x409d71,FC_ENTRY(fc_guest_sessionready));
        mc_test_al();
        if ((uint8_t)g_eax) {
            g_ecx=mc_i8(PC_SAVE_MODE);
            g_edx=frame;
            MEM32(frame)=23;
            MEM32(frame+4)=g_ecx;
            MC_CALL(frame,0x409d98,FC_ENTRY(fc_guest_postnotice),1,1,frame,8);
        }
#if defined(FC_DESKTOP_PLAYER)
chime:
#endif
        MC_CALL(frame,0x409da2,FC_ENTRY(fc_guest_menuchime),6);
    }
    mc_close_packet(sp);
}
void fc_guest_menumovie(void) {
    const uint32_t sp=g_esp;
    if (mc_pressed(sp)) {
        unsigned crime=mc_byte(PC_SAVE_MODE)!=0;
        uint32_t compact=mc_byte(MC_COMPACT);
        mc_put(MC_MOVIE,UINT32_MAX);
        player_add(compact?0xfffffffcu:0,64);
        uint32_t y=mc_media_top(compact);
        g_eax=mc_i8(PC_SAVE_PA+crime);
        g_ecx=3*g_eax;
        g_edx=mc_word(mc_map_column(crime,g_eax)+8);
        MC_CALL(sp,crime?0x409e21:0x409dfa,FC_ENTRY(fc_guest_requestmovie),g_edx,0,y,30,512,288);
    }
    g_esp=sp+4;
}
void fc_guest_menuleave(void) {
    const uint32_t sp=g_esp;
    if (mc_pressed(sp)) MC_CALL(sp,0x409e3a,FC_ENTRY(fc_guest_leavesession),1);
    g_esp=sp+4;
}
void fc_guest_menupeer(void) {
    MC_NOARGS(g_esp,0x409e50,FC_ENTRY(fc_guest_sessionhost));
    mc_test_al();
    g_eax=(uint8_t)g_eax?0x51201f:0x512000;
    g_esp+=4;
}

/* Each formatter returns a count, but the menu measures the terminated
   output itself. Preserve both the live scan cursor and the word count. */
static void mc_caption_length(uint32_t output) {
    g_eax=0;
    g_edi=output;
    while (mc_byte(g_edi++)) { }
    uint32_t extent=g_edi-output;
    player_flags(FK_DEC,extent,1,0);
    g_ecx=extent-1;
}
void fc_guest_menunames(void) {
    const uint32_t sp=g_esp,frame=sp-328,metrics=sp-312,output=sp-256;
    g_eax=mc_word(MC_WINDOW);
    player_sub(sp,312);
    MEM32(frame+12)=g_ebx;
    MEM32(frame+8)=g_ebp;
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
    MC_SLOT(frame,0x409e80,MC_GETDC,g_eax);
    g_ecx=mc_word(MC_FONT);
    g_ebx=mc_word(MC_FONT_SELECT);
    g_esi=g_eax;
    MC_CACHED(frame,0x409e96,g_ebx,g_esi,g_ecx);
    g_edx=metrics;
    g_ebp=g_eax;
    MC_SLOT(frame,0x409ea0,MC_METRICS,g_esi,metrics);
    MC_SLOT(frame,0x409ea9,MC_BGMODE,g_esi,1);
    MC_SLOT(frame,0x409eb2,MC_BGCOLOR,g_esi,0);
    MC_SLOT(frame,0x409ebe,MC_COLOR,g_esi,0xf87f7f);
    g_eax=output;
    MC_CALL(frame,0x409ece,FC_ENTRY(fc_guest_bufferformat),output,0x488c40);
    mc_caption_length(output);
    uint32_t length=g_ecx;
    g_ecx=output;
    MC_SLOT(frame,0x409eef,MC_TEXTOUT,g_esi,72,64,output,length);
    MC_SLOT(frame,0x409efb,MC_COLOR,g_esi,0xc4c4c4);
    MC_NOARGS(frame,0x409f01,FC_ENTRY(fc_guest_menupeer));
    g_edx=output;
    MC_CALL(frame,0x409f11,FC_ENTRY(fc_guest_bufferformat),output,0x4866f4,g_eax);
    mc_caption_length(output);
    length=g_ecx;
    g_eax=output;
    g_ecx=MEM32(metrics);
    player_add(g_ecx,64);
    g_ecx+=64;
    MC_SLOT(frame,0x409f38,MC_TEXTOUT,g_esi,72,g_ecx,output,length);
    MC_CACHED(frame,0x409f40,g_ebx,g_esi,g_ebp);
    g_edx=mc_word(MC_WINDOW);
    MC_SLOT(frame,0x409f4a,MC_RELEASEDC,g_edx,g_esi);
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_ebp=MEM32(frame+8);
    g_ebx=MEM32(frame+12);
    player_add(sp-312,312);
    g_esp=sp+4;
}

void fc_guest_menustart(void) {
    const uint32_t sp=g_esp;
    if (mc_pressed(sp)) {
        MC_NOARGS(sp,0x409f68,FC_ENTRY(fc_guest_hassession));
        mc_test_al();
        if ((uint8_t)g_eax) {
            MC_NOARGS(sp,0x409f71,FC_ENTRY(fc_guest_sessionbit));
            MC_CALL(sp,0x409f77,FC_ENTRY(fc_guest_markready),g_eax);
            mc_compare_byte(g_eax,1);
            if ((uint8_t)g_eax==1) {
                MC_CALL(sp,0x409f85,FC_ENTRY(fc_guest_locksession),0);
                mc_put(MC_ACTION,4);
            }
            MC_NOARGS(sp,0x409f97,FC_ENTRY(fc_guest_sendready));
            MC_NOARGS(sp,0x409f9c,FC_ENTRY(fc_guest_refreshmenu));
            g_eax=mc_low(g_eax,mc_byte(MC_PEER_MASK));
            MC_CALL(sp,0x409fa9,FC_ENTRY(fc_guest_rowmask),g_eax,1);
            MC_NOARGS(sp,0x409fb1,FC_ENTRY(fc_guest_redrawmenu));
            MC_CALL(sp,0x409fb8,FC_ENTRY(fc_guest_menuchime),1);
        } else {
            mc_put(MC_ACTION,4);
            MC_CALL(sp,0x409fcd,FC_ENTRY(fc_guest_menuchime),1);
        }
    }
    g_esp=sp+4;
}

/* The loadout arrows change only this player's difficulty. Commit the
   row before sending the new value to a peer. Both directions chime. */
static void mc_cycle_difficulty(unsigned player) {
    const uint32_t sp=g_esp,frame=sp-32;
    if (mc_pressed(sp)) {
        const uint32_t row=player?PC_MENU_DIFFICULTY_P2:PC_MENU_DIFFICULTY_P1;
        const uint32_t site_offset=128*player;
        g_eax=MEM32(sp+4);
        uint32_t control=mc_word(g_eax);
        player_sub(control,6);
        if (control==6) {
            g_ecx=mc_word(PC_PAGE_LAYOUT);
            MC_CALL(frame,0x40a4e0+site_offset,FC_ENTRY(fc_guest_choiceprev),g_ecx,row);
        } else {
            g_edx=mc_word(PC_PAGE_LAYOUT);
            MC_CALL(frame,0x40a4eeu+site_offset,FC_ENTRY(fc_guest_choicenext),g_edx,row);
        }
        MC_CALL(frame,0x40a4f8+site_offset,FC_ENTRY(fc_guest_optionsread),player);
        MC_NOARGS(frame,0x40a500+site_offset,FC_ENTRY(fc_guest_sessionready));
        mc_test_al();
        if ((uint8_t)g_eax) {
            g_eax=mc_word(PC_SESSION);
            g_edx=frame;
            MEM32(frame)=11+player;
            g_ecx=mc_word(g_eax+(player?PC_SESSION_OPTION_TWO:PC_SESSION_OPTION_ONE));
            MEM32(frame+4)=g_ecx;
            MC_CALL(frame,player?0x40a5ab:0x40a528,FC_ENTRY(fc_guest_postnotice),1,1,frame,8);
        }
        MC_CALL(frame,player?0x40a5b5:0x40a532,FC_ENTRY(fc_guest_menuchime),4);
    }
    mc_close_packet(sp);
}
void fc_guest_cycle_p1_difficulty(void) { mc_cycle_difficulty(0); }
void fc_guest_cycle_p2_difficulty(void) { mc_cycle_difficulty(1); }

static void mc_caption(unsigned right) {
    const uint32_t sp=g_esp;
    g_eax=mc_low(g_eax,mc_byte(PC_SAVE_MODE));
    mc_test_al();
    unsigned crime=(uint8_t)g_eax!=0;
    uint32_t archive=mc_word(MC_ATLAS);
    if (crime) g_ecx=archive;
    else g_eax=archive;
    MC_CALL(sp,right?0x40a642:0x40a5f2,FC_ENTRY(fc_guest_imageat),archive,mc_button_graphic(right,crime));
    MC_CALL(sp,right?0x40a65b:0x40a608,FC_ENTRY(fc_guest_blitimage),g_eax,0,right?332:6,346,0,0);
    g_esp=sp+4;
}
void fc_guest_leftcaption(void) { mc_caption(0); }
void fc_guest_rightcaption(void) { mc_caption(1); }

void fc_guest_mapindex(void) {
    const uint32_t sp=g_esp;
    g_edx=MEM32(sp+8);
    g_eax=0;
    MEM32(sp-4)=g_esi;
    player_test(g_edx);
    if ((int32_t)g_edx>0) {
        g_ecx=MEM32(sp+4);
        g_esi=MEM32(sp+12);
        while (g_eax<g_edx) {
            uint32_t key=mc_word(g_ecx);
            player_sub(key,g_esi);
            if (key==g_esi) break;
            ++g_eax;
            g_ecx+=24;
            player_sub(g_eax,g_edx);
        }
    }
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_menubrief(void) {
    const uint32_t sp=g_esp,frame=sp-4;
    if (mc_pressed(sp)) {
        MEM32(frame)=g_esi;
        MC_NOARGS(frame,0x40abd9,FC_ENTRY(fc_guest_selectedmission));
        g_esi=g_eax;
        MC_CALL(frame,0x40abe2,FC_ENTRY(fc_guest_displayfill),0);
        mc_put(MC_MOVIE,0);
        g_eax=mc_word(g_esi+12);
        MC_CALL(frame,0x40ac08,FC_ENTRY(fc_guest_requestmovie),g_eax,0,0,41,640,398);
        g_esi=MEM32(frame);
    }
    g_esp=sp+4;
}

/* The earned ordinal bounds the next level. Selection and presentation
   rows advance together. Rejected presses publish nothing. */
void fc_guest_menulevel(void) {
    const uint32_t sp=g_esp;
    if (!mc_pressed(sp)) goto finish;
    g_eax=MEM32(sp+4);
    uint32_t action=mc_word(g_eax);
    player_sub(action,0);
    if (!action) {
        MC_CALL(sp,0x40ac3a,FC_ENTRY(fc_guest_choicevalue),MC_LEVEL);
        g_ecx=mc_i8(PC_SAVE_PA);
        g_edx=mc_i8(PC_SAVE_RANK+g_ecx);
        player_sub(g_eax,g_edx);
        if ((int32_t)g_eax>=(int32_t)g_edx) goto finish;
        g_eax=mc_word(PC_PAGE_LAYOUT);
        MC_CALL(sp,0x40ac63,FC_ENTRY(fc_guest_choicenext),g_eax,MC_LEVEL);
        g_ecx=mc_word(PC_PAGE_LAYOUT);
        MC_CALL(sp,0x40ac77,FC_ENTRY(fc_guest_choicenext),g_ecx,MC_LEVEL_SIDE);
    } else {
        MC_CALL(sp,0x40ac7e,FC_ENTRY(fc_guest_choicevalue),MC_LEVEL);
        player_test(g_eax);
        if (!g_eax) goto finish;
        g_edx=mc_word(PC_PAGE_LAYOUT);
        MC_CALL(sp,0x40ac96,FC_ENTRY(fc_guest_choiceprev),g_edx,MC_LEVEL);
        g_eax=mc_word(PC_PAGE_LAYOUT);
        MC_CALL(sp,0x40aca9,FC_ENTRY(fc_guest_choiceprev),g_eax,MC_LEVEL_SIDE);
    }
    MC_CALL(sp,0x40acb6,FC_ENTRY(fc_guest_choicevalue),MC_LEVEL);
    g_ecx=mc_i8(PC_SAVE_PA);
    mc_store_byte(PC_SAVE_SELECTED+g_ecx,g_eax);
    g_ecx=mc_word(PC_SESSION);
    g_edx=mc_i8(PC_SAVE_PA);
    g_eax=mc_i8(PC_SAVE_SELECTED+g_edx);
    mc_put(g_ecx+PC_SESSION_LEVEL,g_eax);
    MC_CALL(sp,0x40ace4,FC_ENTRY(fc_guest_menuchime),2);
finish:
    g_esp=sp+4;
}

static void mc_map_level(uint32_t frame) {
    g_eax=mc_i8(PC_SAVE_PA);
    g_ecx=mc_word(PC_PAGE_LAYOUT);
    g_esi=mc_half(g_esi,mc_i8(PC_SAVE_SELECTED+g_eax));
    MC_CALL(frame,0x40a882,FC_ENTRY(fc_guest_rowselect),g_ecx,MC_LEVEL,g_esi);
    g_edx=mc_word(PC_PAGE_LAYOUT);
    MC_CALL(frame,0x40a897,FC_ENTRY(fc_guest_rowselect),g_edx,MC_LEVEL_SIDE,g_esi);
    g_eax=mc_word(PC_PAGE_LAYOUT);
    MC_CALL(frame,0x40a8aa,FC_ENTRY(fc_guest_rowdraw),g_eax,MC_LEVEL_SIDE);
    g_edx=mc_word(PC_SESSION);
    g_ecx=(uint32_t)(int16_t)g_esi;
    mc_put(g_edx+PC_SESSION_LEVEL,g_ecx);
}
static void mc_assault_map(uint32_t frame,uint32_t action) {
    g_eax=action;
    g_ecx=mc_word(action);
    MC_CALL(frame,0x40a818,FC_ENTRY(fc_guest_mapindex),MC_PA_MAPS,6,g_ecx);
    mc_store_byte(PC_SAVE_PA,g_eax);
    g_ecx=mc_word(PC_PAGE_LAYOUT);
    g_eax=(uint32_t)(int8_t)g_eax;
    g_edx=3*g_eax;
    g_eax=mc_half(g_eax,mc_u16(mc_map_column(0,g_eax)+20));
    MC_CALL(frame,0x40a840,FC_ENTRY(fc_guest_rowselect),g_ecx,MC_PA_TITLE,g_eax);
    g_edx=mc_word(PC_PAGE_LAYOUT);
    MC_CALL(frame,0x40a854,FC_ENTRY(fc_guest_rowdraw),g_edx,MC_PA_TITLE);
    g_eax=mc_word(PC_PLAYER_COUNT);
    player_sub(g_eax,1);
    if (g_eax==1) mc_map_level(frame);
    MC_NOARGS(frame,0x40a8be,FC_ENTRY(fc_guest_menuvisibility));
    g_eax=mc_word(PC_PAGE_LAYOUT);
    MC_CALL(frame,0x40a8ce,FC_ENTRY(fc_guest_rowdraw),g_eax,MC_PA_SIDEBAR);
}
static void mc_crime_map(uint32_t frame,uint32_t action) {
    g_ecx=action;
    g_edx=mc_word(action);
    MC_CALL(frame,0x40a915,FC_ENTRY(fc_guest_mapindex),MC_CW_MAPS,8,g_edx);
    mc_store_byte(PC_SAVE_CW,g_eax);
    g_edx=mc_word(PC_PAGE_LAYOUT);
    uint32_t index=(uint32_t)(int8_t)g_eax;
    g_eax=3*index;
    g_ecx=mc_half(g_ecx,mc_u16(mc_map_column(1,index)+20));
    MC_CALL(frame,0x40a93d,FC_ENTRY(fc_guest_rowselect),g_edx,MC_CW_TITLE,g_ecx);
    g_eax=mc_word(PC_PAGE_LAYOUT);
    MC_CALL(frame,0x40a950,FC_ENTRY(fc_guest_rowdraw),g_eax,MC_CW_TITLE);
    MC_NOARGS(frame,0x40a958,FC_ENTRY(fc_guest_menuvisibility));
    g_ecx=mc_word(PC_PAGE_LAYOUT);
    MC_CALL(frame,0x40a969,FC_ENTRY(fc_guest_rowdraw),g_ecx,MC_CW_SIDEBAR);
}
void fc_guest_menumap(void) {
    const uint32_t sp=g_esp,frame=sp-4;
    MEM32(frame)=g_esi;
    if (mc_pressed(sp)) {
        g_eax=mc_byte(PC_SAVE_MODE);
        mc_test_al();
        unsigned crime=g_eax!=0;
        if (crime) mc_crime_map(frame,MEM32(sp+4));
        else mc_assault_map(frame,MEM32(sp+4));
        g_ecx=mc_word(PC_PAGE_LAYOUT);
        g_eax=mc_word(g_ecx+12);
        g_edx=mc_word(g_eax+12);
        unsigned panel=crime?352:264;
        player_add(g_edx,panel);
        g_edx+=panel;
        MC_CALL(frame,crime?0x40a986:0x40a8eb,FC_ENTRY(fc_guest_buttondraw),g_ecx,g_eax,g_edx);
        g_eax=mc_i8(PC_SAVE_PA+crime);
        MC_CALL(frame,crime?0x40a998:0x40a8fd,FC_ENTRY(fc_guest_sendsetup),crime,g_eax);
    }
    g_esi=MEM32(frame);
    g_esp=sp+4;
}

void fc_guest_menulayout(void) {
    const uint32_t sp=g_esp,frame=sp-4;
    MEM32(frame)=g_ebx;
    MC_NOARGS(frame,0x40acf1,FC_ENTRY(fc_guest_sessionready));
    g_ebx=MEM32(sp+4);
    mc_test_al();
    if ((uint8_t)g_eax) {
        g_eax=mc_low(g_eax,mc_byte(PC_SAVE_MODE));
        mc_test_al();
        mc_put(PC_PAGE_LAYOUT,(uint8_t)g_eax?PC_MENU_CW_NETWORK:PC_MENU_PA_NETWORK);
    } else {
        MC_CALL(frame,0x40ad22,FC_ENTRY(fc_guest_rowmask),0,g_ebx);
        unsigned crime=mc_byte(PC_SAVE_MODE);
        mc_test_byte(crime,crime);
        g_eax=mc_word(PC_PLAYER_COUNT);
        if (!crime) {
            mc_put(PC_PAGE_LAYOUT,g_eax==1?PC_MENU_PA_SOLO:PC_MENU_PA_TWO);
        } else {
            /* The solo campaign page is written even in a two-player setup. */
            mc_put(PC_PAGE_LAYOUT,PC_MENU_CW_SOLO);
            if (g_eax!=1) mc_put(PC_PAGE_LAYOUT,PC_MENU_CW_TWO);
        }
    }
    mc_test_byte(g_ebx,g_ebx);
    if ((uint8_t)g_ebx) MC_NOARGS(frame,0x40ad72,FC_ENTRY(fc_guest_redrawmenu));
    g_ebx=MEM32(frame);
    g_esp=sp+4;
}

/* Changing modes resets the equipped weapon IDs for both players.
   Reapplying the same mode still republishes the page and its map row. */
static void mc_reset_weapons(uint32_t frame) {
    g_edx=mc_word(PC_SESSION);
    g_ecx=16;
    mc_put(g_edx+pc_session_weapon_offset(0,0),0);
    g_eax=mc_word(PC_SESSION);
    mc_put(g_eax+pc_session_weapon_offset(0,1),g_ecx);
    g_edx=mc_word(PC_SESSION);
    g_eax=32;
    mc_put(g_edx+pc_session_weapon_offset(0,2),g_eax);
    g_edx=mc_word(PC_SESSION);
    mc_put(g_edx+pc_session_weapon_offset(1,0),0);
    g_edx=mc_word(PC_SESSION);
    mc_put(g_edx+pc_session_weapon_offset(1,1),g_ecx);
    g_ecx=mc_word(PC_SESSION);
    mc_put(g_ecx+pc_session_weapon_offset(1,2),g_eax);
    MC_CALL(frame,0x40c2a8,FC_ENTRY(fc_guest_loadoutsync),0);
    MC_CALL(frame,0x40c2b2,FC_ENTRY(fc_guest_loadoutsync),1);
}
void fc_guest_applymode(void) {
    const uint32_t sp=g_esp,frame=sp-4;
    g_ecx=mc_i8(PC_SAVE_MODE);
    g_eax=MEM32(sp+4);
    MEM32(frame)=g_ebx;
    g_ebx=g_ecx!=g_eax;
    mc_store_byte(PC_SAVE_MODE,g_eax);
    player_test(g_eax);
    unsigned assault=!g_eax;
    g_eax=mc_word(PC_SESSION);
    mc_put(g_eax+PC_SESSION_MODE,assault);
    g_edx=mc_word(PC_PAGE_LAYOUT);
    g_ecx=mc_half(g_ecx,mc_i8(PC_SAVE_MODE));
    MC_CALL(frame,0x40c1ec,FC_ENTRY(fc_guest_rowselect),g_edx,MC_MODE_ROW,g_ecx);
    g_eax=mc_half(g_eax,mc_i8(PC_SAVE_MODE));
    g_ecx=mc_word(PC_PAGE_LAYOUT);
    MC_CALL(frame,0x40c209,FC_ENTRY(fc_guest_rowselect),g_ecx,MC_OTHER_MODE,g_eax);
    unsigned mode=mc_byte(PC_SAVE_MODE);
    mc_test_byte(mode,mode);
    unsigned crime=mode!=0;
    g_eax=mc_i8(PC_SAVE_PA+crime);
    g_edx=3*g_eax;
    g_eax=mc_half(g_eax,mc_u16(mc_map_column(crime,g_eax)+20));
    g_ecx=mc_word(PC_PAGE_LAYOUT);
    MC_CALL(frame,0x40c253,FC_ENTRY(fc_guest_rowselect),g_ecx,crime?MC_CW_TITLE:MC_PA_TITLE,g_eax);
    mc_test_byte(g_ebx,g_ebx);
    if ((uint8_t)g_ebx) mc_reset_weapons(frame);
    MC_CALL(frame,0x40c2bc,FC_ENTRY(fc_guest_menulayout),1);
    g_ebx=MEM32(frame);
    g_esp=sp+4;
}

/* Restore is a tail destination in two button callbacks as well as a
   public entry called by the preview. Neither jump changes the frame. */
static void mc_restore(uint32_t sp) {
    g_ecx=mc_low(g_ecx,mc_byte(PC_SAVE_MODE));
    mc_test_byte(g_ecx,g_ecx);
    g_eax=!(uint8_t)g_ecx;
    g_ecx=mc_word(PC_SESSION);
    mc_put(g_ecx+PC_SESSION_MODE,g_eax);
    g_eax=mc_word(PC_PAGE_LAYOUT);
    g_edx=mc_half(g_edx,mc_i8(PC_SAVE_MODE));
    MC_CALL(sp,0x40c7da,FC_ENTRY(fc_guest_rowselect),g_eax,MC_MODE_ROW,g_edx);
    g_ecx=mc_i8(PC_SAVE_CW);
    MC_CALL(sp,0x40c7ec,FC_ENTRY(fc_guest_campaignmap),g_ecx,0);
    g_edx=mc_i8(PC_SAVE_PA);
    MC_CALL(sp,0x40c7fe,FC_ENTRY(fc_guest_assaultmap),g_edx,0);
    g_eax=mc_i8(PC_SAVE_PLAYERS);
    g_ecx=mc_word(PC_SESSION);
    mc_put(PC_PLAYER_COUNT,g_eax);
    mc_put(g_ecx+PC_SESSION_PLAYERS,g_eax);
    g_edx=mc_word(PC_PLAYER_COUNT);
    g_eax=mc_word(PC_PAGE_LAYOUT);
    player_flags(FK_DEC,g_edx,1,g_flag_cf);
    --g_edx;
    MC_CALL(sp,0x40c82e,FC_ENTRY(fc_guest_rowselect),g_eax,MC_PLAYERS_ROW,g_edx);

    /* Restore both difficulty rows. The PC reads player 1's row back
       twice here, even after writing the second player's row. */
    g_ecx=mc_half(g_ecx,mc_i8(PC_SAVE_OPTION));
    mc_store_half(PC_MENU_DIFFICULTY_P1+PC_MENU_ROW_CHOICE,g_ecx);
    MC_CALL(sp,0x40c847,FC_ENTRY(fc_guest_optionsread),0);
    g_edx=mc_half(g_edx,mc_i8(PC_SAVE_OPTION+1));
    mc_store_half(PC_MENU_DIFFICULTY_P2+PC_MENU_ROW_CHOICE,g_edx);
    MC_CALL(sp,0x40c860,FC_ENTRY(fc_guest_optionsread),0);

    g_eax=mc_i8(PC_SAVE_REWARDS);
    g_ecx=mc_word(PC_SESSION);
    mc_put(g_ecx+PC_SESSION_REWARDS,g_eax);
    g_eax=mc_word(PC_SESSION);
    g_edx=mc_i8(PC_SAVE_REWARDS+1);
    mc_put(g_eax+PC_SESSION_REWARDS+4,g_edx);
    g_edx=mc_word(PC_SESSION);
    g_ecx=mc_i8(PC_SAVE_REWARDS+2);
    mc_put(g_edx+PC_SESSION_REWARDS+8,g_ecx);
    for (unsigned player=0;player<2;player++) {
        unsigned offset=pc_session_weapon_offset(player,0);
        g_ecx=mc_word(PC_SESSION);
        g_eax=mc_i8(PC_SAVE_GUN+player);
        mc_put(g_ecx+offset,g_eax);
        g_eax=mc_word(PC_SESSION);
        g_edx=mc_i8(PC_SAVE_HEAVY+player);
        mc_put(g_eax+offset+4,g_edx);
        g_edx=mc_word(PC_SESSION);
        g_ecx=mc_i8(PC_SAVE_SPECIAL+player);
        mc_put(g_edx+offset+8,g_ecx);
    }
    MC_CALL(sp,0x40c900,FC_ENTRY(fc_guest_loadoutsync),0);
    MC_CALL(sp,0x40c90a,FC_ENTRY(fc_guest_loadoutsync),1);
    g_eax=mc_i8(PC_SAVE_PA);
    g_ecx=mc_half(g_ecx,mc_i8(PC_SAVE_SELECTED+g_eax));
    g_edx=mc_word(PC_PAGE_LAYOUT);
    MC_CALL(sp,0x40c92e,FC_ENTRY(fc_guest_rowselect),g_edx,MC_LEVEL,g_ecx);
    g_eax=mc_i8(PC_SAVE_PA);
    g_edx=mc_word(PC_PAGE_LAYOUT);
    g_ecx=mc_half(g_ecx,mc_i8(PC_SAVE_SELECTED+g_eax));
    MC_CALL(sp,0x40c952,FC_ENTRY(fc_guest_rowselect),g_edx,MC_LEVEL_SIDE,g_ecx);
    g_eax=mc_low(g_eax,mc_byte(PC_PROGRESS+40));
    mc_store_byte(MC_CARRY,g_eax);
    MC_CALL(sp,0x40c966,FC_ENTRY(fc_guest_menulayout),1);
    g_esp=sp+4;
}
void fc_guest_restoremenu(void) { mc_restore(g_esp); }

enum mc_phase {
    MC_REVERSE_GUN, MC_GUN, MC_REVERSE_HEAVY, MC_HEAVY,
    MC_REVERSE_SPECIAL, MC_SPECIAL, MC_ADVANCE, MC_MIRROR, MC_PRIMARY
};
static void mc_equipment_packet(uint32_t frame,unsigned player,uint32_t offset) {
    g_eax=mc_word(PC_SESSION);
    const uint32_t payload=frame+16;
    MEM32(payload)=13+player;
    uint32_t equipment=g_eax+pc_session_weapon_offset(player,0);
    g_ecx=mc_word(equipment);
    MEM32(payload+4)=g_ecx;
    g_edx=mc_word(equipment+4);
    g_ecx=payload;
    MEM32(payload+8)=g_edx;
    g_eax=mc_word(equipment+8);
    MEM32(payload+12)=g_eax;
    MC_CALL(frame,0x40a1e8+offset,FC_ENTRY(fc_guest_postnotice),1,1,payload,16);
}
/* Search can wrap back to the same weapon. Both outcomes mark the icon
   pending. Only a different choice commits the loadout and plays chime 5. */
static void mc_finish_gear(uint32_t frame,unsigned player,uint32_t offset) {
    g_eax=mc_low(g_eax,mc_byte(PC_MENU_WEAPON_CHANGED));
    mc_test_al();
    if ((uint8_t)g_eax) {
        MC_CALL(frame,0x40a1aa+offset,FC_ENTRY(fc_guest_gearcommit),player);
        MC_NOARGS(frame,0x40a1b2+offset,FC_ENTRY(fc_guest_sessionready));
        mc_test_al();
        if ((uint8_t)g_eax) mc_equipment_packet(frame,player,offset);
        MC_CALL(frame,0x40a1f2+offset,FC_ENTRY(fc_guest_menuchime),5);
    } else {
        MC_CALL(frame,0x40a204+offset,FC_ENTRY(fc_guest_menuchime),8);
    }
}
static void mc_mirror_choice(uint32_t frame) {
    /* At a direct continuation the comparison is already in EFLAGS. */
    g_eax=MEM32(frame+56);
    mc_store_byte(PC_MENU_WEAPON_CHANGED,mc_nonzero());
    if (!g_eax) return;
    mc_store_half(g_eax+PC_MENU_ROW_CHOICE,g_esi);
    g_esi=mc_word(g_eax+16);
    g_ecx=1;
    g_esi|=1;
    mc_put(g_eax+16,g_esi);
    g_eax=mc_word(PC_PAGE_LAYOUT);
    mc_put(g_eax+16,mc_word(g_eax+16)|1);
}
static void mc_advance_weapon(uint32_t frame,uint32_t offset) {
    g_ebp=mc_i16(g_esi+PC_MENU_ROW_CHOICE);
    unsigned forward=(uint8_t)g_ecx!=0;
    mc_test_byte(g_ecx,g_ecx);
    for (;;) {
        if (forward) {
            g_ecx=mc_word(PC_PAGE_LAYOUT);
            MC_CALL(frame,0x40a113+offset,FC_ENTRY(fc_guest_choicenext),g_ecx,g_esi);
        } else {
            g_edx=mc_word(PC_PAGE_LAYOUT);
            MC_CALL(frame,0x40a14a+offset,FC_ENTRY(fc_guest_choiceprev),g_edx,g_esi);
        }
        /* The unlock marker can forbid one ordinal independently of
           the progression mask. Retain the tests in that order. */
        if ((int8_t)g_ebx>=0) {
            uint32_t exclude=(uint32_t)(int8_t)g_ebx;
            if (forward) g_edx=mc_half(g_edx,exclude);
            else g_eax=mc_half(g_eax,exclude);
            uint32_t ordinal=mc_u16(g_esi+PC_MENU_ROW_CHOICE);
            mc_cmp_word(ordinal,exclude);
            if (ordinal==(uint16_t)exclude) continue;
        }
        if (g_edi) {
            uint32_t index=mc_i16(g_esi+PC_MENU_ROW_CHOICE);
            if (forward) g_eax=index;
            else g_ecx=index;
            uint32_t allowed=mc_byte(g_edi+index);
            mc_compare_byte(allowed,0);
            if (!allowed) continue;
        }
        break;
    }
    g_esi=mc_half(g_esi,mc_u16(g_esi+PC_MENU_ROW_CHOICE));
    uint32_t ordinal=(uint32_t)(int16_t)g_esi;
    if (forward) g_ecx=ordinal;
    else g_edx=ordinal;
    player_sub(g_ebp,ordinal);
}
static void mc_choose_category(uint32_t frame,unsigned player,enum mc_phase stage) {
    unsigned slot=(unsigned)stage/2;
    if (!(stage&1)) g_ecx=mc_low(g_ecx,0);
    g_eax=mc_low(g_eax,mc_byte(PC_SAVE_REWARDS+slot));
    g_esi=pc_menu_weapon_icon(player,slot);
    MEM32(frame+56)=g_esi+PC_MENU_CARD_OFFSET;
    if (player && slot) MEM32(frame+16)=14;
    if (!(uint8_t)g_eax) g_ebx=mc_low(g_ebx,4);
    unsigned crime=mc_byte(PC_SAVE_MODE)==1;
    if (crime) g_eax=mc_i8(PC_SAVE_UNLOCKED);
    mc_store_byte(PC_MENU_WEAPON_PENDING+pc_menu_weapon_slot(player,slot),1);
    g_edi=mc_shelf(slot,crime,g_eax);
    if (crime) g_eax*=3;
}
static void mc_weapon(unsigned player,enum mc_phase stage) {
    uint32_t frame=g_esp;
    uint32_t offset=player*0x290;
    if (stage==MC_PRIMARY) {
        frame-=48;
        int pressed=mc_pressed(g_esp);
        MEM32(frame+12)=g_ebx;
        MEM32(frame+8)=g_ebp;
        MEM32(frame+4)=g_esi;
        MEM32(frame)=g_edi;
        g_esp=frame;
        if (!pressed) goto finish;
        g_ebx=mc_low(g_ebx,255);
        g_ecx=mc_low(g_ecx,1);
        g_eax=mc_word(MEM32(frame+52));
        if (g_eax<=5) {
            stage=(enum mc_phase)(2*(g_eax%3)+(g_eax<3));
        } else {
            g_edi=MEM32(frame+56);
            g_esi=0;
            stage=MC_ADVANCE;
        }
    }
    if (stage<MC_ADVANCE) mc_choose_category(frame,player,stage);
    if (stage==MC_MIRROR) {
        mc_mirror_choice(frame);
    } else if (g_esi) {
        mc_advance_weapon(frame,offset);
        mc_mirror_choice(frame);
    }
    /* An unknown control skips the step and reuses the last change flag.
       A nonzero button event returned before reaching either chime. */
    mc_finish_gear(frame,player,offset);
finish:
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_ebp=MEM32(frame+8);
    g_ebx=MEM32(frame+12);
    mc_close_packet(frame+48);
}
void fc_guest_weaponone(void) { mc_weapon(0,MC_PRIMARY); }
void fc_guest_resume_weaponone_0(void) { mc_weapon(0,MC_REVERSE_GUN); }
void fc_guest_resume_weaponone_1(void) { mc_weapon(0,MC_GUN); }
void fc_guest_resume_weaponone_2(void) { mc_weapon(0,MC_REVERSE_HEAVY); }
void fc_guest_resume_weaponone_3(void) { mc_weapon(0,MC_HEAVY); }
void fc_guest_resume_weaponone_4(void) { mc_weapon(0,MC_REVERSE_SPECIAL); }
void fc_guest_resume_weaponone_5(void) { mc_weapon(0,MC_SPECIAL); }
void fc_guest_resume_weaponone_6(void) { mc_weapon(0,MC_ADVANCE); }
void fc_guest_resume_weaponone_7(void) { mc_weapon(0,MC_MIRROR); }
void fc_guest_weapontwo(void) { mc_weapon(1,MC_PRIMARY); }
void fc_guest_resume_weapontwo_0(void) { mc_weapon(1,MC_REVERSE_GUN); }
void fc_guest_resume_weapontwo_1(void) { mc_weapon(1,MC_GUN); }
void fc_guest_resume_weapontwo_2(void) { mc_weapon(1,MC_REVERSE_HEAVY); }
void fc_guest_resume_weapontwo_3(void) { mc_weapon(1,MC_HEAVY); }
void fc_guest_resume_weapontwo_4(void) { mc_weapon(1,MC_REVERSE_SPECIAL); }
void fc_guest_resume_weapontwo_5(void) { mc_weapon(1,MC_SPECIAL); }
void fc_guest_resume_weapontwo_6(void) { mc_weapon(1,MC_ADVANCE); }
void fc_guest_resume_weapontwo_7(void) { mc_weapon(1,MC_MIRROR); }

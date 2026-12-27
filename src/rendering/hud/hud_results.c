/* Precinct Assault stores a ready flag, the next statistic index and
   the result, followed by values in display order. Text stays live. */
#include "hud_internal.h"
#include "native_score.h"
#include "core/play_session.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/player/player_state.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "input/native_action.h"
#include "input/rewrite_input_layout.h"
#include "resources/game_pool.h"
#include "ui/local_play.h"

enum {
    STRINGS=0x4871c4,
    BOARD_BYTES=200, BOARD_CURSOR=4, BOARD_LOSS=8, BOARD_HEADER_WORDS=3,
    ROW_SPACE=25, ROW_SHORT=26, ROW_END=27, ROW_STAT=64,
    FIRST_TIME=15
};

static uint32_t captain_state(void) {
    return fc_get_u32(fc_get_u32(PC_CAPTAIN_ACTOR)+PC_ACTOR_CAPTAIN_STATE);
}

static uint32_t player_value(uint32_t player,unsigned key) {
    if (key<12) return fc_get_u16((player?player:captain_state()+40)+2*key);
    if (key<=14) {
        uint32_t side=player?fc_hud_i8(player+PC_PLAYER_INDEX):1;
        uint32_t offset=key==12?132:key==13?PC_SESSION_POINTS:124;
        return fc_get_u32(fc_get_u32(PC_SESSION)+4*side+offset);
    }
    if (key<=18) {
        if (player) return fc_get_u32(player+4*key-28);
        return key<=16?fc_get_u32(captain_state()+4*key+12):0;
    }
    if (!player) player=fc_get_u32(fc_get_u32(PC_PLAYER_ACTORS)+PC_ACTOR_PLAYER);
    return fc_get_u32(player+PC_PLAYER_FORM_TIME)+fc_get_u32(player+PC_PLAYER_FORM_TIME+4);
}

static uint32_t statistic(uint32_t player,unsigned key) {
    uint32_t cache=fc_get_u32(PC_RESULTS_CACHE);
    uint32_t cursor=fc_get_u32(cache+BOARD_CURSOR);
    uint32_t value;
    if (fc_get_u32(cache)) value=fc_get_u32(cache+4*cursor);
    else {
        value=player_value(player,key);
        fc_set_u32(cache+4*cursor,value);
    }
    fc_set_u32(cache+BOARD_CURSOR,cursor+1);
    return value;
}

static uint32_t label(unsigned key) {
    return fc_get_u32(fc_get_u32(STRINGS)+4*key);
}

static void column(uint32_t player,uint32_t script,uint32_t x,uint16_t ink) {
    uint32_t y=33;
    for (unsigned command=fc_get_u8(script);command!=ROW_END;command=fc_get_u8(++script)) {
        if (command==ROW_SHORT) { y+=5; continue; }
        if (command!=ROW_SPACE) {
            char number[16];
            const char *text;
            if (command>=ROW_STAT) {
                unsigned key=command-ROW_STAT;
                uint32_t value=statistic(player,key);
                if (key<FIRST_TIME) fc_score_number(number,(int32_t)value);
                else fc_score_clock(number,value);
                text=number;
            } else text=fc_game_pointer(label(command));
            uint32_t width=(uint32_t)((int32_t)fc_text_width(text)/4);
            fc_draw_text(text,x-width,y,ink);
        }
        y+=9;
    }
}

static void begin_board(void) {
    if (!fc_get_u32(PC_RESULTS_CACHE)) {
        uint32_t cache=fc_pool_alloc(BOARD_BYTES,3);
        fc_set_u32(PC_RESULTS_CACHE,cache);
        fc_set_u32(cache,0);
        uint32_t mission=fc_get_u32(PC_SESSION);
        uint32_t first=fc_get_u32(mission+PC_SESSION_RESULT_A);
        uint32_t second=fc_get_u32(mission+PC_SESSION_RESULT_B);
        fc_set_u32(cache+BOARD_LOSS,!fc_assault_won(first,second));
        if (fc_get_u32(PC_PLAYER_COUNT)==1) {
            uint32_t level=mission+PC_SESSION_LEVEL;
            fc_score_level(fc_game_pointer(label(2)+6),(int32_t)(fc_get_u32(level)+1));
            if (!fc_get_u32(cache+BOARD_LOSS)) fc_set_u32(level,fc_get_u32(level)+1);
        }
    }
    fc_set_u32(fc_get_u32(PC_RESULTS_CACHE)+BOARD_CURSOR,BOARD_HEADER_WORDS);
}

static void title(unsigned key,uint32_t left,uint32_t width,uint32_t y,uint16_t ink) {
    const char *text=fc_game_pointer(label(key));
    uint32_t remaining=width-fc_text_width(text);
    fc_draw_text(text,left+(uint32_t)((int32_t)remaining/4),y,ink);
}

static void titles(void) {
    fc_draw_panel(1,20,62,600,356,1);
    fc_draw_panel(0x6000,20,38,300,24,1);
    fc_draw_panel(0x18,320,38,300,24,1);
    int loss=fc_get_u8(fc_get_u32(PC_RESULTS_CACHE)+BOARD_LOSS)!=0;
    title(loss,10,300,20,8);
    title(!loss,160,300,20,8);
    if (fc_get_u32(PC_PLAYER_COUNT)==1)
        title(2,10,600,20,fc_get_u32(PC_MISSION_CLOCK)&32?8:2);
}

static void columns(uint32_t first,uint32_t second) {
    static const struct { uint32_t script; uint16_t x; uint8_t owner,ink; } layout[]={
        {0x4871c8,160,0,9},
        {0x4871e0,40,0,2}, {0x4871e0,280,0,2},
        {0x4871f0,100,0,2},{0x4871f0,220,0,2},
        {0x487200,40,1,8}, {0x487210,70,1,8}, {0x487228,100,1,8},
        {0x487200,280,2,8},{0x487210,250,2,8},{0x487228,220,2,8}
    };
    uint32_t owner[]={0,first,second};
    for (unsigned i=0;i<sizeof layout/sizeof *layout;i++)
        column(owner[layout[i].owner],layout[i].script,layout[i].x,layout[i].ink);
}

static void prompt(void) {
    fc_draw_panel(0x300,20,418,600,24,1);
    unsigned key=24;
    if ((int32_t)fc_get_u32(FC_LOCAL_ROLE)<0) {
        int won=!fc_get_u32(fc_get_u32(PC_RESULTS_CACHE)+BOARD_LOSS);
        key=won && fc_get_u32(PC_PLAYER_COUNT)==1?23:22;
    }
    title(key,10,600,210,8);
}

/* Camera confirms the results. Map requests another round. */
static unsigned board_exit(uint32_t first,uint32_t second) {
    if (!fc_player_pressed(first,PC_PLAYER_CAMERA_LATCH) &&
        (!second || !fc_player_pressed(second,PC_PLAYER_CAMERA_LATCH)) &&
        !fc_player_pressed(first,PC_PLAYER_MAP_LATCH) &&
        (!second || !fc_player_pressed(second,PC_PLAYER_MAP_LATCH)))
        return FC_PHASE_BOARD;
    uint32_t side=fc_get_u32(FC_LOCAL_ROLE);
    if ((int32_t)side>=0) {
        uint32_t owner=side&15?second:first;
        return owner && fc_player_pressed(owner,PC_PLAYER_CAMERA_LATCH)?FC_PHASE_LEAVE:FC_PHASE_BOARD;
    }
    if (fc_player_pressed(first,PC_PLAYER_MAP_LATCH) ||
        (second && fc_player_pressed(second,PC_PLAYER_MAP_LATCH)))
        return FC_PHASE_RELOAD;
    return FC_PHASE_LEAVE;
}

void fc_results_board(void) {
    fc_session_pa_result();
    begin_board();
    uint32_t first=fc_get_u32(fc_get_u32(PC_PLAYER_ACTORS)+PC_ACTOR_PLAYER);
    uint32_t second=fc_get_u32(PC_CAPTAIN_ACTOR)?0:fc_get_u32(fc_get_u32(PC_PLAYER_ACTORS+4)+PC_ACTOR_PLAYER);
    fc_player_set_actions(first,fc_actor_actions(fc_get_u32(pc_input_word(0))));
    if (second) fc_player_set_actions(second,fc_actor_actions(fc_get_u32(pc_input_word(1))));
    titles();
    columns(first,second);
    prompt();
    unsigned phase=board_exit(first,second);
    if (phase==FC_PHASE_RELOAD) fc_set_u32(PC_PHASE,phase);
    uint32_t cache=fc_get_u32(PC_RESULTS_CACHE);
    if (phase==FC_PHASE_LEAVE) fc_set_u32(PC_PHASE,phase);
    fc_set_u32(cache,1);
}

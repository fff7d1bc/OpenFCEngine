/* HUD composition follows the camera. Announce every left, right and
   divider run so expanded scenes preserve the original screen anchors. */
#include "gameplay/physics/rewrite_motion_layout.h"
#include "hud_internal.h"
#include "native_score.h"
#include "native_meter.h"
#include "rendering/view/rewrite_view_layout.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/weapons/rewrite_weapon_layout.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/combat/native_health.h"
#include "ui/local_play.h"

enum {
    DRAW_ROTATION=0x499b24, NOTICES=0x48b7fc, NOTICE_INDEX=164, NOTICE_TIME=174,
    SESSION_PAIR_ONE=108, SESSION_PAIR_TWO=PC_SESSION_CPU_GROUND,
    SESSION_TOTAL_ONE=132, SESSION_TOTAL_TWO=136,
    CAPTAIN_DISPLAY=164
};

static int second_view(void) {
    return fc_get_u8(PC_SPLIT) && fc_get_u32(DRAW_ROTATION)==1;
}

static uint8_t slot(uint32_t actor) {
    return fc_get_u8(fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_INDEX);
}

static uint8_t override(uint32_t player) {
    return fc_get_u8(PC_PLAYER_OVERRIDE+fc_hud_i8(player+PC_PLAYER_INDEX));
}

static int peer_enabled(uint32_t actor,uint32_t session) {
    switch (fc_score_option(slot(actor))) {
    case FC_SCORE_OPTION_ONE:return fc_score_enabled((int32_t)fc_get_u32(session+PC_SESSION_OPTION_ONE));
    case FC_SCORE_OPTION_TWO:return fc_score_enabled((int32_t)fc_get_u32(session+PC_SESSION_OPTION_TWO));
    default:return 0;
    }
}

static int opposing_badge(uint32_t actor) {
    if (fc_get_u32(PC_CAPTAIN_ACTOR)) return 1;
    uint32_t session=fc_get_u32(PC_SESSION);
    return fc_get_u32(session+PC_SESSION_MODE)==1 && !fc_get_u8(PC_SPLIT) &&
           (int32_t)fc_get_u32(FC_LOCAL_ROLE)>=0 && peer_enabled(actor,session);
}

static void counters(uint32_t actor) {
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    for (unsigned i=0;i<3;i++) {
        uint32_t x=41*(i+1);
        int boost=0;
        if (!override(player)) {
            int16_t count=fc_get_u16(pc_ammo(player,i,FC_AMMO_BOOST));
            boost=fc_ready_bank(count)==FC_AMMO_BOOST;
            if (boost) fc_draw_number(count,x,218,fc_get_u32(PC_MISSION_CLOCK)&64?9:12);
        }
        fc_meter_icon(i,fc_boost_icon(override(player),boost),x-17,236);
        enum FcAmmoBank bank=fc_counter_bank(override(player));
        fc_draw_number(fc_hud_i16(pc_ammo(player,i,bank)),x,228,8);
    }
    fc_meter_icon(UINT32_MAX,override(player),2,236);
    if (opposing_badge(actor)) {
        fc_wide_hud_next(1);
        fc_meter_icon(UINT32_MAX,0,304,236);
        fc_wide_hud_next(-1);
    }
}

static uint32_t health_product(uint32_t player) {
    uint32_t meter=pc_player_meter(player,0);
    return fc_get_u32(meter+PC_METER_SCALE)*fc_get_u32(meter+PC_METER_CURRENT);
}

static void health(uint32_t actor) {
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    int warning=fc_get_u8(pc_player_meter(player,0)+PC_METER_BAND)<FC_METER_HIGH;
    int32_t extent=fc_meter_fill(health_product(player),1).extent;
    if ((int16_t)fc_get_u16(player+PC_PLAYER_PROTECTION)>0 && (fc_get_u8(PC_MISSION_CLOCK)&128)) {
        fc_meter_bar(2,218,extent,0,64,127,warning);
    } else {
        int32_t current=(int16_t)fc_get_u16(actor+PC_ACTOR_HEALTH);
        int32_t maximum=(int16_t)fc_get_u16(actor+PC_ACTOR_MAX_HEALTH);
        FcMeterColour colour=fc_meter_colour(current,maximum,1);
        fc_meter_bar(5,218,extent,colour.red,colour.green,colour.blue,warning);
    }
}

static void notice(uint32_t actor) {
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    if ((int16_t)fc_get_u16(player+NOTICE_TIME)<=0) return;
    uint32_t index=fc_get_u8(player+NOTICE_INDEX);
    const char *text=fc_game_pointer(fc_get_u32(fc_get_u32(NOTICES)+4*index));
    uint32_t x=2;
    if (fc_get_u8(player+PC_PLAYER_INDEX)==1 && fc_get_u8(PC_SPLIT))
        x=158-(uint32_t)((int32_t)fc_text_width(text)/2);
    fc_draw_text(text,x,60,8);
}

static int flash(uint32_t points) {
    if (!fc_score_can_flash((int32_t)points) || !fc_score_bright(fc_get_u8(PC_MISSION_CLOCK))) return 0;
    uint32_t session=fc_get_u32(PC_SESSION);
    return fc_score_flash(fc_get_u32(session+SESSION_TOTAL_ONE),fc_get_u32(session+SESSION_TOTAL_TWO)).active;
}

static void score_line(enum FcScoreLine line,int left,uint32_t margin,uint32_t extra,const char *text,uint16_t ink) {
    FcScorePanel box=fc_score_panel(line,left,margin,extra);
    fc_draw_panel(1,box.x,box.y,box.width,box.height,1);
    FcScoreText label=fc_score_text(line,left,box.offset);
    fc_draw_text(text,label.x,label.y,ink);
}

static void pair_text(char text[32],int second) {
    uint32_t pair=fc_get_u32(PC_SESSION)+(second?SESSION_PAIR_TWO:SESSION_PAIR_ONE);
    fc_score_pair(text,(int32_t)fc_get_u32(pair),(int32_t)fc_get_u32(pair+4));
}

static uint32_t primary_score(uint32_t actor,uint32_t session) {
    char text[32];
    uint32_t side=fc_score_slot(slot(actor));
    uint32_t points=fc_get_u32(session+PC_SESSION_POINTS+4*side);
    fc_score_points(text,(int32_t)points);
    int blink=flash(points);
    uint8_t split=fc_get_u8(PC_SPLIT);
    uint32_t margin=fc_score_margin(fc_get_u32(PC_PLAYER_COUNT),split);
    FcScoreView view=fc_score_view(slot(actor),split);
    score_line(FC_SCORE_POINTS,view.left,margin,fc_score_extra((int32_t)points),
               text,fc_score_ink(view.second,blink));
    pair_text(text,view.second);
    score_line(FC_SCORE_PAIR,view.left,margin,0,text,fc_score_ink(view.second,0));
    return margin;
}

static void opposing_health(uint32_t actor) {
    uint32_t product;
    int32_t current,maximum;
    if (fc_get_u32(PC_PLAYER_COUNT)==1) {
        char text[32];
        uint32_t level=fc_get_u32(fc_get_u32(PC_SESSION)+PC_SESSION_LEVEL);
        fc_score_captain(text,(int32_t)(level+1));
        fc_draw_text(text,286,228,8);
        uint32_t captain=fc_get_u32(PC_CAPTAIN_ACTOR);
        current=(int16_t)fc_get_u16(captain+PC_ACTOR_HEALTH);
        if (current<=0) return;
        maximum=(int16_t)fc_get_u16(captain+PC_ACTOR_MAX_HEALTH);
        uint32_t meter=fc_get_u32(captain+PC_ACTOR_CAPTAIN_STATE)+CAPTAIN_DISPLAY;
        product=fc_get_u32(meter)*fc_get_u32(meter+4);
    } else {
        uint32_t side=(uint32_t)fc_score_slot(slot(actor))^1;
        uint32_t peer=fc_get_u32(PC_PLAYER_ACTORS+4*side);
        current=(int16_t)fc_get_u16(peer+PC_ACTOR_HEALTH);
        maximum=(int16_t)fc_get_u16(peer+PC_ACTOR_MAX_HEALTH);
        product=health_product(fc_get_u32(peer+PC_ACTOR_PLAYER));
    }
    FcMeterColour colour=fc_meter_colour(current,maximum,0);
    fc_meter_bar(307,218,fc_meter_fill(product,0).extent,colour.red,colour.green,colour.blue,
                 fc_opposing_warning(current,maximum));
}

static int other_second(uint32_t actor) {
    uint32_t count=fc_get_u32(PC_PLAYER_COUNT);
    return fc_score_other_second(count,count==1?0:slot(actor));
}

static void opposing_score(uint32_t actor,uint32_t margin) {
    uint32_t players=fc_get_u32(PC_PLAYER_COUNT),session=fc_get_u32(PC_SESSION);
    enum FcScoreOpponent other=fc_score_opponent(players,fc_get_u8(PC_SPLIT),(int32_t)fc_get_u32(FC_LOCAL_ROLE));
    if (other==FC_SCORE_HIDDEN || (other==FC_SCORE_SHARED && !peer_enabled(actor,session))) return;
    uint32_t points=fc_get_u32(session+(other_second(actor)?PC_SESSION_CPU_POINTS:PC_SESSION_POINTS));
    char text[32];
    fc_score_points(text,(int32_t)points);
    uint16_t ink=fc_score_ink(other_second(actor),0);
    score_line(FC_SCORE_OTHER_POINTS,0,margin,fc_score_extra((int32_t)points),
               text,flash(points)?FC_SCORE_FLASH_INK:ink);
    pair_text(text,other_second(actor));
    score_line(FC_SCORE_OTHER_PAIR,0,margin,0,text,ink);
    opposing_health(actor);
}

void fc_draw_hud(uint32_t actor) {
    if (fc_get_u32(PC_PHASE)==FC_PHASE_PLAY) {
        fc_draw_reticle(actor);
        fc_wide_hud_next(-1);
        counters(actor);
        health(actor);
        if (second_view()) fc_wide_hud_next(1);
        fc_draw_radar(actor,actor+PC_ACTOR_X,actor+PC_MOTION_FACING_X);
        fc_map_marks(actor);
        notice(actor);
        fc_wide_hud_next(0);
        if ((int32_t)fc_get_u32(PC_PLAYER_COUNT)>1 && !slot(actor) && fc_get_u8(PC_SPLIT)) {
            fc_wide_hud_next(2);
            fc_draw_panel(1,318,0,2,480,0);
            fc_wide_hud_next(0);
        }
        uint32_t session=fc_get_u32(PC_SESSION);
        if (fc_get_u32(session+PC_SESSION_MODE)==1) {
            fc_wide_hud_next(second_view()?-1:1);
            uint32_t margin=primary_score(actor,session);
            opposing_score(actor,margin);
        }
    }
    fc_wide_hud_next(0);
}

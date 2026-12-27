/* Contact filters and mission actors whose position or effect depends
   on an entrant, a moving carrier, or a live mission script. */
#include "interactions.h"
#include "actor_dispatch_rules.h"
#include "actor_identity.h"
#include "actor_lifecycle.h"
#include "native_hinge.h"
#include "native_setupsvc.h"
#include "rewrite_actor_order.h"
#include "rewrite_hinge_frame.h"
#include "rewrite_teleport_layout.h"
#include "core/play_session.h"
#include "gameplay/combat/rewrite_impact_layout.h"
#include "gameplay/physics/floor.h"
#include "gameplay/player/player_state.h"
#include "gameplay/scripts/actor_inbox.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "math/native_geometry.h"
#include "math/native_math.h"
#include "math/rewrite_angles.h"
#include "platform/records.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "rendering/hud/rewrite_radio_layout.h"
#include "rendering/models/animation.h"
#include "rendering/models/model_draw.h"
#include "rendering/models/rewrite_model_layout.h"
#include "rendering/models/native_packed.h"

static uint32_t occupant(unsigned slot) {
    return fc_get_u32(pc_order_player(slot));
}

static int player_blocked(unsigned slot) {
    uint32_t actor=occupant(slot);
    if (!actor) return 0;
    uint32_t player=fc_get_u32(actor+PC_ACTOR_PLAYER);
    return !fc_player_pressed(player,PC_PLAYER_USE_LATCH);
}

static uint8_t shot_source_class(uint32_t shot) {
    uint32_t source=fc_get_u32(shot+PC_FLIGHT_SOURCE);
    return source?fc_get_u8(source+PC_ACTOR_CLASS):0;
}

int fc_can_use(uint8_t filter,uint16_t target,uint32_t other,uint32_t request) {
    static const FcUsePlayers players={occupant,player_blocked};
    uint32_t value=request;
    switch (fc_use_condition(filter)) {
    case FC_USE_PROXY_AS_PLAYER:
        value=fc_use_class_with_proxy(fc_get_u8(other+PC_ACTOR_CLASS));
        break;
    case FC_USE_CLASS:
        value=fc_get_u8(other+PC_ACTOR_CLASS);
        break;
    case FC_USE_NUMBER:
        if (!fc_use_accepts_number(fc_get_u8(other+PC_ACTOR_CLASS))) return 0;
        value=fc_get_u16(other+PC_ACTOR_NUMBER);
        break;
    case FC_USE_GROUP:
        value=fc_get_u8(other+PC_ACTOR_GROUP);
        break;
    case FC_USE_TEAM: case FC_USE_TEAM_MASK:
        value=fc_get_u8(other+PC_ACTOR_TEAM);
        if (filter==FC_USE_TEAM_MASK) target=fc_use_team_mask(target,value);
        break;
    case FC_USE_PROXY_SHOT:
        return fc_use_proxy_shot(fc_get_u8(other+PC_ACTOR_CLASS),other,shot_source_class);
    case FC_USE_REQUEST: break;
    }
    if (!fc_use_matches(value,(int16_t)target)) return 0;
    return !fc_use_checks_players(request) ||
           fc_use_players_ready(other,fc_get_u8(other+PC_ACTOR_CLASS),&players);
}

uint8_t fc_actor_effect_code(uint32_t actor) {
    uint8_t bands=fc_get_u8(actor+PC_ACTOR_BANDS);
    if (!bands || (fc_get_u32(actor+PC_ACTOR_FLAGS)&FC_ACTOR_SKIP_BANDS)) return 0;
    uint32_t aggregate=fc_get_u32(PC_FX_AGGREGATES+4*bands);
    return aggregate?fc_get_u8(aggregate+1):0;
}

void fc_initialize_marker(FcActorMessage message) {
    fc_common_actor_method(message);
    uint32_t actor=message.actor;
    fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)|0x20000d);
    uint32_t def=fc_actor_definition(message);
    uint8_t mode=fc_get_u8(def+36);
    fc_set_u8(actor+PC_MARKER_PENDING,1);
    fc_set_u8(actor+PC_MARKER_VIEW,mode);
    fc_set_u8(actor+162,fc_get_u8(def+38));
    fc_set_u8(actor+163,fc_get_u8(def+39));
    fc_set_u32(actor+PC_MARKER_MODES,fc_get_u32(def+40));
    for (unsigned i=0;i<PC_MARKER_SLOTS;i++) {
        fc_set_u8(pc_marker_style(actor,i),fc_get_u8(def+44+i));
        fc_set_u32(pc_marker_position(actor,i),fc_get_u32(def+52+4*i));
    }
}

void fc_tick_video_surface(uint32_t actor) {
    uint8_t state=fc_get_u8(actor+VIDEO_FLAGS);
    if (!(state&1)) return;
    uint32_t frame=fc_get_u32(PC_RADIO_FRAME);
    int seen=state&2;
    int same=seen && frame && (uint32_t)(int16_t)fc_get_u16(actor+VIDEO_STREAM)==fc_get_u32(PC_RADIO_STREAM);
    switch (fc_video_surface_action(seen,frame!=0,same)) {
    case FC_SURFACE_EXPIRE: {
        uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS);
        fc_set_u16(actor+VIDEO_STREAM,-10);
        fc_set_u8(actor+VIDEO_FLAGS,state&~3u);
        fc_set_u32(actor+PC_ACTOR_FLAGS,flags&~8u);
        fc_set_u32(PC_RADIO_SCREEN_COUNT,fc_get_u32(PC_RADIO_SCREEN_COUNT)-1);
        break;
    }
    case FC_SURFACE_SHOW: fc_set_u8(actor+VIDEO_FLAGS,state|2); break;
    case FC_SURFACE_WAIT: break;
    }
}

static void update_center(uint32_t actor,uint32_t frame) {
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    uint32_t boxes=fc_get_u32(model+PC_MODEL_CONTACT_BOXES);
    fc_model_point(fc_game_pointer(actor+PC_ACTOR_BASIS),
                   fc_game_pointer(pc_contact_boxes(boxes,frame)),
                   fc_game_pointer(actor+PC_ACTOR_BOUND_CENTER));
}

static void initialize_class_13(FcActorMessage message) {
    fc_common_actor_method(message);
    uint32_t actor=message.actor;
    uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
    uint32_t clip=fc_get_u32(model+PC_MODEL_ANIMATIONS);
    if (clip) fc_clip_initialize(clip,actor+160,1,0);
    uint32_t def=fc_actor_definition(message);
    int16_t yaw=fc_get_u16(def+40);
    fc_rotate_axes(fc_game_pointer(actor+PC_ACTOR_BASIS),FC_WORLD_ROTATION,yaw,0,0,pc_quarter_wave());
    int32_t rank=fc_surface_rank((int16_t)fc_get_u16(def+42));
    uint32_t floor=fc_ranked_floor(fc_game_pointer(actor+PC_ACTOR_X),rank);
    uint32_t offset=fc_get_u32(def+36);
    uint32_t frame=(int16_t)fc_get_u16(actor+PC_ACTOR_FRAME);
    fc_set_u32(actor+PC_ACTOR_Y,floor+offset);
    fc_set_u32(actor+PC_ACTOR_FLAGS,fc_get_u32(actor+PC_ACTOR_FLAGS)|0xa00000u);
    update_center(actor,frame);
}

uint32_t fc_class_13_method(FcActorMessage message) {
    uint32_t actor=message.actor;
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return 180;
    case FC_ACTOR_INIT_METHOD: initialize_class_13(message); return 0;
    case FC_HIT_PACKET: case FC_HIT_IMPACT: return 0;
    case FC_ACTOR_QUERY_METHOD: return fc_get_u8(message.argument+PC_ACTOR_CLASS)==FC_CLASS_PLAYER;
    case FC_ACTOR_TICK_METHOD: {
        uint32_t model=fc_get_u32(actor+PC_ACTOR_MODEL);
        if (fc_get_u32(model+PC_MODEL_ANIMATIONS)) {
            fc_clip_step(actor,actor+160,message.argument,0);
            fc_frame_bounds(actor+PC_ACTOR_MODEL,(int16_t)fc_get_u16(actor+160+PC_ANIM_FRAME));
        }
        break;
    }
    }
    return fc_common_actor_method(message);
}

/* Resolve the destination and entrance separately. The destination's
   layer byte is signed while the entrance's byte is unsigned. */
static void initialize_teleport(FcActorMessage message) {
    fc_common_actor_method(message);
    uint32_t actor=message.actor;
    uint32_t def=fc_actor_definition(message);
    fc_set_u32(actor+PC_TELEPORT_DEST_Z,2*fc_get_u32(def+PC_TELEPORT_DEF_DEST_Z));
    uint32_t x=2*fc_get_u32(def+PC_TELEPORT_DEF_DEST_X);
    fc_set_u32(actor+PC_TELEPORT_DEST_Y,0);
    fc_set_u32(actor+PC_TELEPORT_DEST_X,x);
    int32_t rank=fc_surface_rank((int8_t)fc_get_u8(def+PC_TELEPORT_DEF_DEST_LAYER));
    uint32_t floor=fc_ranked_floor(fc_game_pointer(actor+PC_TELEPORT_DEST_X),rank);
    fc_set_u32(actor+PC_TELEPORT_DEST_Y,
               floor+fc_hinge_world(fc_get_u16(def+PC_TELEPORT_DEF_DEST_HEIGHT)));
    rank=fc_surface_rank(fc_get_u8(def+PC_TELEPORT_DEF_ENTRANCE_LAYER));
    floor=fc_ranked_floor(fc_game_pointer(actor+PC_ACTOR_X),rank);
    uint32_t y=floor+fc_hinge_world(fc_get_u16(def+PC_TELEPORT_DEF_ENTRANCE_HEIGHT));
    fc_set_u32(actor+PC_ACTOR_CENTER_Y,y);
    fc_set_u32(actor+PC_ACTOR_Y,y);
    uint16_t extent=fc_get_u16(def+PC_TELEPORT_DEF_EXTENT);
    fc_set_u16(actor+PC_ACTOR_HEIGHT,extent);
    fc_set_u16(actor+PC_ACTOR_RADIUS,extent);
    fc_set_u32(actor+PC_ACTOR_VOLUME_RADIUS,fc_hinge_world(fc_get_u16(def+PC_TELEPORT_DEF_EXTENT)));
    fc_set_u8(actor+PC_TELEPORT_FILTER,fc_get_u8(def+PC_TELEPORT_DEF_FILTER));
    uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS);
    fc_set_u16(actor+PC_TELEPORT_FILTER_VALUE,fc_get_u16(def+PC_TELEPORT_DEF_FILTER_VALUE));
    if (flags&0x80000) {
        uint32_t draw=actor+PC_ACTOR_MODEL+PC_SHAPE_DRAW_FLAGS;
        fc_set_u8(draw,fc_get_u8(draw)&~16u);
    }
    uint8_t extra=fc_get_u8(def+PC_TELEPORT_DEF_BYTE48);
    fc_set_u32(actor+PC_ACTOR_FLAGS,flags|0xa00011);
    uint8_t filter=fc_get_u8(actor+PC_TELEPORT_FILTER);
    fc_set_u8(actor+PC_TELEPORT_BYTE172,extra);
    if (filter==FC_USE_CLASS && fc_get_u16(actor+PC_TELEPORT_FILTER_VALUE)==FC_CLASS_PLAYER)
        fc_set_u8(actor+PC_TELEPORT_FILTER,FC_USE_PROXY_AS_PLAYER);
}

static void run_hit_script(uint32_t actor,uint32_t other) {
    uint32_t script=fc_get_u32(actor+PC_ACTOR_HIT_SCRIPT);
    if (script) fc_run_expression(script,0,fc_get_u16(other+PC_ACTOR_NUMBER)&0x7fff,actor);
}

static void teleport(uint32_t actor,uint32_t other) {
    if (fc_get_u8(other+PC_ACTOR_CLASS)==FC_CLASS_PLAYER_PROXY) other=fc_get_u32(other+PC_PROXY_OWNER);
    fc_set_u32(other+PC_ACTOR_X,fc_get_u32(actor+PC_TELEPORT_DEST_X));
    fc_set_u32(other+PC_ACTOR_Y,fc_get_u32(actor+PC_TELEPORT_DEST_Y));
    uint32_t z=fc_get_u32(actor+PC_TELEPORT_DEST_Z);
    uint32_t frame=(int16_t)fc_get_u16(other+PC_ACTOR_FRAME);
    fc_set_u32(other+PC_ACTOR_Z,z);
    update_center(other,frame);
    if (fc_get_u8(other+PC_ACTOR_CLASS)==FC_CLASS_PLAYER) {
        uint32_t player=fc_get_u32(other+PC_ACTOR_PLAYER);
        int8_t index=fc_get_u8(player+PC_PLAYER_INDEX);
        fc_set_u16(pc_player_flash(index),PC_TELEPORT_FLASH_LEVEL);
    }
    run_hit_script(actor,other);
}

uint32_t fc_teleport_method(FcActorMessage message) {
    uint32_t actor=message.actor;
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return PC_TELEPORT_BYTES;
    case FC_ACTOR_INIT_METHOD: initialize_teleport(message); return 0;
    case FC_ACTOR_QUERY_METHOD:
        return fc_can_use(fc_get_u8(actor+PC_TELEPORT_FILTER),
                          fc_get_u16(actor+PC_TELEPORT_FILTER_VALUE),message.argument,0);
    case FC_HIT_CONTACT: teleport(actor,message.argument); return 0;
    default: return message.method-1<13?0:fc_common_actor_method(message);
    }
}

/* Class 38 replaces the circular bounds with an oriented box. Its
   planar and full radii have separate roots and precisions. */
static void trigger_box(uint32_t actor,uint32_t def) {
    fc_set_u32(actor+PC_TRIGGER_CARRIER,0);
    fc_set_u32(actor+PC_TRIGGER_CARRIER_NUMBER,(int16_t)fc_get_u16(def+PC_TRIGGER_DEF_CARRIER));
    uint8_t point=fc_get_u8(def+PC_TRIGGER_DEF_POINT);
    fc_set_u8(actor+PC_TRIGGER_PENDING,1);
    fc_set_u8(actor+PC_TRIGGER_POINT,fc_trigger_point(point));
    fc_set_u16(actor+PC_TRIGGER_HALF_X,fc_trigger_half(fc_get_u16(def+PC_TRIGGER_DEF_X)));
    fc_set_u16(actor+PC_TRIGGER_HALF_Y,fc_trigger_half(fc_get_u16(def+PC_TRIGGER_DEF_Y)));
    uint32_t z=fc_trigger_half(fc_get_u16(def+PC_TRIGGER_DEF_Z));
    uint32_t x=(int16_t)fc_get_u16(actor+PC_TRIGGER_HALF_X);
    uint32_t y=(int16_t)fc_get_u16(actor+PC_TRIGGER_HALF_Y);
    fc_set_u16(actor+PC_TRIGGER_HALF_Z,z);
    FcTriggerBounds bounds=fc_trigger_bounds(x,y,z);
    uint32_t radius=fc_root_q16(bounds.planar);
    fc_set_u32(actor+PC_ACTOR_VOLUME_RADIUS,fc_root_q16(bounds.volume));
    fc_set_u16(actor+PC_ACTOR_RADIUS,fc_shift_signed(radius,4));
    fc_set_u16(actor+PC_ACTOR_HEIGHT,fc_trigger_half(fc_get_u16(def+PC_TRIGGER_DEF_Y)));
}

static void initialize_trigger(FcActorMessage message) {
    fc_common_actor_method(message);
    uint32_t actor=message.actor;
    uint32_t def=fc_actor_definition(message);
    fc_set_u32(actor+PC_ACTOR_VOLUME_RADIUS,fc_hinge_world(fc_get_u16(def+PC_TRIGGER_DEF_RADIUS)));
    uint16_t width=fc_get_u16(def+PC_TRIGGER_DEF_RADIUS);
    fc_set_u16(actor+PC_ACTOR_HEIGHT,width);
    fc_set_u16(actor+PC_ACTOR_RADIUS,width);
    fc_set_u8(actor+PC_TRIGGER_FILTER,fc_get_u8(def+PC_TRIGGER_DEF_FILTER));
    fc_set_u16(actor+PC_TRIGGER_VALUE,fc_get_u16(def+PC_TRIGGER_DEF_VALUE));
    fc_set_u8(actor+PC_TRIGGER_FLAGS,fc_get_u8(def+PC_TRIGGER_DEF_FLAGS));
    uint8_t kind=fc_get_u8(actor+PC_ACTOR_CLASS);
    fc_set_u32(actor+PC_TRIGGER_LAST_TIME,0);
    if (kind==FC_TRIGGER_ATTACHED) trigger_box(actor,def);
    if (fc_get_u32(actor+PC_ACTOR_FLAGS)&0x80000)
        fc_set_u8(actor+PC_TRIGGER_MODEL_FLAGS,fc_get_u8(actor+PC_TRIGGER_MODEL_FLAGS)&0xef);
    int32_t rank=fc_surface_rank((int16_t)fc_get_u16(def+PC_TRIGGER_DEF_LAYER));
    uint32_t floor=fc_ranked_floor(fc_game_pointer(actor+PC_ACTOR_X),rank);
    uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS)|0xa00011;
    fc_set_u32(actor+PC_ACTOR_CENTER_Y,floor);
    fc_set_u32(actor+PC_ACTOR_Y,floor);
    uint8_t options=fc_get_u8(actor+PC_TRIGGER_FLAGS);
    fc_set_u32(actor+PC_ACTOR_FLAGS,flags);
    if (options&FC_TRIGGER_OVERRIDE_FILTER)
        fc_set_u8(actor+PC_TRIGGER_FILTER,FC_TRIGGER_FORCED_FILTER);
}

static int separated(uint32_t actor,uint32_t other,unsigned axis,int32_t radius) {
    uint32_t difference=fc_get_u32(actor+axis)-fc_get_u32(other+axis);
    return (int32_t)fc_magnitude32(difference)>radius;
}

static int within_box(uint32_t offset,uint32_t half,int32_t size) {
    return (int32_t)fc_magnitude32(fc_asr32(offset,4))<=(int16_t)fc_get_u16(half)+size;
}

/* Cull by the two world centers first. The local test uses the
   entrant's transposed basis and the trigger's position. */
static int overlaps(uint32_t actor,uint32_t other) {
    int32_t radius=((int16_t)fc_get_u16(actor+PC_ACTOR_RADIUS)+
                    (int16_t)fc_get_u16(other+PC_ACTOR_RADIUS))*16;
    if (separated(actor,other,PC_ACTOR_BOUND_CENTER,radius) ||
        separated(actor,other,PC_ACTOR_CENTER_Z,radius)) return 0;
    int32_t height=((int16_t)fc_get_u16(actor+PC_ACTOR_HEIGHT)+
                    (int16_t)fc_get_u16(other+PC_ACTOR_HEIGHT))*16;
    if (separated(actor,other,PC_ACTOR_CENTER_Y,height)) return 0;
    uint32_t transpose[9],offset[3];
    fc_transpose(fc_game_pointer(other+PC_ACTOR_BASIS),transpose);
    for (unsigned i=0;i<3;i++)
        offset[i]=fc_get_u32(other+PC_ACTOR_BOUND_CENTER+4*i)-fc_get_u32(actor+PC_ACTOR_X+4*i);
    fc_transform_point(transpose,offset,offset);
    int32_t width=(int16_t)fc_get_u16(other+PC_ACTOR_RADIUS);
    return within_box(offset[0],actor+PC_TRIGGER_HALF_X,width) &&
           within_box(offset[2],actor+PC_TRIGGER_HALF_Z,width) &&
           within_box(offset[1],actor+PC_TRIGGER_HALF_Y,(int16_t)fc_get_u16(other+PC_ACTOR_HEIGHT));
}

static int trigger_allows(uint32_t actor,uint32_t other) {
    enum FcContactQuery query=fc_trigger_query(fc_get_u8(actor+PC_TRIGGER_FLAGS));
    if (query==FC_NO_USE_QUERY) return 0;
    if (!fc_can_use(fc_get_u8(actor+PC_TRIGGER_FILTER),fc_get_u16(actor+PC_TRIGGER_VALUE),
                    other,query==FC_QUERY_ACTOR_AND_PLAYERS)) return 0;
    if (fc_get_u8(actor+PC_ACTOR_CLASS)==FC_TRIGGER_ATTACHED && !overlaps(actor,other)) return 0;
    if (fc_get_u32(actor+PC_TRIGGER_LAST_TIME)!=fc_get_u32(PC_MISSION_CLOCK)) return 1;
    return fc_trigger_same_tick(1,fc_get_u8(actor+PC_TRIGGER_FLAGS));
}

/* The authored number is used once. Recycled slots with a new identity
   must never be followed, even if they reuse the authored number. */
static void follow_carrier(uint32_t actor) {
    const uint32_t lost=UINT32_MAX-2;
    if (fc_get_u8(actor+PC_TRIGGER_PENDING)) {
        uint32_t number=fc_get_u32(actor+PC_TRIGGER_CARRIER_NUMBER);
        fc_set_u8(actor+PC_TRIGGER_PENDING,0);
        uint32_t found=fc_find_actor_by_number(number);
        if (found) {
            uint32_t id=fc_get_u32(found+PC_ACTOR_ID);
            fc_set_u32(actor+PC_TRIGGER_CARRIER,found);
            fc_set_u32(actor+PC_TRIGGER_CARRIER_ID,id);
        } else fc_set_u32(actor+PC_TRIGGER_CARRIER_ID,lost);
    }
    uint32_t carrier=fc_get_u32(actor+PC_TRIGGER_CARRIER);
    uint32_t identity=fc_get_u32(actor+PC_TRIGGER_CARRIER_ID);
    if (fc_actor_link_id(carrier,identity)!=FC_ACTOR_LINK_MATCH) {
        if (identity!=lost) fc_set_u32(actor+PC_TRIGGER_CARRIER_ID,lost);
        return;
    }
    for (unsigned i=0;i<9;i++)
        fc_set_u32(actor+PC_ACTOR_BASIS+4*i,fc_get_u32(carrier+PC_ACTOR_BASIS+4*i));
    int8_t point=fc_get_u8(actor+PC_TRIGGER_POINT);
    if (point<0) {
        for (unsigned i=0;i<3;i++)
            fc_set_u32(actor+PC_ACTOR_X+4*i,fc_get_u32(carrier+PC_ACTOR_X+4*i));
    } else fc_model_socket(carrier+PC_ACTOR_MODEL,point,fc_game_pointer(actor+PC_ACTOR_X));
    for (unsigned i=0;i<3;i++)
        fc_set_u32(actor+PC_ACTOR_BOUND_CENTER+4*i,fc_get_u32(actor+PC_ACTOR_X+4*i));
}

static void trigger_commands(uint32_t actor) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_pad_queue(actor);
#endif
    for (unsigned i=0;i<FC_INBOX_SIZE;) {
        uint32_t slot=pc_inbox_slot(actor,i);
        uint8_t command=fc_get_u8(slot+PC_MESSAGE_COMMAND);
        if (!command) break;
        uint8_t value=fc_get_u8(slot+PC_MESSAGE_ARGUMENT);
        switch (command) {
        case 120: fc_set_u16(actor+PC_TRIGGER_VALUE,value); break;
        case 121: fc_set_u8(actor+PC_TRIGGER_FILTER,value); break;
        case 122: {
            uint8_t flags=fc_get_u8(actor+PC_TRIGGER_FLAGS);
            flags=value?flags&~FC_TRIGGER_DISABLED:flags|FC_TRIGGER_DISABLED;
            fc_set_u8(actor+PC_TRIGGER_FLAGS,flags);
            if (value && (flags&32)) {
                uint32_t script=fc_get_u32(actor+PC_ACTOR_EVENT_SCRIPT);
                if (script && fc_get_u8(script)) fc_run_expression(script,0,UINT32_MAX,actor);
            }
            break;
        }
        default: ++i; continue;
        }
        /* The script can change the inbox before this slot is removed. */
        fc_remove_message(actor,i);
    }
}

static void trigger_contact(uint32_t actor,uint32_t other) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_pad_contact(actor,other);
#endif
    fc_set_u32(actor+PC_TRIGGER_LAST_TIME,fc_get_u32(PC_MISSION_CLOCK));
    if (fc_get_u8(actor+PC_TRIGGER_FLAGS)&8) {
        uint32_t source=fc_get_u32(other+PC_IMPACT_SOURCE);
        fc_set_u32(other+PC_FLIGHT_TARGET,source);
        uint16_t id=fc_get_u16(source+PC_ACTOR_ID);
        fc_set_u32(other+PC_IMPACT_SOURCE,actor);
        fc_set_u16(other+PC_FLIGHT_OPERAND,id);
        uint32_t identity=fc_get_u32(actor+PC_ACTOR_ID);
        uint32_t y=fc_get_u32(other+PC_MOTION_DIRECTION+4);
        fc_set_u32(other+PC_IMPACT_SOURCE_ID,identity);
        uint32_t x=fc_get_u32(other+PC_MOTION_DIRECTION);
        fc_set_u32(other+PC_FLIGHT_MODE,1);
        fc_set_u32(other+PC_MOTION_DIRECTION,fc_asr32(x,1));
        uint32_t z=fc_get_u32(other+PC_MOTION_DIRECTION+8);
        fc_set_u16(other+PC_FLIGHT_NOMINAL,218);
        fc_set_u32(other+PC_MOTION_SPEED,0);
        fc_set_u16(other+PC_FLIGHT_ACCELERATION,256);
        fc_set_u32(other+PC_MOTION_DIRECTION+4,fc_asr32(y,1));
        fc_set_u32(other+PC_MOTION_DIRECTION+8,fc_asr32(z,1));
    }
    if (fc_get_u8(actor+PC_TRIGGER_FLAGS)&1) {
        fc_set_u32(other+PC_ACTOR_FLAGS,fc_get_u32(other+PC_ACTOR_FLAGS)|0x04000000);
        fc_retire_actor(other);
    }
    if (fc_get_u8(actor+PC_TRIGGER_FLAGS)&2) run_hit_script(actor,other);
    else fc_retire_actor(actor);
}

uint32_t fc_contact_trigger_method(FcActorMessage message) {
    uint32_t actor=message.actor;
    switch (message.method) {
    case FC_ACTOR_SIZE_METHOD: return 184;
    case FC_ACTOR_INIT_METHOD: initialize_trigger(message); return 0;
    case FC_ACTOR_QUERY_METHOD: return trigger_allows(actor,message.argument);
    case FC_HIT_CONTACT: trigger_contact(actor,message.argument); return 0;
    case FC_ACTOR_TICK_METHOD:
        if (fc_get_u8(actor+PC_ACTOR_INBOX)) trigger_commands(actor);
        if (fc_get_u8(actor+PC_ACTOR_CLASS)==FC_TRIGGER_ATTACHED) follow_carrier(actor);
        return 0;
    default: return message.method-1<13?0:fc_common_actor_method(message);
    }
}

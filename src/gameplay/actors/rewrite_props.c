/* Moving props retain their original per-cell insertion order and
 * the legacy distinction between transformed centers and local spans. */
#include "rendering/models/animation.h"
#include "gameplay/actors/rewrite_props.h"
#include "gameplay/actors/rewrite_linkstate.h"
#include "platform/records.h"
#include "rendering/view/rewrite_view_layout.h"
#include "rendering/opengl/wide.h"
#include "gameplay/physics/floor.h"
#include "rendering/models/native_packed.h"
#include "resources/game_pool.h"
#include "audio/game_audio.h"
#include "gameplay/actors/actor_callbacks.h"
#include "math/native_rng.h"
#include "native_props.h"
#include "rendering/models/rewrite_model_layout.h"
#include "rewrite_prop_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "math/native_integer.h"
#include "math/native_vector.h"
#include "math/rewrite_angles.h"
#include "math/native_geometry.h"

enum {
    PROP_ID=0, PROP_X=8, PROP_Y=12, PROP_Z=16, PROP_HEADING=20,
    PROP_ROLL_OR_SOUND=22, PROP_PITCH=24, PROP_ALTITUDE=26, PROP_LAYER=28,
    PROP_FLAGS=29, PROP_CADENCE=30, PROP_SCALE=31, PROP_TURN=34, PROP_SWING=35
};

static uint16_t prop_half(const uint8_t *p) {
    uint16_t value;
    memcpy(&value,p,sizeof value);
    return value;
}
static uint32_t prop_word(const uint8_t *p) {
    uint32_t value;
    memcpy(&value,p,sizeof value);
    return value;
}

static void release_voice(uint32_t table,uint32_t prop) {
    if (!fc_get_u8(prop+PC_PROP_SOUND)) return;
    int slot=(int8_t)fc_get_u8(prop+PC_PROP_VOICE_SLOT);
    if (slot<0) return;
    fc_set_u32(table,fc_get_u32(table)|(1u<<(slot&31)));
    fc_stop_actor_sound((int8_t)fc_get_u8(table+8*slot+10));
}

/* A future deadline skips one prop. Swing or negative deadline ends
   the whole cell. Reacquire the predecessor after releasing a voice. */
static int expire_cell(uint32_t cell,uint32_t audio,int pressure) {
    uint32_t prop=fc_get_u32(pc_prop_cell(fc_get_u32(PC_PROP_GRID),cell));
    while (prop) {
        if (fc_get_u8(prop+PC_PROP_FLAGS)&FC_PROP_SWING) break;
        int32_t expiry=(int32_t)fc_get_u32(prop+PC_PROP_DEADLINE);
        if (expiry<0) break;
        if (expiry>(int32_t)fc_get_u32(PC_MISSION_CLOCK)) {
            prop=fc_get_u32(prop+PC_PROP_NEXT);
            continue;
        }
        release_voice(audio,prop);
        uint32_t head=pc_prop_cell(fc_get_u32(PC_PROP_GRID),cell);
        uint32_t prev=fc_get_u32(head);
        if (prop==prev) {
            /* The replacement head is sampled before returning the slot. */
            fc_set_u32(head,fc_get_u32(prop+PC_PROP_NEXT));
            uint32_t next=fc_get_u32(pc_prop_cell(fc_get_u32(PC_PROP_GRID),cell));
            fc_pool_return(fc_get_u32(PC_PROP_POOL),prop);
            prop=next;
        } else {
            while (fc_get_u32(prev+PC_PROP_NEXT)!=prop) prev=fc_get_u32(prev+PC_PROP_NEXT);
            fc_set_u32(prev+PC_PROP_NEXT,fc_get_u32(prop+PC_PROP_NEXT));
            fc_pool_return(fc_get_u32(PC_PROP_POOL),prop);
            if (pressure) return 1;
            prop=fc_get_u32(prev+PC_PROP_NEXT);
        }
    }
    return 0;
}

/* Under pressure drain expired heads but stop the entire pass after
   the first removal behind a surviving prop. */
static void expire_props(uint32_t cutoff,int pressure) {
    if (!fc_get_u32(PC_PROP_GRID)) return;
    uint32_t audio=fc_get_u32(PC_PROP_AUDIO);
    uint32_t count=fc_get_u32(PC_PROP_ROWS)*fc_get_u32(PC_PROP_COLUMNS);
    for (uint32_t i=count-1;(int32_t)i>=0;--i) {
        uint32_t slot=pc_prop_cell(fc_get_u32(PC_PROP_GRID),i);
        if ((int32_t)fc_get_u32(slot+PC_PROP_CELL_STAMP)<=(int32_t)cutoff && expire_cell(i,audio,pressure))
            return;
    }
}

static uint32_t prop_attributes(uint32_t prop,const uint8_t *def,uint32_t duration) {
    fc_set_u8(prop+PC_PROP_VOICE_SLOT,255);
    fc_set_u8(prop+PC_PROP_TURN_RATE,def[PROP_TURN]);
    fc_set_u16(prop+PC_PROP_NUMBER,prop_half(def+PROP_ID));
    uint32_t flags=def[PROP_FLAGS];
    fc_set_u8(prop+PC_PROP_FLAGS,flags);
    if (flags&1) fc_set_u8(prop+PC_SHAPE_DRAW_FLAGS,fc_get_u8(prop+PC_SHAPE_DRAW_FLAGS)|8);
    if (fc_get_u8(prop+PC_PROP_FLAGS)&2)
        fc_set_u8(prop+PC_SHAPE_DRAW_FLAGS,fc_get_u8(prop+PC_SHAPE_DRAW_FLAGS)|4);
    fc_set_u8(prop+PC_PROP_ANIM_TICKS,fc_props_cadence(def[PROP_CADENCE]));
    if ((int32_t)duration>=0) {
        uint32_t deadline=duration+fc_get_u32(PC_MISSION_CLOCK);
        fc_set_u32(prop+PC_PROP_DEADLINE,deadline);
        return deadline;
    }
    fc_set_u8(prop+PC_PROP_FLAGS,fc_get_u8(prop+PC_PROP_FLAGS)|FC_PROP_SWING);
    fc_set_u16(prop+PC_PROP_HEADING,prop_half(def+PROP_HEADING));
    fc_set_u16(prop+PC_PROP_AMPLITUDE,fc_props_swing(def[PROP_SWING]));
    return duration;
}

static uint32_t prop_angle(const uint8_t *p) {
    int angle=(int16_t)prop_half(p);
    return angle<0?fc_random_primary()&4095:(uint32_t)angle;
}

static void place_prop(uint32_t prop,const uint8_t *def,uint32_t supplied) {
    uint32_t basis=prop+PC_SHAPE_BASIS;
    if (supplied) {
        uint32_t flags=fc_get_u8(prop+PC_PROP_FLAGS);
        for (unsigned i=0;i<48;i+=4) fc_set_u32(basis+i,fc_get_u32(supplied+i));
        fc_set_u8(prop+PC_PROP_SOUND,flags&FC_PROP_HAS_SOUND?def[PROP_ROLL_OR_SOUND]:0);
        return;
    }
    uint32_t origin=prop+PC_SHAPE_ORIGIN;
    for (unsigned i=0;i<12;i+=4) fc_set_u32(origin+i,prop_word(def+PROP_X+i));
    int32_t layer=(int8_t)def[PROP_LAYER];
    if (layer!=-99) {
        int32_t rank=layer==0?-1:layer==1?-2:layer-2;
        uint32_t y=fc_ranked_floor(fc_game_pointer(origin),rank);
        fc_set_u32(origin+4,y+((uint32_t)(int16_t)prop_half(def+PROP_ALTITUDE)<<4));
    }
    uint32_t heading=prop_angle(def+PROP_HEADING);
    uint32_t pitch=prop_angle(def+PROP_PITCH);
    uint32_t roll=0;
    if (fc_get_u8(prop+PC_PROP_FLAGS)&FC_PROP_HAS_SOUND)
        fc_set_u8(prop+PC_PROP_SOUND,def[PROP_ROLL_OR_SOUND]);
    else {
        roll=prop_angle(def+PROP_ROLL_OR_SOUND);
        fc_set_u8(prop+PC_PROP_SOUND,0);
    }
    fc_rotate_axes(fc_game_pointer(basis),FC_WORLD_ROTATION,heading,pitch,roll,pc_quarter_wave());
    if (def[PROP_SCALE]==64 && def[PROP_SCALE+1]==64 && def[PROP_SCALE+2]==64) return;
    for (unsigned axis=0;axis<3;axis++) {
        uint32_t scale=(uint32_t)(int8_t)def[PROP_SCALE+axis];
        if (scale>>31) scale=fc_props_scale(scale,fc_random_primary());
        for (unsigned j=0;j<3;j++) {
            uint32_t p=basis+12*axis+4*j;
            fc_set_u32(p,fc_shift_signed(scale*fc_get_u32(p),6));
        }
    }
}

static void prop_sound_center(uint32_t prop) {
    uint32_t frame=(uint32_t)(int16_t)fc_get_u16(prop+PC_SHAPE_FRAME);
    uint32_t model=fc_get_u32(prop+PC_SHAPE_MODEL);
    uint32_t box=pc_contact_boxes(fc_get_u32(model+PC_MODEL_BOXES),frame);
    fc_model_point(fc_game_pointer(prop+PC_SHAPE_BASIS),fc_game_pointer(box),fc_game_pointer(prop+PC_SHAPE_X));
}

/* Transformed center, local spans. The occupancy mask does not rotate
   with the model. Grid placement always uses the frame-zero box. */
static uint32_t prop_cell(uint32_t prop) {
    uint32_t model=fc_get_u32(prop+PC_SHAPE_MODEL);
    uint32_t box=pc_contact_boxes(fc_get_u32(model+PC_MODEL_BOXES),0);
    uint32_t center[3],position[3];
    for (unsigned i=0;i<3;i++) center[i]=(uint32_t)(int16_t)fc_get_u16(box+PC_BOX_CENTER+2*i)<<4;
    uint32_t half_x=fc_magnitude32((uint32_t)(int16_t)fc_get_u16(box+PC_BOX_EXTENT)<<4);
    uint32_t half_z=fc_magnitude32((uint32_t)(int16_t)fc_get_u16(box+PC_BOX_EXTENT+4)<<4);
    fc_transform_point(fc_game_pointer(prop+PC_SHAPE_BASIS),center,position);
    for (unsigned i=0;i<3;i++) position[i]+=fc_get_u32(prop+PC_SHAPE_ORIGIN+4*i);
    for (unsigned i=0;i<3;i++) fc_set_u32(prop+PC_SHAPE_X+4*i,position[i]);
    uint32_t x=position[0],z=position[2];
    FcPropMask mask=fc_props_mask(z,x,z-half_z,z+half_z,x-half_x,x+half_x);
    fc_set_u16(prop+PC_PROP_SUBCELLS,mask.bits);
    return fc_props_cell_index(x,z,fc_get_u32(PC_PROP_COLUMNS));
}

static void insert_prop(uint32_t prop,uint32_t deadline) {
    uint32_t index=prop_cell(prop);
    uint32_t cell=pc_prop_cell(fc_get_u32(PC_PROP_GRID),index);
    /* Mission props append. A timed prop usually goes first, but the
       sign test uses the wrapped absolute deadline. */
    uint32_t previous=(int32_t)deadline<0?fc_get_u32(cell):0;
    if (previous) {
        uint32_t next;
        while ((next=fc_get_u32(previous+PC_PROP_NEXT))!=0) previous=next;
        fc_set_u32(previous+PC_PROP_NEXT,prop);
        fc_set_u32(prop+PC_PROP_NEXT,0);
    } else {
        fc_set_u32(prop+PC_PROP_NEXT,fc_get_u32(cell));
        fc_set_u32(pc_prop_cell(fc_get_u32(PC_PROP_GRID),index),prop);
    }
    cell=pc_prop_cell(fc_get_u32(PC_PROP_GRID),index);
    fc_set_u32(cell+PC_PROP_CELL_STAMP,fc_get_u32(PC_MISSION_CLOCK));
    if (fc_get_u8(prop+PC_PROP_SOUND)) prop_sound_center(prop);
}

int fc_create_prop(const void *definition,uint32_t model,uint32_t duration,uint32_t pose) {
    uint32_t prop=fc_pool_take(fc_get_u32(PC_PROP_POOL));
    if (!prop) {
        expire_props(fc_get_u32(PC_MISSION_CLOCK)-1500,1);
        prop=fc_pool_take(fc_get_u32(PC_PROP_POOL));
        if (!prop) return 0;
    }
    fc_initialize_model(prop,model,0);
    uint32_t deadline=prop_attributes(prop,definition,duration);
    place_prop(prop,definition,pose);
    if (fc_get_u8(prop+PC_PROP_TURN_RATE)) {
        fc_set_u32(prop+20,65536);
        for (unsigned k=32;k>=8;k-=8) fc_set_u32(prop+k,0);
    }
    insert_prop(prop,deadline);
    return 1;
}

/* Set bits denote free voices. The local scan advances even after a
   refresh. Only actual releases reach the stored mask. */
void fc_update_prop_voices(uint32_t elapsed) {
    uint32_t table=fc_get_u32(PC_PROP_AUDIO);
    uint32_t free_slots=fc_get_u32(table);
    uint32_t remaining=~free_slots;
    uint32_t entry=table+4;
    for (uint32_t bit=1;remaining;bit<<=1,entry+=8) {
        uint16_t left=fc_get_u16(entry+4)-(uint16_t)elapsed;
        fc_set_u16(entry+4,left);
        if ((remaining&bit) && (int16_t)left<0) {
            uint32_t prop=fc_get_u32(entry);
            int voice=(int8_t)fc_get_u8(entry+6);
            if ((uint8_t)fc_actor_sound_priority(voice)) fc_set_u16(entry+4,300);
            else {
                fc_set_u8(prop+PC_PROP_VOICE_SLOT,255);
                fc_stop_actor_sound((int8_t)fc_get_u8(entry+6));
                free_slots|=bit;
            }
        }
        remaining&=~bit;
    }
    fc_set_u32(table,free_slots);
}

static void prop_sound(uint32_t prop) {
    uint32_t table=fc_get_u32(PC_PROP_AUDIO);
    int slot=(int8_t)fc_get_u8(prop+PC_PROP_VOICE_SLOT);
    if (slot>=0) {
        uint32_t entry=table+4+8*slot;
        fc_set_u16(entry+4,900);
        if (fc_get_u8(prop+PC_PROP_TURN_RATE)) {
            int voice=(int8_t)fc_get_u8(entry+6);
            fc_move_actor_sound(voice,fc_get_u32(prop+PC_SHAPE_X),fc_get_u32(prop+PC_SHAPE_Z));
        }
        return;
    }
    uint32_t available=fc_get_u32(table);
    if (!available) return;
    uint32_t owner=fc_get_u16(prop+PC_PROP_NUMBER)|0x40000000u;
    int voice=fc_add_actor_sound(fc_get_u8(prop+PC_PROP_SOUND),owner,fc_get_u32(prop+PC_SHAPE_X),
                                 fc_get_u32(prop+PC_SHAPE_Z));
    if (voice<0) return;
    slot=(int)fc_props_slot(available);
    uint32_t entry=table+4+8*slot;
    fc_set_u32(table,available&~(1u<<slot));
    fc_set_u8(prop+PC_PROP_VOICE_SLOT,slot);
    fc_set_u32(entry,prop);
    fc_set_u16(entry+4,300);
    fc_set_u8(entry+6,voice);
}

static uint32_t countdown(uint32_t prop,uint32_t ticks) {
    uint32_t step=fc_get_u8(PC_MISSION_CLOCK)&7;
    uint32_t frame=(uint32_t)(int16_t)fc_get_u16(prop+PC_SHAPE_FRAME);
    FcPropCountdown next=fc_props_countdown(ticks,step,frame);
    fc_set_u8(prop+PC_PROP_ANIM_TICKS,next.remaining);
    if (next.frame!=frame) {
        /* Publish the wrap before drawing the next delay. */
        uint32_t mask=next.frame?15:127;
        fc_set_u8(prop+PC_PROP_ANIM_TICKS,(fc_random_secondary()&mask)+1);
    }
    return next.frame;
}

static uint32_t animate_prop(uint32_t prop) {
    uint32_t flags=fc_get_u8(prop+PC_PROP_FLAGS);
    if (flags&FC_PROP_PAUSED) return fc_get_u32(PC_MISSION_CLOCK);
    uint32_t ticks=fc_get_u8(prop+PC_PROP_ANIM_TICKS);
    if (!ticks) return fc_get_u32(PC_MISSION_CLOCK);
    uint32_t now,frame;
    if (flags&FC_PROP_COUNTDOWN) {
        frame=countdown(prop,ticks);
        now=fc_get_u32(PC_MISSION_CLOCK);
    } else {
        uint32_t model=fc_get_u32(prop+PC_SHAPE_MODEL);
        now=fc_get_u32(PC_MISSION_CLOCK);
        uint32_t count=fc_get_u32(model+PC_MODEL_FEATURES)&65535;
        frame=fc_props_frame(now,count,ticks,(flags&FC_PROP_REFLECT)!=0).frame;
    }
    if (frame!=(uint32_t)(int16_t)fc_get_u16(prop+PC_SHAPE_FRAME)) {
        fc_frame_bounds(prop,frame);
        now=fc_get_u32(PC_MISSION_CLOCK);
    }
    return now;
}

static void swing_prop(uint32_t prop,uint32_t now) {
    uint32_t speed=(uint32_t)(int8_t)fc_get_u8(prop+PC_PROP_TURN_RATE);
    if (!speed) return;
    uint32_t phase=fc_props_phase(now,speed);
    if (fc_get_u8(prop+PC_PROP_FLAGS)&FC_PROP_SWING) {
        uint32_t amplitude=(uint32_t)(int16_t)fc_get_u16(prop+PC_PROP_AMPLITUDE);
        if (amplitude)
            phase=2*fc_props_offset(phase,amplitude)+(uint32_t)(int16_t)fc_get_u16(prop+PC_PROP_HEADING);
    }
    uint32_t sine=0,cosine=65536;
    if (phase) fc_sincos(phase,pc_quarter_wave(),&sine,&cosine);
    fc_set_u32(prop+28,sine);
    fc_set_u32(prop+36,cosine);
    fc_set_u32(prop+12,0u-sine);
    fc_set_u32(prop+PC_SHAPE_BASIS,cosine);
    if (fc_get_u8(prop+PC_PROP_SOUND)) prop_sound_center(prop);
}

static void visit_prop(uint32_t prop,uint32_t index,uint32_t mask) {
    if (fc_get_u8(prop+PC_PROP_FLAGS)&FC_PROP_HIDDEN) return;
    /* Stamp the cell before the mask check, including a subcell miss. */
    uint32_t cell=pc_prop_cell(fc_get_u32(PC_PROP_GRID),index);
    fc_set_u32(cell+PC_PROP_CELL_STAMP,fc_get_u32(PC_MISSION_CLOCK));
    if (!(fc_get_u16(prop+PC_PROP_SUBCELLS)&mask)) return;
    swing_prop(prop,animate_prop(prop));
    const uint32_t attributes=0;
    fc_wide_model(prop,&attributes,1);
    if (fc_get_u8(prop+PC_PROP_SOUND)) prop_sound(prop);
}

void fc_update_props(uint32_t z,uint32_t x,uint32_t fields) {
    if (!fc_get_u32(PC_PROP_GRID)) return;
    for (unsigned row=0;row<FC_VIEW_TILES;row++) {
        for (unsigned col=0;col<FC_VIEW_TILES;col++) {
            uint32_t mask=fc_get_u32(fields+pc_view_tile_offset(row,col));
            if (!mask) continue;
            uint32_t index=(x+row)*fc_get_u32(PC_PROP_COLUMNS)+col+z;
            uint32_t cell=pc_prop_cell(fc_get_u32(PC_PROP_GRID),index);
            for (uint32_t prop=fc_get_u32(cell);prop;prop=fc_get_u32(prop+PC_PROP_NEXT))
                visit_prop(prop,index,mask);
        }
    }
}

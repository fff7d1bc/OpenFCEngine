#include "vitals.h"
#include "native_playerbody.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "gameplay/combat/native_health.h"
#include "gameplay/combat/rewrite_impact_layout.h"
#include "audio/game_audio.h"
#include "platform/records.h"

void fc_clear_player_overrides(void) {
    fc_set_u16(PC_PLAYER_OVERRIDE,0);
}

void fc_reset_meter(uint32_t meter) {
    enum { METER_TEMPLATE=0x48c550 };
    for (unsigned i=0;i<PC_METER_BYTES;i+=4)
        fc_set_u32(meter+i,fc_get_u32(METER_TEMPLATE+i));
}

void fc_initialize_meter(uint32_t meter,uint32_t current,uint32_t limit) {
    FcMeter initial=fc_meter_create(current,limit);
    fc_set_u32(meter+PC_METER_LIMIT,limit);
    fc_set_u32(meter+PC_METER_CURRENT,initial.current);
    fc_set_u32(meter+PC_METER_SCALE,initial.scale);
    fc_set_u32(meter+PC_METER_THRESHOLD,initial.threshold);
    fc_set_u8(meter+PC_METER_BAND,initial.state);
}

/* Low and empty share an alarm. Even a single hit that empties the
   meter advances only one warning level on each update. */
void fc_update_meter(uint32_t player,unsigned index,uint32_t amount) {
    uint32_t meter=pc_player_meter(player,index);
    int32_t threshold=(int32_t)fc_get_u32(meter+PC_METER_THRESHOLD);
    uint32_t current=fc_meter_amount(amount);
    fc_set_u32(meter+PC_METER_CURRENT,current);
    if (fc_meter_promotes((int32_t)current,threshold)) {
        fc_set_u8(meter+PC_METER_BAND,FC_METER_HIGH);
        return;
    }
    enum FcMeterDrop transition=fc_meter_drop(fc_get_u8(meter+PC_METER_BAND),current);
    if (transition==FC_METER_UNCHANGED) return;
    fc_set_u8(meter+PC_METER_BAND,transition==FC_METER_WARN?FC_METER_LOW:FC_METER_EMPTY);
    int side=(int8_t)fc_get_u8(player+PC_PLAYER_INDEX);
    fc_sound_event(fc_get_u8(meter+PC_METER_ALARM),fc_get_u32(PC_PLAYER_ACTORS+4*side));
}

/* The effect pass consumes this flag after ordinary damage or recovery.
   A dying actor follows the separate destruction path. */
void fc_refresh_injury(uint32_t actor,int32_t previous) {
    uint16_t health=fc_get_u16(actor+PC_ACTOR_HEALTH);
    if (fc_actor_dying(health)) return;
    int16_t limit=(int16_t)fc_get_u16(actor+PC_ACTOR_MAX_HEALTH);
    enum FcHealthBand before=fc_health_band(previous,limit).band;
    enum FcHealthBand after=fc_health_band(health,limit).band;
    uint8_t selector=fc_get_u8(actor+PC_ACTOR_BANDS);
    if (fc_injury_requested(fc_get_u32(pc_impact_aggregate(selector)),before,after)) {
        uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS);
        fc_set_u32(actor+PC_ACTOR_FLAGS,flags|FC_ACTOR_INJURY_PENDING);
    }
}

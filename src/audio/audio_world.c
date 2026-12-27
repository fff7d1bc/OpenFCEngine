/* Only the game thread reads the current world and its loaded resources.
   The mixer works from the resulting levels and sample bytes. */
#include "math/rewrite_angles.h"
#include "ui/local_play.h"
#include "rendering/view/rewrite_view_layout.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "audio_world.h"
#include "game_audio.h"
#include "voice_pool.h"
#include "platform/records.h"
#include "gameplay/rewrite_session_layout.h"
#include "math/native_angles.h"
#include "math/native_integer.h"
#include "resources/game_pool.h"

FcAudioView fc_audio_current_view(void) {
    return (FcAudioView){!fc_get_u8(PC_SPLIT) && fc_get_u32(PC_PLAYER_COUNT)==2,
                         fc_get_u32(FC_LOCAL_ROLE)&1};
}

uint32_t fc_audio_player(unsigned slot) {
    return fc_get_u32(PC_PLAYER_ACTORS+4*slot);
}

uint8_t fc_audio_side(uint32_t actor) {
    return fc_get_u8(fc_get_u32(actor+PC_ACTOR_PLAYER)+PC_PLAYER_INDEX);
}

FcAudioPoint fc_audio_position(uint32_t actor) {
    return (FcAudioPoint){fc_get_u32(actor+PC_ACTOR_X),fc_get_u32(actor+PC_ACTOR_Z)};
}

uint32_t fc_audio_generation(uint32_t actor) {
    return fc_get_u32(actor+PC_ACTOR_ID);
}

uint32_t fc_audio_now(void) {
    return fc_get_u32(PC_MISSION_REAL_CLOCK);
}

uint32_t fc_audio_rotated_x(FcAudioPoint delta,uint32_t heading) {
    uint32_t sine,cosine;
    fc_sincos(heading,pc_quarter_wave(),&sine,&cosine);
    return fc_fixed_product(delta.x,cosine)-fc_fixed_product(delta.z,sine);
}

static uint32_t catalogues[2];

void fc_audio_forget_catalogues(void) {
    catalogues[0]=catalogues[1]=0;
}

void fc_audio_release_catalogues(void) {
    for (unsigned i=0;i<2;i++) {
        if (catalogues[i]) fc_pool_free(catalogues[i]);
        catalogues[i]=0;
    }
}

void fc_audio_resource(uint32_t resource) {
    if (!fc_audio_running()) return;
    uint32_t type=fc_get_u32(resource+24),data=fc_get_u32(resource),bytes=fc_get_u32(resource+32);
    if (type==0x43736864 && bytes>=4 && fc_get_u16(data)==4) {
        for (unsigned i=0;i<2;i++) {
            if (catalogues[i]) continue;
            catalogues[i]=resource;
            return;
        }
    } else if (type==0x43776176) {
        uint32_t key=fc_get_u32(resource+28);
        for (unsigned i=0;i<2;i++) {
            uint32_t book=catalogues[i];
            if (book && fc_load_wave(fc_game_pointer(fc_get_u32(book)),fc_get_u32(book+32),
                                     key,fc_game_pointer(data),bytes)) break;
        }
    }
    fc_pool_free(resource);
}

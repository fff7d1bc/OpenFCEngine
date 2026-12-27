/* Tick ordering across existing effects, removals and new births. */
#include "record_setup.h"
#include "rendering/effects/effect_pass.h"
#include "rendering/effects/effect_callbacks.h"
#include "rendering/effects/effect_links.h"
#include "rendering/effects/effect_update.h"
#include "rendering/effects/particles.h"
#include "rendering/effects/rewrite_effect_layout.h"
#include "rendering/effects/ribbon.h"
#include "rendering/effects/ring.h"
#include "rendering/effects/sprites.h"
#include "rendering/effects/strand.h"
#include "gameplay/weapons/area_pulse.h"
#include "platform/player_exit.h"
#include "platform/records.h"
#include <assert.h>
#include <stdlib.h>

enum {
    FIRST=TEST_RECORD(0x5000), SKIPPED=TEST_RECORD(0x5100), LAST=TEST_RECORD(0x5200),
    PIECES=TEST_RECORD(0x5300), REMAINING=TEST_RECORD(0x5400), RIBBON=TEST_RECORD(0x5500),
    LINK=TEST_RECORD(0x5600), HANDLER=TEST_RECORD(0x5700), ADDED=TEST_RECORD(0x5800),
    OLDER=TEST_RECORD(0x5900), NEWER=TEST_RECORD(0x5a00), DEFINITION=TEST_RECORD(0x5b00), DELTA=11
};
static unsigned stage;
static void check(unsigned expected,uint32_t elapsed) {
    assert(elapsed==DELTA && ++stage==expected);
}
_Noreturn void fc_player_fatal(const char *format,...) { (void)format;abort(); }
void fc_tick_area_weapons(uint32_t elapsed) { check(1,elapsed); }
void fc_update_effect_links(void) { check(2,DELTA); }
int fc_age_effect(uint32_t owner,uint32_t elapsed) {
    switch (owner) {
    case FIRST:
        check(3,elapsed);
        /* Iteration still visits SKIPPED. Unlinking must publish LAST. */
        fc_set_u32(FIRST+PC_FX_NEXT,LAST);
        return 1;
    case SKIPPED: check(5,elapsed);break;
    case LAST: check(6,elapsed);break;
    case PIECES: check(7,elapsed);break;
    case RIBBON: check(8,elapsed);break;
    default: abort();
    }
    return 0;
}
uint32_t fc_effect_dispatch(enum FcEffectHandler handler,FcEffectMessage message) {
    if (handler==FC_FX_SPRITE) {
        check(4,DELTA);
        assert(message.owner==FIRST && message.method==FC_FX_METHOD_RELEASE);
        assert(!fc_get_u32(FIRST+PC_FX_NEXT));
        assert(fc_get_u32(pc_fx_bucket(FC_BUCKET_SPRITE))==LAST);
    } else {
        check(18,message.argument);
        assert(handler==FC_FX_POINT && message.method==1 && message.owner==ADDED);
        fc_set_u32(PC_FX_PROXIMITY,1);
    }
    return 0;
}
void fc_update_strands(uint32_t elapsed) { check(9,elapsed); }
void fc_update_bolts(uint32_t elapsed) { check(10,elapsed); }
void fc_update_rings(uint32_t first,uint32_t elapsed) { assert(!first);check(11,elapsed); }
void fc_tick_clouds(uint32_t first,uint32_t elapsed) { assert(!first);check(12,elapsed); }
void fc_update_sprites(uint32_t first,uint32_t elapsed) { assert(first==LAST);check(13,elapsed); }
void fc_update_fragments(uint32_t first,uint32_t elapsed) {
    assert(first==PIECES);
    check(14,elapsed);
    fc_set_u32(pc_fx_bucket(FC_BUCKET_PIECES),REMAINING);
}
void fc_remove_fragments(uint32_t first) { assert(first==REMAINING);check(15,DELTA); }
void fc_tick_glows(uint32_t first,uint32_t elapsed) { assert(!first);check(16,elapsed); }
void fc_update_ribbons(uint32_t first,uint32_t elapsed) {
    assert(first==RIBBON);
    check(17,elapsed);
    fc_set_u32(pc_fx_bucket(FC_BUCKET_RIBBON),ADDED);
    fc_set_u32(ADDED+PC_FX_ATTACHMENT,LINK);
    fc_set_u32(LINK+PC_FX_LINK_HANDLER,HANDLER);
    fc_set_u32(HANDLER+4,FC_FX_POINT);
}
void fc_update_proximity(void) {
    check(19,DELTA);
    assert(fc_get_u32(PC_FX_NEWEST)==OLDER);
    fc_set_u32(PC_FX_NEWEST,NEWER);
    fc_set_u32(NEWER+PC_FX_NEXT,OLDER);
}

int main(void) {
    assert(fc_test_world_begin());
    fc_set_u32(pc_fx_bucket(FC_BUCKET_SPRITE),FIRST);
    fc_set_u32(pc_fx_bucket(FC_BUCKET_PIECES),PIECES);
    fc_set_u32(pc_fx_bucket(FC_BUCKET_RIBBON),RIBBON);
    fc_set_u32(FIRST+PC_FX_NEXT,SKIPPED);
    fc_set_u32(FIRST+PC_FX_METHOD,FC_FX_SPRITE);
    fc_set_u32(SKIPPED+PC_FX_NEXT,LAST);
    fc_set_u32(PC_FX_NEWEST,OLDER);
    fc_set_u32(OLDER+PC_FX_DEFINITION,DEFINITION);
    fc_set_u32(NEWER+PC_FX_DEFINITION,DEFINITION);
    fc_set_u8(DEFINITION+PC_FX_DEF_KIND,FC_EFFECT_SPRITE);
    fc_tick_effects(DELTA);
    assert(stage==19 && !fc_get_u32(PC_FX_NEWEST));
    assert(fc_get_u32(pc_fx_bucket(FC_BUCKET_SPRITE))==OLDER);
    assert(fc_get_u32(OLDER+PC_FX_NEXT)==NEWER && fc_get_u32(NEWER+PC_FX_NEXT)==LAST);
    fc_game_storage_end();
    return 0;
}

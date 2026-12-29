/* The list of expected destinations is independent of the dispatcher.
   The recorder checks both payloads and the full result word. */
#include <assert.h>
#include "rendering/effects/effect_callbacks.h"

static FcEffectMessage seen;
static unsigned visits;
uint32_t fc_check_effect_dispatch(uint32_t handler,FcEffectMessage message);
uint32_t fc_check_effect_target(uint32_t target,FcEffectMessage message) {
    ++visits;
    seen=message;
    return 0x80000000u|(target+1);
}

int main(void) {
    const enum FcEffectHandler targets[]={
        FC_FX_RING,FC_FX_CLOUD,FC_FX_SPRITE,
        FC_FX_FRAGMENT,FC_FX_GLOW,FC_FX_STRAND,
        FC_FX_RIBBON,FC_FX_POINT,FC_FX_CHAIN
    };
    assert(sizeof targets/sizeof *targets==9);
    unsigned count=0;
    for (unsigned i=0;i<9;i++) {
        for (unsigned op=0;op<256;op++) {
            FcEffectMessage request={op,0x51000000u+i,0x80003000u-i,UINT32_MAX-op,&op};
            uint32_t result=fc_check_effect_dispatch(targets[i],request);
            ++count;
            assert(result==(0x80000000u|(i+1)) && visits==count);
            assert(seen.method==request.method && seen.owner==request.owner);
            assert(seen.argument==request.argument && seen.extra==request.extra);
            assert(seen.overrides==request.overrides);
        }
    }
    const unsigned invalid[]={FC_FX_NONE,10,255,0x10001,UINT32_MAX};
    for (unsigned i=0;i<sizeof invalid/sizeof *invalid;i++) {
        assert(fc_check_effect_dispatch((enum FcEffectHandler)invalid[i],seen)==0);
        assert(visits==count);
    }
    return 0;
}

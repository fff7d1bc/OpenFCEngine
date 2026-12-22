/* Check channel layout and fixed-point rules without guest memory. */
#include "rendering/effects/native_genservice.h"
#include "gameplay/weapons/native_projectile.h"
#include "gameplay/combat/rewrite_impact_layout.h"
#include <assert.h>

static void injury_columns(void) {
    assert(PC_FX_INJURY_PUBLISH==0x4a13d8);
    assert(FC_IMPACT_CHANNELS==5);
    assert(fc_injury_column(3)==FC_INJURY_SKIP);
    /* Check the absolute byte selected within each aggregate. Direct
       lookup narrows the channel but compares the entire band. */
    for (unsigned i=0;i<5;i++) {
        uint32_t base=pc_impact_channel(0x8357a200u+i);
        assert(base+fc_injury_column(0)==7+4*i);
        assert(base+fc_injury_column(1)==6+4*i);
        assert(base+fc_injury_column(2)==5+4*i);
    }
    for (unsigned i=4;i<256;i++) assert(fc_injury_column(i)==FC_INJURY_LOW);
    assert(fc_injury_column(0x100)==FC_INJURY_LOW);
    assert(fc_injury_column(0x102)==FC_INJURY_LOW);
    assert(fc_injury_column(0x103)==FC_INJURY_LOW);
    assert(fc_injury_column(UINT32_MAX)==FC_INJURY_LOW);
}

int main(void) {
    injury_columns();
    const unsigned families[]={0x5d,0x59,0x5c,0x5e,0x5a,0x57,0x58};
    assert(FC_GENERATOR_HEADS==sizeof families/sizeof *families && FC_EFFECT_LAST_SLOT==7);
    for (unsigned v=0;v<=255;v++) {
        FcEffectRoute route=fc_effect_route(v);
        unsigned bucket=fc_generator_bucket(v,99);
        if (v<0x57 || v>0x5e || v==0x5b) {
            assert(bucket==99 && route.bucket==FC_BUCKET_UNKNOWN);
        } else {
            assert(bucket<FC_GENERATOR_HEADS && families[bucket]==v && route.bucket==bucket);
            assert(pc_fx_bucket(bucket)==0x4a1370+4*bucket);
        }
        enum FcEffectCheck check=v==0x5c?FC_EFFECT_INTERVAL:
                                 (v>=0x57 && v<=0x59)?FC_EFFECT_DURATION:FC_EFFECT_OTHER;
        assert(route.timing==check);
    }
    assert(fc_generator_bucket(0x5b,0x11223344)==0x11223344);
    assert(fc_generator_bucket(0x157,123)==123 && fc_effect_route(0x157).timing==FC_EFFECT_OTHER);
    assert(pc_fx_bucket(0x40000000)==0x4a1370);
    const uint32_t horizontal[]={65536,0,0},vertical[]={0,65536,0};
    FcGeneratorTables table={0};
    fc_generator_tables(&table,horizontal,65536,4,4096);
    for (unsigned i=0;i<3;i++) {
        assert(table.along[i][0]==8192*(i+1));
        assert(!table.along[i][1] && !table.along[i][2]);
    }
    for (unsigned i=0;i<5;i++) {
        assert(table.walk[0][i][2]==512-256*i);
        assert(table.walk[1][i][1]==512-256*i);
        assert(!table.walk[0][i][1] && !table.walk[1][i][2]);
    }
    fc_generator_tables(&table,vertical,65536,4,-128);
    assert(table.transverse[2]==65536);
    assert(table.walk[0][0][2]==16);
    assert(table.walk[0][4][2]==0u-16);
    assert(fc_generator_jitter(0,511,4096)==496);
    assert(fc_generator_jitter(0,0u-17,2048)==0u-16);
    assert(fc_generator_jitter(0xffffffffu,17,4096)==16);
    assert(fc_generator_jitter(0x80000000u,0,4096)==0);
    assert(fc_generator_speed(255,4096)==15);
    assert(fc_generator_speed(0u-1,4096)==0u-1);
    assert(fc_generator_speed(32,0u-1024)==0u-1);
    return 0;
}

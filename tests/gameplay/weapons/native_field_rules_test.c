/* Class 7 and class 15 rules, independent of PC images and the call adapter. */
#include "gameplay/weapons/native_field.h"
#include <assert.h>
#include <string.h>

static void requests(void) {
    assert(fc_projectile_number(17,1)==0x8011);
    assert(fc_projectile_number(17,18)==0xc011);
    assert(fc_projectile_number(0x4011,7)==0xc011); /* retain source tags */
    assert(fc_shot_initial_speed(32,0)==512);
    assert(fc_shot_initial_speed(32,1)==64);
    assert(fc_shot_initial_speed(32,0xffff)==64);
    for (unsigned draw=0;draw<64;draw++) {
        assert(fc_mine_initial_countdown(draw,64)==64+draw%32);
        assert(fc_mine_initial_countdown(draw,0u-64)==0u-64-draw%32);
    }
    assert(fc_mine_initial_countdown(31,300)==445);
    assert(fc_mine_initial_countdown(31,0u-300)==0u-445);
}

static void vertical_motion(void) {
    assert(FC_FIELD_STEP==218);
    assert(fc_field_tick(299,1)==0);
    assert(fc_field_tick(0u-299,1)==0);
    assert(fc_field_tick(0u-301,1)==UINT32_MAX);
    assert(fc_field_tick(0x40000000u,3)==0u-3579139);
    assert(fc_field_tick(0x80000000u,2)==0);

    FcSplitFall fall=fc_split_fall(2,300,2);
    assert(fall.vertical==0 && !fall.crossed);
    fall=fc_split_fall(0,300,1);
    assert(fall.vertical==UINT32_MAX && fall.crossed);
    fall=fc_split_fall(2,300,3);
    assert(fall.vertical==UINT32_MAX && fall.crossed);
    assert(!fc_split_fall(UINT32_MAX,300,1).crossed);
    assert(!fc_split_fall(1,0u-300,3).crossed);
    assert(fc_mine_fall(2,300,3)==0);
    assert(fc_mine_fall(0,300,1)==UINT32_MAX);
    assert(fc_mine_fall(0u-2,300,3)==0u-5);
    assert(fc_mine_fall(2,0u-300,3)==5);

    assert(fc_field_bounce(7,1)==0u-4);
    assert(fc_field_bounce(0u-7,1)==4);
    assert(fc_field_bounce(7,0)==6);
    assert(fc_field_bounce(0u-7,0)==0u-6);
    assert(fc_field_bounce(0x40000000u,0)==0xf8000000u);
    assert(fc_field_bounce(0x80000000u,1)==0xf0000000u);
}

typedef struct {
    unsigned success,attempt,draws;
    char log[32];
    unsigned used;
} SplitLog;

static void record(SplitLog *s,char event) {
    assert(s->used<sizeof s->log && s->attempt<4);
    s->log[s->used++]=event;
}

static int clone_shell(void *context) {
    SplitLog *s=context;
    record(s,'A');
    return s->success&(1u<<s->attempt);
}

static void scatter(void *context,enum FcFieldAxis axis) {
    SplitLog *s=context;
    assert((unsigned)axis<3);
    record(s,"XYZ"[axis]);
    ++s->draws;
}

static void effect(void *context) { record(context,'E'); }
static void advance(void *context) {
    SplitLog *s=context;
    record(s,'+');
    ++s->attempt;
}

static void split(void) {
    /* Script every allocation mask. Each success visits the three
       draw sites before the effect check, every slot advances once. */
    for (unsigned mask=0;mask<16;mask++) {
        SplitLog s={.success=mask};
        FcSplitBurst burst={&s,clone_shell,scatter,effect,advance};
        fc_split_children(&burst);
        char expected[32]="";
        unsigned draws=0;
        for (unsigned i=0;i<4;i++) {
            int ok=mask&(1u<<i);
            strcat(expected,ok?"AXYZE+":"A+");
            if (ok) draws+=3;
        }
        assert(s.attempt==4 && s.draws==draws);
        assert(s.used==strlen(expected) && !memcmp(s.log,expected,s.used));
    }

    /* The low two lane bits select the signs. The band is supplied
       separately and can change between draws. */
    const int32_t first[][2]={{-16384,-16384},{0,-16384},{-16384,0},{0,0}};
    for (unsigned lane=0;lane<4;lane++) {
        for (unsigned j=0;j<2;j++) {
            enum FcFieldAxis axis=j?FC_FIELD_Z:FC_FIELD_X;
            FcSplitSide lo=fc_split_side(axis,lane,0xffffc000u);
            FcSplitSide hi=fc_split_side(axis,lane+4,UINT32_MAX);
            assert(lo.sample==0 && hi.sample==16383);
            assert((int32_t)lo.center==first[lane][j]+8192 && hi.center==lo.center);
            assert((int32_t)lo.delta==first[lane][j]);
            assert((int32_t)hi.delta==first[lane][j]+16383);
        }
        assert(fc_split_drop(8192*lane,0x2000)==8192*lane);
        assert(fc_split_drop(8192*lane,UINT32_MAX)==8192*lane+8191);
    }
    assert(fc_split_drop(UINT32_MAX,2)==1);
}

static void proximity(void) {
    assert(fc_field_small(65535,65536));
    assert(!fc_field_small(65536,65536));
    assert(!fc_field_small(0u-65536,65536));
    /* Host rule only. Wrapped abs(INT32_MIN) remains negative under
       the signed comparison. The neighboring value fails this gate. */
    assert(fc_field_small((uint32_t)INT32_MIN,65536));
    assert(!fc_field_small((uint32_t)INT32_MIN+1,65536));

    FcMineSensor r=fc_mine_sensor(1024);
    assert(r.diameter==2048 && r.square==256);
    FcFieldRange hit=fc_field_range(32767,0,0,r.diameter,r.square,1024);
    assert(hit.inside && hit.distance==1023 && hit.limit==1024);
    assert(!fc_field_range(32768,0,0,2048,256,1024).inside);
    assert(!fc_field_range(0,0,0u-32767,2048,256,1024).inside);
    assert(fc_field_range(720,720,720,2048,256,1024).distance==0);
    r=fc_mine_sensor(-1024);
    assert(r.diameter==0u-2048 && r.square==256);
    assert(!fc_field_range(0,0,0,r.diameter,r.square,1024).inside);
}

typedef struct { uint32_t speed[3]; unsigned count; } Floor;
static uint32_t velocity(void *context,enum FcFieldAxis axis) {
    static const enum FcFieldAxis order[]={FC_FIELD_Y,FC_FIELD_X,FC_FIELD_Z};
    Floor *floor=context;
    assert(floor->count<3 && axis==order[floor->count]);
    ++floor->count;
    return floor->speed[axis];
}

static void landing(void) {
    /* Both signs at the threshold bounce. Stop reading at the first
       rejection. The first four samples pass, including the wrapped one. */
    const uint32_t samples[]={0,6143,0u-6143,(uint32_t)INT32_MIN,6144,0u-6144,INT32_MAX};
    for (unsigned x=0;x<7;x++) for (unsigned y=0;y<7;y++) for (unsigned z=0;z<7;z++) {
        Floor floor={{samples[x],samples[y],samples[z]},0};
        FcMineLanding result=fc_mine_landing(&floor,velocity);
        assert(floor.count==(y>=4?1u:x>=4?2u:3u));
        assert(result.vertical==samples[y]);
        assert(result.settle==(x<4 && y<4 && z<4));
    }
}

static void lifecycle(void) {
    for (unsigned flags=0;flags<256;flags++) {
        enum FcMineMotion expected=flags&1?FC_MINE_WAIT:flags&2?FC_MINE_SPIN:FC_MINE_TRAVEL;
        assert(fc_mine_motion(flags)==expected);
        FcMineTrigger trigger=fc_mine_trigger(flags);
        assert(trigger.state==((flags&0xfc)|2));
        assert(trigger.remaining==300 && trigger.vertical==0u-32768 && trigger.gravity==32768);
        assert(fc_mine_motion(trigger.state)==FC_MINE_SPIN);
    }
    assert(!fc_mine_countdown(300,299,0).expired);
    assert(fc_mine_countdown(300,300,0).expired);
    FcMineTimer timer=fc_mine_countdown(300,301,0);
    assert(timer.remaining==UINT32_MAX && timer.expired);
    assert(fc_mine_countdown(9,5,4).expired);
    assert(!fc_mine_countdown(9,5,3).expired);
    timer=fc_mine_countdown((uint32_t)INT32_MIN,1,0);
    assert(timer.remaining==INT32_MAX && !timer.expired);
}

int main(void) {
    requests();
    vertical_motion();
    split();
    proximity();
    landing();
    lifecycle();
    return 0;
}

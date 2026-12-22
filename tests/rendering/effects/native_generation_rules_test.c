/* Fragment selection, placement and motion with ordinary arrays and scripted draws. */
#include "rendering/effects/native_generation.h"
#include <assert.h>
#include <string.h>

#define LENGTH(a) (sizeof (a)/sizeof (a)[0])

/* Reference arithmetic uses division and remainder. Interpret the
   wrapped value explicitly, including the minimum signed word. */
static int64_t signed32(uint32_t value) {
    return value<=INT32_MAX?value:(int64_t)value-INT64_C(4294967296);
}
static int64_t down(int64_t value,int divisor) {
    return value/divisor-(value%divisor<0);
}

static void admission(void) {
    for (unsigned flags=0;flags<=255;flags++) {
        enum FcFragmentPath path=flags&8?FC_FRAGMENT_WHOLE:
                                 flags&16?FC_FRAGMENT_COMPONENTS:FC_FRAGMENT_FACES;
        assert(fc_fragment_path(flags)==path);
        for (int n=0;n<=256;n++) {
            int bounded=flags>0 && flags<128;
            unsigned demand=bounded && n>(int)flags?flags:(unsigned)n;
            FcFragmentRequest r=fc_fragment_request(n,(int8_t)flags);
            assert(r.count==demand && r.bounded==bounded);
            const unsigned active[]={0,1,73,198,199,200,201};
            for (unsigned i=0;i<LENGTH(active);i++) {
                unsigned live=active[i];
                int remaining=200-(int)live;
                int limited=remaining<(int)demand;
                int allowed=limited?remaining:(int)demand;
                FcFragmentBudget b=fc_fragment_budget(r.count,live);
                assert(b.clipped==limited && b.allowed==(uint32_t)allowed);
                assert(b.total==demand+live);
                assert(fc_fragment_quantity(b.allowed,0)==(uint32_t)allowed);
                assert(fc_fragment_quantity(b.allowed,1)==(uint32_t)down(allowed,2));
                assert(fc_fragment_quantity(b.allowed,257)==(uint32_t)allowed);
            }
        }
    }
    const uint32_t values[]={0,1,199,200,201,INT32_MAX,0x80000000u,UINT32_MAX};
    for (unsigned i=0;i<LENGTH(values);i++) {
        uint32_t count=values[i];
        FcFragmentRequest r=fc_fragment_request(count,7);
        assert(r.count==(signed32(count)>7?7:count));
        for (unsigned j=0;j<LENGTH(values);j++) {
            uint32_t live=values[j],total=(uint32_t)((uint64_t)count+live);
            FcFragmentBudget b=fc_fragment_budget(count,live);
            assert(b.total==total && b.clipped==(signed32(total)>200));
            assert(b.allowed==(b.clipped?200-live:count));
        }
    }
}

static void inheritance(void) {
    const uint32_t directions[]={0,1,15,16,17,0xfffffff1,0xfffffff0,0xffffffef,
                                0x7ffffff0,INT32_MAX,0x80000000u,0x80000001u};
    for (unsigned m=0;m<65536;m++) {
        uint32_t scaled=(m*8)%65536;
        assert(fc_fragment_scale(0xf9ff,m)==scaled);
        assert(fc_fragment_scale(0x200,m)==0);
        assert(fc_fragment_scale(0x400,m)==0u-scaled);
        assert(fc_fragment_scale(0x600,m)==0);
        int scale=m<32768?(int)m:(int)m-65536;
        for (unsigned i=0;i<LENGTH(directions);i++) {
            int64_t units=down(signed32(directions[i]),16);
            uint32_t product=(uint32_t)(units*scale);
            FcEffectAxis axis=fc_effect_axis(directions[i],scale);
            assert(fc_piece_from_world(directions[i])==(uint32_t)units);
            assert(axis.value==(uint32_t)down(signed32(product),256));
            assert(axis.carry==(product/128)%2);
        }
    }
}

typedef struct { uint16_t first,second; uint32_t random; unsigned stage; } Lifetime;

static uint16_t duration(void *context) {
    Lifetime *t=context;
    assert(t->stage==0 || t->stage==2);
    return t->stage++?t->second:t->first;
}
static uint32_t extra(void *context,uint16_t initial) {
    Lifetime *t=context;
    assert(initial && initial==t->first && t->stage==1);
    ++t->stage;
    return t->random;
}

static void lifetime(void) {
    const FcFragmentClock clock={duration,extra};
    Lifetime zero={0,555,255,0};
    FcFragmentTime disabled=fc_fragment_time(&clock,&zero);
    assert(!disabled.ticks && !disabled.carry && zero.stage==1);
    for (unsigned ticks=0;ticks<65536;ticks++) {
        const unsigned draws[]={0,1,127,254,255,256,0xffff0080u,UINT32_MAX};
        for (unsigned i=0;i<LENGTH(draws);i++) {
            Lifetime t={ticks==1?2:1,ticks,draws[i],0};
            unsigned expected=ticks+draws[i]%256;
            FcFragmentTime result=fc_fragment_time(&clock,&t);
            assert(result.ticks==expected%65536 && result.carry==expected/65536);
            assert(t.stage==3);
        }
    }
}

/* A landing disables the acceleration lane before the caller handles
   the count and command mask. A settled piece performs only one read. */
static int16_t lanes[11],ground;
static unsigned log_entries[32],used;
enum { FLOOR_READ=11, WRITE=16 };
static void record(unsigned event) {
    assert(used<LENGTH(log_entries));
    log_entries[used++]=event;
}
static int16_t piece_read(uint32_t piece,enum FcPieceLane lane) {
    assert(piece==7 && (unsigned)lane<LENGTH(lanes));
    record(lane);
    return lanes[lane];
}
static void piece_write(uint32_t piece,enum FcPieceLane lane,uint16_t value) {
    assert(piece==7 && (unsigned)lane<LENGTH(lanes));
    record(WRITE+lane);
    lanes[lane]=(int16_t)value;
}
static int16_t floor_read(uint32_t owner) {
    assert(owner==42);
    record(FLOOR_READ);
    return ground;
}
static uint32_t delta(int16_t speed,uint32_t elapsed,int divisor) {
    uint32_t product=(uint32_t)((int64_t)speed*elapsed);
    return (uint32_t)down(signed32(product),divisor);
}

static void movement(void) {
    static const unsigned expected[]={
        FC_PIECE_GRAVITY,FC_PIECE_Y,FLOOR_READ,
        FC_PIECE_GRAVITY,FC_PIECE_VX,FC_PIECE_VY,WRITE+FC_PIECE_VY,
        FC_PIECE_VY,FC_PIECE_YAW_RATE,FC_PIECE_X,WRITE+FC_PIECE_X,
        FC_PIECE_VZ,FC_PIECE_Y,WRITE+FC_PIECE_Y,FC_PIECE_PITCH_RATE,
        FC_PIECE_Z,WRITE+FC_PIECE_Z,FC_PIECE_YAW,WRITE+FC_PIECE_YAW,
        FC_PIECE_PITCH,WRITE+FC_PIECE_PITCH
    };
    const FcPieceFields io={piece_read,piece_write,floor_read};
    const int16_t rates[]={INT16_MIN,-257,-1,0,1,255,INT16_MAX};
    const uint32_t steps[]={0,1,63,64,255,256,257,65537,INT32_MAX,0x80000000u,UINT32_MAX};
    for (unsigned i=0;i<LENGTH(rates);i++)
    for (unsigned j=0;j<LENGTH(rates);j++)
    for (unsigned k=0;k<LENGTH(steps);k++)
    for (int side=-1;side<=1;side++) {
        uint32_t elapsed=steps[k];
        ground=rates[j];
        int16_t y=(int16_t)(ground+side);
        int16_t original[]={32760,y,-32760,-1234,rates[j],4567,32767,0,rates[i],-128,127};
        memcpy(lanes,original,sizeof lanes);
        used=0;
        FcPieceStep out=fc_piece_step(&io,42,7,elapsed);
        if (!rates[i]) {
            assert(out.state==FC_PIECE_IDLE && used==1 && log_entries[0]==FC_PIECE_GRAVITY);
        } else if (y<ground) {
            assert(out.state==FC_PIECE_LANDED && out.height==y && out.floor==ground);
            assert(used==4 && !memcmp(log_entries,expected,3*sizeof *expected));
            assert(log_entries[3]==WRITE+FC_PIECE_GRAVITY);
            original[8]=0;
        } else {
            assert(out.state==FC_PIECE_MOVING && used==LENGTH(expected));
            assert(!memcmp(log_entries,expected,sizeof expected));
            original[4]=(int16_t)(original[4]+delta(original[8],elapsed,256));
            for (unsigned axis=0;axis<3;axis++)
                original[axis]=(int16_t)(original[axis]+delta(original[3+axis],elapsed,256));
            assert(out.pitch==delta(-128,elapsed,64) && out.yaw==delta(127,elapsed,64));
            original[6]=(int16_t)(original[6]+out.pitch);
            original[7]=(int16_t)(original[7]+out.yaw);
        }
        assert(!memcmp(lanes,original,sizeof lanes));
    }
}

static void masks(void) {
    for (unsigned count=0;count<=256;count++) {
        FcFragmentMask layout=fc_fragment_mask(count);
        unsigned full=count/32,tail=count%32;
        uint32_t expected=0;
        for (unsigned i=0;i<(tail?tail:32);i++) expected=expected/2+0x80000000u;
        assert(layout.full_words==full && layout.tail==expected);
        assert(layout.shift==32-tail && layout.empty_words==(full<8?7-full:0));
    }
    for (unsigned i=0;i<256;i++) {
        FcFragmentBit bit=fc_fragment_bit(i);
        assert(bit.word==i/32 && bit.shift==31-i%32);
        assert(bit.mask==(0x80000000u>>(i%32)));
    }
}

/* The independent reference uses one flag per command. Check the word of
   every read, including collisions, and the remaining count at each draw. */
typedef struct {
    uint32_t words[9],draw;
    uint8_t used[256];
    unsigned commands,expected,remaining,probes;
    int repeat;
} Selection;

static unsigned candidate(uint32_t draw,unsigned commands) {
    unsigned index=draw%256;
    while (index>=commands) index/=2;
    return index;
}

static uint32_t available(void *context,FcFragmentCursor cursor,uint32_t word) {
    Selection *s=context;
    ++s->probes;
    assert(s->remaining && s->probes<=s->commands);
    assert(cursor.index==s->expected && cursor.remaining==s->remaining);
    assert(word==s->expected/32);
    if (s->used[s->expected]) s->expected=(s->expected+1)%s->commands;
    return s->words[word];
}

static uint32_t commit(void *context,FcFragmentBit bit,uint32_t unpicked) {
    Selection *s=context;
    unsigned i=s->expected;
    assert(s->probes && !s->used[i] && bit.word==i/32);
    assert(bit.mask==(0x80000000u>>(i%32)));
    assert(unpicked==s->words[i/32]-bit.mask);
    s->words[i/32]=unpicked;
    s->used[i]=1;
    --s->remaining;
    s->probes=0;
    if (!s->repeat) s->draw=s->draw*1664525u+1013904223u;
    s->expected=candidate(s->draw,s->commands);
    return s->draw;
}

static void sample(unsigned commands,unsigned request,int repeat) {
    int include=fc_fragment_include(commands,request);
    assert(include==(request<=commands-request));
    Selection s={.commands=commands,.remaining=include?request:commands-request,
                 .repeat=repeat,.draw=repeat?commands-1:0x5a5a00ffu};
    s.expected=candidate(s.draw,commands);
    FcFragmentMask mask=fc_fragment_mask(commands);
    for (unsigned i=0;i<mask.full_words;i++) s.words[i]=UINT32_MAX;
    s.words[mask.full_words]=mask.tail;
    FcFragmentSampler sampler={&s,available,commit};
    FcFragmentCursor end=fc_fragment_sample(commands,request,include,s.draw,&sampler);
    assert(!s.remaining && !s.probes && !end.remaining && end.index==s.expected);
    unsigned selected=0;
    for (unsigned i=0;i<commands;i++) {
        int free_bit=(s.words[i/32]&(0x80000000u>>(i%32)))!=0;
        assert(free_bit==!s.used[i]);
        selected+=include?s.used[i]:free_bit;
    }
    assert(selected==request);
    if (!(commands%32)) assert(s.words[commands/32]==UINT32_MAX);
}

static void sampling(void) {
    for (unsigned n=1;n<=256;n++)
        for (unsigned request=0;request<=n;request++) sample(n,request,0);
    /* Repeatedly drawing the last index forces a wrap on the second
       pick and repeated probes across word boundaries thereafter. */
    const unsigned counts[]={5,31,32,33,64,127,200,255,256};
    for (unsigned i=0;i<sizeof counts/sizeof *counts;i++) {
        unsigned n=counts[i];
        sample(n,n/2,1);
        sample(n,n/2+1,1);
    }
}

static void quotas(void) {
    for (int limit=0;limit<256;limit++) {
        for (int mode=0;mode<3;mode++) {
            int count=limit==255?19:limit>=128?limit-256:limit;
            if (mode==1) count=count/2-(count%2<0);
            uint32_t quota=fc_fragment_attachment_limit(limit,19,mode);
            assert(quota==(uint32_t)count);
            for (int ordinal=0;ordinal<=200;ordinal++)
                assert(fc_fragment_in_quota(ordinal,quota)==(ordinal<count));
        }
    }
}

static void faces(void) {
    for (unsigned word=0;word<65536;word++) {
        unsigned shape=word/256%16;
        for (unsigned attached=0;attached<=1;attached++) {
            uint8_t kind=fc_fragment_kind(0xabcd0000u|word,attached);
            assert(kind==shape+128*attached);
            FcFragmentFace face=fc_fragment_face(kind);
            assert(face.corners==shape);
            assert(face.supported==(shape==3 || shape==4));
            if (face.supported) assert(face.fourth==(shape==3?0:3));
        }
    }
    /* A high attachment bit is stripped. Other high bits in the live
       piece byte must not turn a changed shape back into a triangle. */
    assert(fc_fragment_face(0x93).corners==19 && !fc_fragment_face(0x93).supported);
    for (unsigned i=0;i<65536;i++) {
        int sum=i<32768?(int)i:(int)i-65536;
        int quarter=sum/4-(sum%4<0);
        FcPieceCenter center=fc_fragment_center(i,i+65536,i+131072);
        assert(center.x==(uint32_t)quarter && center.y==center.x && center.z==center.x);
    }
    FcPieceCenter center=fc_fragment_center(14,0x8000,0x1ffff);
    assert(center.x==3 && center.y==(uint32_t)-8192 && center.z==UINT32_MAX);
}

int main(void) {
    admission();
    inheritance();
    lifetime();
    movement();
    masks();
    sampling();
    quotas();
    faces();
    return 0;
}

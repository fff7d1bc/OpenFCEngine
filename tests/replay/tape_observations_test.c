/* Compile with profile.c. Synthetic guest reads, a controlled clock and
   the actual v1 playback decisions. No file worker or game data needed. */
#include <assert.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define FC_TAPE_VALIDATE_ONLY 1
#include "replay/tape_io.h"
#include "gameplay/rewrite_session_layout.h"

static tape_reader reader;
static struct { int thread; } writer;
static unsigned tape_tick,phase,head,pattern,clock_time,recorded;
static char events[12000];
static unsigned used;
static void event(char letter){
    assert(used+1<sizeof events);
    events[used++]=letter;
    events[used]=0;
}
static void expect(const char *text){
    if(strcmp(events,text)){
        fprintf(stderr,"head=%u mask=%x events=%s expected=%s\n",head,pattern,events,text);
        abort();
    }
    used=0;
    events[0]=0;
}
static jmp_buf stopped;
static const char *failure;
static _Noreturn void hle_fatal(const char *format,...){
    char text[96];
    va_list ap;
    va_start(ap,format);
    vsnprintf(text,sizeof text,format,ap);
    va_end(ap);
    assert(failure && !strcmp(text,failure));
    longjmp(stopped,1);
}
#define REJECT(message,call) do { \
    failure=message; \
    if(!setjmp(stopped)){call;assert(0);} \
    failure=NULL; \
} while(0)

static unsigned primary,secondary,rng_reads;
static uint32_t MEM32(uint32_t address){
    if(address==0x511fb8){event('P');return phase;}
    if(address==0x4a0334){event('H');return head;}
    if(address>=0x4a03f0 && address<0x4a0400){
        assert(!(address%4));
        unsigned slot=(address-0x4a03f0)/4;
        event((char)('0'+slot));
        return pattern&(1u<<slot)?0x80000000u+slot:0;
    }
    /* Each counter is read once, followed by its twenty observed words. */
    unsigned at=rng_reads++;
    assert(at<42);
    if(!at){assert(address==0x50e36c);return secondary;}
    if(at==21){assert(address==0x50e370);return primary;}
    unsigned i=at%21-1;
    assert(address==(at<21?0x4a2b08u:0x4a2ab8u)+4*i);
    return at<21?0x80000000u+17*i:0x10203040u+31*i;
}
static unsigned SDL_GetTicks(void){event('T');return clock_time;}
static void tape_row(char kind,const char *format,...){
    assert(kind=='B' && !strcmp(format,"blocks=%u"));
    va_list ap;
    va_start(ap,format);
    recorded=va_arg(ap,unsigned);
    va_end(ap);
    event('R');
}
#include "replay/tape_observations.h"

static void prepare(unsigned start,unsigned ready,unsigned want){
    reader=(tape_reader){.file=stdin,.started=1,.batch_count=1,.batches={want}};
    writer.thread=0;
    tape_tick=recorded=0;
    phase=FC_PHASE_LOADING;
    clock_time=100;
    head=start;
    pattern=ready;
    used=0;
    events[0]=0;
}
static void matrix(void){
    /* Each column is a physical occupancy mask. Count only the uninterrupted
       prefix starting at the head, independently of the reader's ring math. */
    static const unsigned prefix[4][16]={
        {0,1,0,2,0,1,0,3,0,1,0,2,0,1,0,4},
        {0,0,1,1,0,0,2,2,0,0,1,1,0,0,3,4},
        {0,0,0,0,1,1,1,1,0,0,0,0,2,3,2,4},
        {0,0,0,0,0,0,0,0,1,2,1,3,1,2,1,4}
    };
    for(unsigned h=0;h<4;h++)for(unsigned mask=0;mask<16;mask++)for(unsigned want=1;want<=4;want++){
        prepare(h,mask,want);
        unsigned ready=prefix[h][mask],take=ready>=want?want:0;
        int hold=ready && !take;
        unsigned limit=fc_load_limit();
        if(limit!=take){
            fprintf(stderr,"head=%u mask=%x want=%u limit=%u expected=%u\n",h,mask,want,limit,take);
            abort();
        }
        assert(!reader.batch_index && reader.held==(unsigned)hold);
        assert(reader.batch_wait==(hold?clock_time:0));
        char trace[16];
        snprintf(trace,sizeof trace,"PH%.*s%s",(int)(ready==4?4:ready+1),
                 &"0123012"[h],hold?"TT":"");
        expect(trace);
        fc_load_taken(take);
        assert(reader.batch_index==!!take && recorded==take);
        expect(take?"PR":"");
    }
    puts("PASS 256 loading limits, ordered guest reads and delivered batches");
}

static void boundaries(void){
    prepare(3,8,2);
    clock_time=UINT32_MAX-900;
    assert(!fc_load_limit() && reader.batch_wait==clock_time);
    expect("PH30TT");
    clock_time+=2000;
    assert(!fc_load_limit() && reader.held==2);
    expect("PH30T");
    ++clock_time;
    REJECT("replay load batch stalled at 0",fc_load_limit());
    expect("PH30T");
    assert(reader.held==2);
    pattern=1; /* An empty head preserves the timer without checking it. */
    assert(!fc_load_limit() && reader.batch_wait==UINT32_MAX-900);
    expect("PH3");
    pattern=9;
    assert(fc_load_limit()==2 && !reader.batch_wait && reader.held==2);
    expect("PH301");
    fc_load_taken(2);
    expect("PR");
    pattern=0;
    assert(!fc_load_limit());
    expect("PH3");
    pattern=8;
    REJECT("unexpected replay load batch",fc_load_limit());
    expect("PH30");
    REJECT("replay load batch mismatch",fc_load_taken(1));
    expect("P");
    assert(reader.batch_index==1);

    prepare(4,15,2);
    REJECT("invalid loading ring index",fc_load_limit());
    expect("PH");
    head=UINT32_MAX;
    REJECT("invalid loading ring index",fc_load_limit());
    expect("PH");
    REJECT("replay load batch mismatch",fc_load_taken(1));
    assert(reader.batch_index==1 && !recorded);
    expect("P");

    prepare(1,2,1);
    reader.batch_count=2;
    reader.batches[1]=2;
    assert(fc_load_limit()==1);
    fc_load_taken(1);
    expect("PH12PR");
    head=2;
    pattern=4;
    clock_time=0; /* The initial zero also means no timer yet. */
    assert(!fc_load_limit() && !reader.batch_wait);
    expect("PH23TT");
    clock_time=5;
    assert(!fc_load_limit() && reader.batch_wait==5 && reader.held==2);
    expect("PH23TT");
    clock_time+=2001;
    REJECT("replay load batch stalled at 1",fc_load_limit());
    expect("PH23T");
    pattern=12;
    assert(fc_load_limit()==2 && !reader.batch_wait);
    fc_load_taken(2);
    assert(reader.batch_index==2 && recorded==2);
    expect("PH230PR");

    prepare(0,15,1);
    reader.batch_count=0; /* Legacy recordings lack batch observations. */
    assert(fc_load_limit()==4);
    fc_load_taken(3);
    expect("P");
    assert(!recorded && !reader.batch_index);
    reader.file=NULL;
    writer.thread=1;
    assert(fc_load_limit()==4);
    fc_load_taken(3);
    assert(recorded==3);
    expect("PR");

    prepare(0,15,1);
    reader.started=0;
    assert(fc_load_limit()==4);
    reader.started=reader.finished=1;
    assert(fc_load_limit()==4);
    reader.finished=0;
    tape_tick=1;
    assert(fc_load_limit()==4);
    expect("");
    tape_tick=0;
    phase=FC_PHASE_PLAY;
    assert(fc_load_limit()==4);
    fc_load_taken(1);
    expect("PP");
    assert(!recorded && !reader.batch_index);
    puts("PASS timeout, clock wrap, empty head, completion, invalid inputs and legacy loading");
}

static void random_checks(void){
    /* The v1 observations pair primary words with the secondary counter
       and vice versa. Distinct counters expose either accidental exchange. */
    static const uint32_t vectors[][4]={
        {3,17,0x4d5f4bcd,0x26eddb4b}, {17,3,0x2d1343a7,0x9727d559},
        {20,0,0x18436c00,0xdb53e3d8}, {0,20,0x61724cf4,0x175c63cc}
    };
    for(unsigned i=0;i<sizeof vectors/sizeof *vectors;i++){
        uint32_t first,second;
        primary=vectors[i][0];
        secondary=vectors[i][1];
        rng_reads=0;
        tape_v1_rng(&first,&second);
        assert(rng_reads==42 && first==vectors[i][2] && second==vectors[i][3]);
    }
    puts("PASS four v1 random stream observations with unequal counters");
}

int main(void){
    matrix();
    boundaries();
    random_checks();
    return 0;
}

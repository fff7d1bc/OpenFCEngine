/* Admission, spill, retry and broadcast with mutable recipients. */
#include <assert.h>
#include <string.h>
#include "gameplay/scripts/native_messages.h"

static unsigned vacancy_reads;
static uint8_t command(uint32_t occupied,unsigned i) {
    assert(i==vacancy_reads++ && i<4);
    return occupied&(1u<<i)?0xfe:0;
}

static void admission(void) {
    assert(FC_INBOX_SIZE==4 && FC_RETRY_SLOTS==16 && FC_RETRY_PERIOD==600);
    for (unsigned i=0;i<256;i++) {
        int ignores=i==2 || i==3 || i==4 || i==7 || i==15 || i==23;
        FcMessagePolicy p=fc_message_policy(i);
        assert(p==(ignores?FC_ACCEPT_SILENTLY:i==18 || i==21?FC_LIMIT_COMMANDS:FC_USE_INBOX));
    }
    for (unsigned code=0;code<=UINT16_MAX;code++) {
        assert(fc_message_allowed(code)==((code>=60 && code<=69) || code==100 || code==101));
        FcMessageRoute by_number=code==105?FC_SPECIAL_105:code==124?FC_SPECIAL_124:
                             code==126?FC_SPECIAL_126:FC_LIST;
        assert(fc_message_route(FC_SELECT_NUMBER,code)==by_number);
        assert(fc_message_route(FC_SELECT_GROUP,code)==FC_LIST);
        assert(fc_message_route(FC_SELECT_TEAM,code)==FC_LIST);
    }
    assert(!fc_message_allowed(0xffff003cu));
    for (unsigned mask=0;mask<=UINT16_MAX;mask++) {
        unsigned first=0;
        while (mask&(1u<<first)) first++;
        if (mask<16) {
            uint8_t initial=0x5a;
            vacancy_reads=0;
            assert(fc_first_vacancy(mask,command,&initial)==first);
            assert(initial==(mask&1?0xfe:0));
            assert(vacancy_reads==(first==4?4:first+1));
        }
        uint32_t occupied=mask|0x90000000u;
        FcRetryReservation r=fc_reserve_message(occupied);
        assert(r.slot==first);
        assert(r.occupied==occupied+(first<16?(1u<<first):0));
        if (first<16) assert(fc_retire_message(r.occupied,first)==occupied);
    }
}

static struct {
    uint16_t left[16];
    uint32_t mask, snapshot;
    int modify;
    char history[16][16];
    unsigned events[16];
} queue;

static void note(unsigned i,char c) {
    assert(i<16 && queue.events[i]<15);
    queue.history[i][queue.events[i]++]=c;
}
static uint16_t timer(unsigned i) {
    note(i,'t');
    return queue.left[i];
}
static void set_timer(unsigned i,uint16_t value,int renewed) {
    note(i,renewed?'R':'T');
    queue.left[i]=value;
}
static uint32_t owner(unsigned i) {
    note(i,'o');
    if (queue.modify && !i) queue.left[i]=9;
    return 100+i;
}
static int same_actor(unsigned i,uint32_t actor) {
    note(i,'i');
    assert(actor==100+i);
    return i!=1;
}
static int retry(void *ctx,unsigned i,uint32_t pending) {
    assert(ctx==&queue && pending==(queue.snapshot>>i));
    note(i,'r');
    if (queue.modify && !i) {
        queue.left[1]=7;
        queue.mask=queue.mask^1u^4u;
    }
    return i!=5;
}
static void retire(unsigned i,int delivered) {
    note(i,delivered?'+':'-');
    queue.mask=fc_retire_message(queue.mask,i);
}

static void service(uint16_t elapsed) {
    FcMessageQueue ops={&queue,timer,set_timer,owner,same_actor,retry,retire};
    queue.snapshot=queue.mask;
    fc_service_messages(&ops,queue.snapshot,elapsed);
}
static void retries(void) {
    /* The original pending bits select slots. Timers, actor identity and
       the mask toggled on retirement remain live across callbacks. */
    queue.mask=0x8000002bu;
    queue.modify=1;
    queue.left[0]=10;
    queue.left[1]=20;
    queue.left[3]=11;
    queue.left[5]=1;
    service(10);
    assert(!strcmp(queue.history[0],"tTtotRir+") && queue.left[0]==609);
    assert(!strcmp(queue.history[1],"tTtotRi-") && queue.left[1]==597);
    assert(!queue.events[2]);
    assert(!strcmp(queue.history[3],"tTt") && queue.left[3]==1);
    assert(!strcmp(queue.history[5],"tTtotRir") && queue.left[5]==591);
    assert(queue.mask==0x8000002du);
    for (uint32_t n=0;n<=UINT16_MAX;n++) {
        memset(&queue,0,sizeof queue);
        queue.mask=1;
        queue.left[0]=n;
        service(65000);
        int16_t left=(int16_t)(n-65000);
        assert(queue.left[0]==(uint16_t)(left+(left<=0?600:0)));
        assert(queue.mask==(left>0?1u:0));
    }
}

static uint32_t links[]={0,2,0,4,5,0};
static uint32_t field(uint32_t actor,FcMessageSelector key) {
    assert(key==FC_SELECT_TEAM && actor!=2);
    return actor==4?6:5;
}
static uint32_t identity(uint32_t actor) {
    assert(actor!=4);
    return actor==3?0:actor==1?0x80000000u:1;
}
static uint32_t next(uint32_t actor) { return links[actor]; }
static void send(void *ctx,uint32_t actor,uint32_t id) {
    unsigned *sent=ctx;
    if (!(*sent)++) {
        assert(actor==1 && id==0x80000000u);
        links[actor]=3;
    } else assert(actor==5 && id==1);
}
static void broadcast(void) {
    unsigned sent=0;
    FcMessageRoster list={&sent,field,identity,next,send};
    fc_notify_actors(&list,1,FC_SELECT_TEAM,5);
    assert(sent==2);
}

int main(void) {
    admission();
    retries();
    broadcast();
    return 0;
}

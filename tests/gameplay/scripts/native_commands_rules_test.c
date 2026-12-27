/* Shared commands and the live inbox scan, including mid-pass resumes. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "gameplay/actors/actor_class.h"
#include "gameplay/scripts/native_commands.h"

static void recipients(void) {
    /* Link counts exclude the actor receiving the command. The first
       health command reaches parts, the second is always local. */
    assert(FC_CMD_HEALTH_100==56 && FC_CMD_HEALTH==65);
    assert(FC_CMD_MARKER_STYLE==62);
    assert(FC_CMD_TEXTURE_ROW==68 && FC_CMD_VISIBILITY==69);
    for (unsigned cls=0;cls<=255;cls++)
    for (unsigned code=0;code<=255;code++) {
        int proxy=cls==1 && (code==68 || code==69);
        unsigned parts=cls==20?1:cls==28?4:0;
        if (code!=56 && code!=68 && code!=69) parts=0;
        FcCommandLinks links=fc_command_links(cls,(FcActorCommand)code);
        assert(links.count==parts+proxy);
        assert(links.player_proxy==proxy);
    }
}

static void command_fields(void) {
    for (unsigned i=0;i<256;i++) {
        assert(fc_common_command(i)==((i>=56 && i<=69) || i==100 || i==101));
        assert(fc_command_scaled_health(i)==100*i);
        assert(fc_command_reads_health(i)==(i<=1));
        if (i>1) assert(fc_command_damage(0xffff,i)==i);
    }
    for (unsigned n=0;n<=UINT16_MAX;n++) {
        uint16_t amount=n<=32767?n+1:0;
        assert(fc_command_damage(n,0)==amount && fc_command_damage(n,1)==amount);
        assert(fc_command_hits(n)==(n>=1 && n<=32767));
    }
    const uint32_t values[]={0,1,UINT32_MAX,0x12569007,0xa9565328};
    for (unsigned i=0;i<sizeof values/sizeof *values;i++)
        for (unsigned arg=0;arg<256;arg++) {
            uint32_t v=values[i];
            assert(fc_command_flags(FC_CMD_RETIRE,v,arg)==(v|(arg==1?0xc000000:0x4000000)));
            assert(fc_command_flags(FC_CMD_GUARD,v,arg)==(arg?v|0x1000080:v&0xfeffff7fu));
            assert(fc_command_flags(FC_CMD_DAMAGE,v,arg)==(v&0xfeffff7fu));
            assert(fc_command_flags(FC_CMD_CHANNEL,v,arg)==(v&0xffbfffffu));
            assert(fc_command_flags(FC_CMD_VISIBILITY,v,arg)==(arg?v&~32u:v|32u));
            assert(fc_command_flags(FC_CMD_FLAG_4,v,arg)==(arg?v&~4u:v|4u));
            assert(fc_command_flags(FC_CMD_FLAG_17,v,arg)==(arg?v|0x20000u:v&~0x20000u));
        }
}

static struct {
    uint8_t inbox[3][4], slots[3];
    unsigned index,count;
    char log[64];
    unsigned events;
} scan;
static void note(char c) {
    assert(scan.events<63);
    scan.log[scan.events++]=c;
}
static uint8_t *current(void) { return &scan.inbox[scan.index][scan.slots[scan.index]]; }
static int begin(void *ctx) {
    assert(ctx==&scan);
    note('b');
    return *current()!=0;
}
static int next(void *ctx) {
    assert(ctx==&scan);
    note('n');
    return ++scan.index<scan.count;
}
static uint8_t command(void *ctx) {
    assert(ctx==&scan);
    note('c');
    return *current();
}
static uint8_t argument(void *ctx) {
    assert(ctx==&scan);
    note('v');
    return 17;
}
static void apply(void *ctx,FcActorCommand cmd,uint8_t v) {
    assert(ctx==&scan);
    note('a');
    assert(cmd==*current() && v==17);
    if (cmd==FC_CMD_RETIRE) {
        /* Retiring this actor does not stop its current scan. A callback
           can also replace a later command and grow the actor list. */
        scan.count=3;
        scan.inbox[0][2]=FC_CMD_TEAM;
        scan.inbox[2][0]=FC_CMD_REQUEST;
    }
}
static void compact(void *ctx) {
    assert(ctx==&scan);
    note('x');
    memmove(current(),current()+1,3-scan.slots[scan.index]);
    scan.inbox[scan.index][3]=0;
}
static void advance(void *ctx) {
    assert(ctx==&scan);
    note('k');
    scan.slots[scan.index]++;
}
static int more(void *ctx) {
    assert(ctx==&scan);
    note('?');
    return scan.slots[scan.index]<4 && *current();
}

static void live_inbox(void) {
    FcCommandPass pass={&scan,begin,next,command,argument,apply,compact,advance,more};
    scan.count=1;
    scan.inbox[0][0]=35;
    scan.inbox[0][1]=FC_CMD_RETIRE;
    scan.inbox[0][3]=36;
    fc_process_commands(&pass,FC_SCAN_ACTOR);
    assert(!strcmp(scan.log,"bcvk?cvax?cvax?cvk?nbnbcvax?n"));
    assert(scan.inbox[0][0]==35 && scan.inbox[0][1]==36);
    assert(!scan.inbox[0][2] && !scan.inbox[2][0]);
    /* Interruptions resume the pending operation without replaying prior
       reads. A retained command advances exactly one physical slot. */
    const char *trace[]={"bcvax?n","cvax?n","x?n","k?n","?cvax?n","n"};
    for (unsigned start=0;start<=FC_SCAN_NEXT;start++) {
        memset(&scan,0,sizeof scan);
        scan.count=1;
        scan.inbox[0][0]=FC_CMD_CANCEL;
        fc_process_commands(&pass,(FcCommandStep)start);
        assert(!strcmp(scan.log,trace[start]));
    }
}

int main(void) {
    recipients();
    command_fields();
    live_inbox();
    uint8_t amount=3;
    FcCommandLinks scaled=fc_command_links(FC_CLASS_SQUAD,FC_CMD_HEALTH_100);
    FcCommandLinks local=fc_command_links(FC_CLASS_SQUAD,FC_CMD_HEALTH);
    printf("Command %d with %d -> set %d health, check %u part slots\n",
           FC_CMD_HEALTH_100,amount,fc_command_scaled_health(amount),scaled.count);
    printf("Command %d with %d -> set %d health, check %u part slots\n",
           FC_CMD_HEALTH,amount,amount,local.count);
    return 0;
}

/* Independent claimant, trigger and credit rules, with no actor images. */
#include <assert.h>
#include <string.h>
#include "gameplay/ai/native_capture_policy.h"

static void admission(void) {
    for (unsigned kind=0;kind<256;kind++) {
        enum FcCaptureAdmission expected=FC_CAPTURE_REJECT;
        if (kind==1) expected=FC_CAPTURE_CHECK_PLAYER;
        if (kind==5) expected=FC_CAPTURE_DIRECT;
        if (kind==18) expected=FC_CAPTURE_CHECK_OWNER;
        if (kind==37) expected=FC_CAPTURE_FLAT;
        assert(fc_capture_admission(kind)==expected);
    }
    for (unsigned raw=0;raw<65536;raw++) {
        FcCaptureNumber number=fc_capture_number(raw);
        assert(number.slot==raw);
        assert(number.captain==raw%16384);
        assert(number.script==raw%32768);
    }
    assert(FC_CAPTURE_SCRIPT_FLAG==0x100000 && FC_CAPTURE_PERSONAL_EVENT==6);
}

static void contact(void) {
    assert(fc_capture_radius(0,0)==16384);
    assert(fc_capture_radius(-1024,23)==23);
    assert(fc_capture_radius(-1025,15)==UINT32_MAX);
    assert(fc_capture_radius(32767,12)==540668);
    for (unsigned i=0;i<2;i++) {
        enum FcCaptureSite site=i?FC_CAPTURE_PAD:FC_CAPTURE_POINT;
        assert(fc_capture_limit(site,16383,16384).inside);
        assert(fc_capture_limit(site,16383,16384).difference==UINT32_MAX);
        assert(!fc_capture_limit(site,16384,16384).inside);
        assert(!fc_capture_limit(site,16385,16384).inside);
        assert(fc_capture_limit(site,UINT32_MAX,0).inside);
    }
    assert(!fc_capture_limit(FC_CAPTURE_POINT,0x80000000,1).inside);
    assert(fc_capture_limit(FC_CAPTURE_PAD,0x80000000,1).inside);
    assert(fc_capture_limit(FC_CAPTURE_POINT,0,0x80000000).inside);
    assert(!fc_capture_limit(FC_CAPTURE_PAD,0,0x80000000).inside);
    for (unsigned mode=0;mode<256;mode++) {
        FcGrant grant=fc_grant_contact(mode);
        if (!mode) assert(grant.action==FC_GRANT_OPEN && grant.next==1 && !grant.timer);
        else if (mode==2)
            assert(grant.action==FC_GRANT_START_TIMER && grant.next==5 && grant.timer==400);
        else assert(grant.action==FC_GRANT_IGNORE && grant.next==mode && !grant.timer);
    }
}

static void ownership(void) {
    FcCaptureOwner first=fc_capture_owner(7,7),second=fc_capture_owner(7,9);
    assert(first.side==1 && first.index==0 && first.opponent==1);
    assert(second.side==2 && second.index==1 && second.opponent==0);
    /* The resolved owner can differ from either team already checked. */
    assert(fc_capture_owner(7,255).side==2);
    assert(fc_capture_uv_shift(first,253,5)==2);
    assert(fc_capture_uv_shift(second,253,5)==7);
    assert(fc_capture_uv_shift(second,255,255)==253);
}

typedef struct {
    int team[3];
    int change_second;
    unsigned events;
    char log[8];
} Scores;

/* Upper case queries a slot, lower case publishes its credit. */
static int team(void *context,enum FcCaptureRecipient slot) {
    Scores *s=context;
    assert((unsigned)slot<3 && s->events<7);
    s->log[s->events++]="ABC"[slot];
    return s->team[slot];
}
static void credit(void *context,enum FcCaptureRecipient slot,unsigned points) {
    Scores *s=context;
    assert((unsigned)slot<3 && s->events<7 && points==1);
    s->log[s->events++]="abc"[slot];
    if (slot==FC_CAPTURE_FIRST && s->change_second) s->team[1]=s->change_second;
}
static void check(unsigned players,unsigned owner,Scores scores,const char *expected) {
    FcCaptureScoring scoring={&scores,team,credit};
    fc_capture_score(&scoring,players,owner);
    assert(!strcmp(scores.log,expected));
}

static void recipients(void) {
    check(1,7,(Scores){.team={7,7,7}},"Cc");
    check(2,7,(Scores){.team={7,7,7}},"AaBb");
    check(0,7,(Scores){.team={7,9,7}},"AaB");
    check(1,7,(Scores){.team={7,7,9}},"CAaBb");
    check(1,0,(Scores){.team={-1,0,-1}},"CABb");
    check(1,255,(Scores){.team={-1,-1,-1}},"CAB");
    check(1,255,(Scores){.team={255,-1,-1}},"CAaB");
    check(1,7,(Scores){.team={7,9,9},.change_second=7},"CAaBb");
    check(2,7,(Scores){.team={7,7,7},.change_second=9},"AaB");
}

int main(void) {
    admission();
    contact();
    ownership();
    recipients();
    return 0;
}

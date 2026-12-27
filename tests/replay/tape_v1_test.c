/* Keep these offsets and expected values independent of the named fields.
   Old tapes put Z before X in position text. Actor hashes use X before Z. */
#include "replay/tape_v1.h"
#include <assert.h>

FcRecordPage fc_record_pages[FC_RECORD_PAGES];
enum { PILOT=0x10041, SESSION=0x20008 };
static uint8_t pilot[65536],session[65536],globals[65536];

int main(void) {
    fc_record_pages[1]=(FcRecordPage){pilot,sizeof pilot};
    fc_record_pages[2]=(FcRecordPage){session,sizeof session};
    fc_record_pages[0x51]=(FcRecordPage){globals,sizeof globals};
    fc_set_u32(0x511fb8,4);
    fc_set_u32(PILOT+4,FC_ACTOR_BREAKUP);
    fc_set_u32(PILOT+8,0x80004b);
    fc_set_u16(PILOT+12,0x017a);
    fc_set_u16(PILOT+14,0x0246);
    fc_set_u16(PILOT+16,0xff00);
    fc_set_u16(PILOT+18,0xabcd);
    fc_set_u16(PILOT+20,0x800b);
    fc_set_u8(PILOT+22,4);
    fc_set_u8(PILOT+24,2);
    fc_set_u32(PILOT+28,0x1254fffa);
    fc_set_u32(PILOT+80,42);
    fc_set_u32(PILOT+84,-56);
    fc_set_u32(PILOT+88,19);
    fc_set_u32(SESSION+100,23);
    fc_set_u32(SESSION+104,82);
    fc_set_u32(SESSION+108,9);
    fc_set_u32(SESSION+112,8);
    for(unsigned i=0;i<4;i++)fc_set_u32(SESSION+160+4*i,i);

    char s[320];
    tape_v1_position(s,sizeof s,37,PILOT,SESSION);
    assert(!strcmp(s,"tick=37 phase=4 x=19 y=-56 z=42 hp=-6 funds=23 enemy=82 ground=9 air=8 owners=0,1,2,3"));
    tape_v1_position(s,sizeof s,39,0,SESSION);
    assert(!strcmp(s,"tick=39 phase=4 x=0 y=0 z=0 hp=0 funds=23 enemy=82 ground=9 air=8 owners=0,1,2,3"));

    /* A zero command ends the live queue regardless of its argument or
       the fourth slot. Only breakup actors opt out of stale max health. */
    const uint32_t first=2166136261u;
    assert(tape_v1_actor(first,PILOT,0)==0xcc83ad64u);
    assert(tape_v1_actor(first,PILOT,1)==0x4cefad64u);
    fc_set_u32(PILOT+4,FC_ACTOR_SHOT);
    assert(tape_v1_actor(first,PILOT,1)==0xcc83ad64u);
    fc_set_u16(PILOT+16,0);
    fc_set_u16(PILOT+18,0x0191);
    assert(tape_v1_actor(first,PILOT,1)==0xcc83ad64u);
    fc_set_u16(PILOT+16,0x1025);
    assert(tape_v1_actor(first,PILOT,1)==0xb4c28a3au);
    return 0;
}

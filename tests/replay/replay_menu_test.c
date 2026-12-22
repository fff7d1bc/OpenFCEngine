/* cc -std=c11 -Wall -Wextra -Werror -Isrc tests/replay/replay_menu_test.c -o /tmp/menu-test */
#include <assert.h>
#include "replay/replay_menu.h"

int main(void){
    assert(!replay_menu_action(3499,0,0,0,0,0,0));
    assert(replay_menu_action(3500,0,0,0,0,0,0)==REPLAY_LOAD);
    assert(!replay_menu_action(4299,0,1,0,0,0,0));
    assert(replay_menu_action(4300,0,1,0,0,0,0)==REPLAY_START);
    assert(!replay_menu_action(10000,0,1,1,0,0,0));
    assert(!replay_menu_action(10000,0,1,0,0,1,0));
    assert(!replay_menu_action(10000,650,1,1,1,0,0));
    assert(replay_menu_action(10000,651,1,1,1,1,0)==REPLAY_QUIT);

    replay_menu m={0};
    /* A delayed splash, several polls on the same frame and a stall
       between pointer placement and press. Nothing can be skipped. */
    for(unsigned t=3500;t<7200;t++)assert(!replay_menu_step(&m,t,t/200,REPLAY_LOAD,0,0,0,0));
    assert(!replay_menu_step(&m,7200,36,REPLAY_LOAD,1,157,77,0));
    assert(!replay_menu_step(&m,7400,37,REPLAY_LOAD,1,157,77,0));
    assert(replay_menu_step(&m,7600,38,REPLAY_LOAD,1,157,77,0)==0x200);
    assert(!replay_menu_step(&m,9000,38,REPLAY_LOAD,1,157,77,0));
    assert(replay_menu_step(&m,9010,39,REPLAY_LOAD,1,157,77,0)==0x201);
    assert(!replay_menu_step(&m,9020,40,REPLAY_LOAD,1,157,77,0));
    assert(replay_menu_step(&m,9130,41,REPLAY_LOAD,1,157,77,0)==0x202);
    assert(!replay_menu_step(&m,9990,50,REPLAY_LOAD,1,157,77,0));
    assert(!replay_menu_step(&m,9991,50,REPLAY_START,1,484,304,0));
    assert(replay_menu_step(&m,10100,53,REPLAY_START,1,484,304,0)==0x200);
    assert(m.attempts==1);
    assert(replay_menu_step(&m,10220,56,REPLAY_START,1,484,304,0)==0x201);
    assert(replay_menu_step(&m,10221,56,0,0,0,0,0)==0x202);
    assert(m.x==484 && m.y==304);
    assert(!replay_menu_step(&m,15400,99,0,0,0,0,0));

    /* If a ready page never acknowledges, report the failure without
       clicking forever. Never press after losing the target. */
    assert(!replay_menu_step(&m,16000,110,REPLAY_QUIT,1,157,304,0));
    assert(replay_menu_step(&m,16100,112,REPLAY_QUIT,1,157,304,0)==0x200);
    assert(!replay_menu_step(&m,16220,115,REPLAY_QUIT,0,0,0,0));
    assert(!replay_menu_step(&m,17000,130,REPLAY_QUIT,1,157,304,0));
    for(unsigned i=0;i<2;i++){
        unsigned t=17100+i*1500,f=133+i*40;
        assert(replay_menu_step(&m,t,f,REPLAY_QUIT,1,157,304,0)==0x200);
        assert(replay_menu_step(&m,t+120,f+3,REPLAY_QUIT,1,157,304,0)==0x201);
        assert(replay_menu_step(&m,t+240,f+6,REPLAY_QUIT,1,157,304,0)==0x202);
        assert(!replay_menu_step(&m,t+1489,f+39,REPLAY_QUIT,1,157,304,0));
    }
    assert(replay_menu_step(&m,20100,213,REPLAY_QUIT,1,157,304,0)==-1);

    /* A viewer follows real frames immediately, never polls alone.
       Stay idle on automatic transitions and let the parent own exit. */
    assert(replay_menu_action(0,0,0,0,0,0,1)==REPLAY_LOAD);
    assert(replay_menu_action(1,0,1,0,0,0,1)==REPLAY_START);
    assert(!replay_menu_action(1,0,1,0,0,1,1));
    assert(!replay_menu_action(9999,9999,1,1,1,0,1));
    replay_menu watch={0};
    assert(!replay_menu_step(&watch,1,1,REPLAY_LOAD,0,0,0,1));
    assert(!replay_menu_step(&watch,2,2,REPLAY_LOAD,1,157,77,1));
    assert(!replay_menu_step(&watch,3,2,REPLAY_LOAD,1,157,77,1));
    assert(replay_menu_step(&watch,4,3,REPLAY_LOAD,1,157,77,1)==0x200);
    assert(replay_menu_step(&watch,5,4,REPLAY_LOAD,1,157,77,1)==0x201);
    assert(replay_menu_step(&watch,6,5,REPLAY_LOAD,1,157,77,1)==0x202);
    assert(!replay_menu_step(&watch,7,6,REPLAY_LOAD,1,157,77,1));
}

/* Independent decisions and progress snapshots. No game address space. */
#include <assert.h>
#include <limits.h>
#include <string.h>
#include "gameplay/missions/progress_layout.h"
#include "gameplay/rewrite_session_layout.h"

static void progression(void) {
    /* The board compares whole words. Both may be nonzero, even with
       the same low byte, and only equality counts as a loss. */
    assert(!fc_assault_won(0,0) && !fc_assault_won(1,1));
    assert(fc_assault_won(0,1) && fc_assault_won(1,0));
    assert(fc_assault_won(1,0x101) && fc_assault_won(0x80000001,1));
}

static void outcomes(void) {
    for (uint32_t phase=0;phase<=255;phase++) {
        enum FcFinishAction action=fc_finish_action(phase);
        switch (phase) {
        case 5: assert(action==FC_FINISH_LEAVE); break;
        case 6: assert(action==FC_FINISH_RETRY); break;
        case 14: assert(action==FC_FINISH_RELOAD); break;
        case 7: assert(action==FC_FINISH_OUTRO); break;
        case 11:
        case 12: assert(action==FC_FINISH_COMPARE); break;
        default: assert(action==FC_FINISH_OTHER); break;
        }
    }
    assert(fc_finish_action(UINT32_MAX)==FC_FINISH_OTHER);
    assert(fc_finish_action(0x10007)==FC_FINISH_OTHER);
    assert(FC_STATUS_SUCCESS==0 && FC_STATUS_DEFEAT==1 && FC_STATUS_RETRY==2);
    assert(FC_STATUS_LEAVE==3 && FC_STATUS_OTHER==4);
}

/* Version 1 accepts all unknown bytes. Test each byte in isolation,
   including the holes between valid gun and heavy weapon IDs. */
static int allowed(unsigned pos,unsigned x) {
    static const unsigned limit[22]={5,7,8,1,255,255,255,10,10,10,10,10,10,9,9,9,9,9,9,2,3,3};
    if (pos<22) return x<=limit[pos] && (pos!=19 || x);
    if (pos<24) return x<4 || x==5;
    if (pos<26) return x==16 || (x>17 && x<22);
    if (pos<28) return x>31 && x<37;
    return pos!=36 || x<2;
}
static void save_layout(void) {
    uint8_t stock[68]={[19]=1,[24]=16,[25]=19,[26]=35,[27]=34};
    uint8_t trial[68];
    for (unsigned player=0;player<2;player++) {
        for (unsigned group=0;group<3;group++) {
            assert(pc_session_weapon_offset(player,group)==40+12*player+4*group);
            assert(pc_saved_weapon(player,group)==0x511e16+player+2*group);
        }
    }
    assert(PC_SAVE_MODE==0x511e03 && PC_SAVE_SELECTED==0x511e0d && PC_SAVE_PLAYERS==0x511e13);
    assert(PC_SAVE_OPTION==0x511e14 && PC_PAGE_LAYOUT==0x511e44 && PC_SESSION_LEVEL==76);
    assert(FC_SAVE_BYTES==68 && !fc_progress_indices_valid(NULL));
    assert(fc_progress_indices_valid(stock));
    for (unsigned i=0;i<68;i++) {
        memcpy(trial,stock,sizeof trial);
        for (unsigned x=0;x<256;x++) {
            trial[i]=(uint8_t)x;
            assert(fc_progress_indices_valid(trial)==allowed(i,x));
        }
    }
}

int main(void) {
    progression();
    outcomes();
    save_layout();
    return 0;
}

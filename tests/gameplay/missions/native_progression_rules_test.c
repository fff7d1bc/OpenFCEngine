/* Independent decisions and progress snapshots. No game address space. */
#include <assert.h>
#include <limits.h>
#include <string.h>
#include "gameplay/missions/progress_layout.h"
#include "gameplay/rewrite_session_layout.h"

static void progression(void) {
    for (int selected=-128;selected<=127;selected++) {
        for (int high=-128;high<=127;high++) {
            FcCampaignAdvance next=fc_campaign_advance(selected,high);
            unsigned last=high==8 || selected<high;
            if (last) {
                assert(next.action==FC_PROGRESS_KEEP && next.selected==(uint8_t)selected);
                assert(next.unlocked==(uint8_t)high);
            } else if (high<7) {
                assert(next.action==FC_PROGRESS_NEXT && next.selected==(uint8_t)(selected+1));
                assert(next.unlocked==(uint8_t)(high+1));
            } else {
                assert(next.action==FC_PROGRESS_COMPLETE && next.selected==(uint8_t)selected);
                assert(next.unlocked==8);
            }
            enum FcAdvance pa=fc_assault_advance(selected,high);
            if (high==10) assert(pa==FC_PROGRESS_COMPLETE);
            else if (high>selected) assert(pa==FC_PROGRESS_KEEP);
            else if (high<9) assert(pa==FC_PROGRESS_NEXT);
            else assert(pa==FC_PROGRESS_COMPLETE);
            assert(fc_coop_option(high,selected)==(selected<high?high:selected));
            assert(fc_lax_slot(selected,high)==(selected==1 && high==6));
        }
    }
    assert(fc_campaign_advance(6,6).selected==7);
    assert(fc_campaign_advance(7,7).unlocked==8);
    assert(fc_assault_advance(0,10)==FC_PROGRESS_COMPLETE);
    assert(fc_assault_advance(0,9)==FC_PROGRESS_KEEP);
    assert(fc_level_advanced(-1,0) && !fc_level_advanced(0,0));
    /* The board compares whole words. Both may be nonzero, even with
       the same low byte, and only equality counts as a loss. */
    assert(!fc_assault_won(0,0) && !fc_assault_won(1,1));
    assert(fc_assault_won(0,1) && fc_assault_won(1,0));
    assert(fc_assault_won(1,0x101) && fc_assault_won(0x80000001,1));
    for (int i=0;i<10;i++) {
        assert(fc_level_advanced(i,i+1)); /* solo board */
        assert(!fc_level_advanced(i,i));  /* loss or Custom restoration */
    }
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
    memcpy(trial,stock,sizeof trial);
    fc_snapshot_loadout(trial,0,3,18,36);
    fc_snapshot_loadout(trial,1,5,21,34);
    assert(!memcmp(trial+22,(uint8_t[]){3,5,18,21,36,34},6));
    fc_snapshot_loadout(trial,0,0,16,32);
    fc_snapshot_loadout(trial,1,0,0,0);
    fc_snapshot_loadout(trial,1,0x100,16,32);
    fc_snapshot_loadout(trial,2,1,20,36);
    assert(!memcmp(trial+22,(uint8_t[]){0,5,16,21,32,34},6));
    assert(!memcmp(trial,stock,22) && !memcmp(trial+28,stock+28,40));
    for (unsigned i=0;i<68;i++) {
        memcpy(trial,stock,sizeof trial);
        for (unsigned x=0;x<256;x++) {
            trial[i]=(uint8_t)x;
            assert(fc_progress_indices_valid(trial)==allowed(i,x));
        }
    }
    for (unsigned slot=0;slot<6;slot++) {
        for (unsigned i=0;i<68;i++) trial[i]=(uint8_t)(i+42);
        fc_prepare_custom_slot(trial,slot);
        for (unsigned i=0;i<68;i++) {
            unsigned value=i+42;
            if (!i) value=slot;
            if (i>=4 && i<=6) value=1;
            if (i==7+slot) value=10;
            if (i==13+slot) value=0;
            assert(trial[i]==value);
        }
    }
    assert(!fc_all_options_available(NULL) && !fc_all_options_available(stock));
    stock[0]=6;
    stock[1]=0xff;
    stock[13]=9;
    stock[14]=10;
    stock[37]=0x13;
    stock[38]=0x21;
    fc_unlock_progress(NULL);
    fc_unlock_progress(stock);
    assert(fc_progress_indices_valid(stock) && fc_all_options_available(stock));
    assert(stock[0]==0 && stock[1]==0 && stock[2]==8 && stock[13]==9 && stock[14]==0);
    assert(stock[36]==1 && stock[37]==0x13 && stock[38]==0x21);
    for (unsigned i=2;i<=12;i++) {
        if (i==3) continue;
        memcpy(trial,stock,sizeof trial);
        trial[i]=0;
        assert(!fc_all_options_available(trial));
    }
}

int main(void) {
    progression();
    outcomes();
    save_layout();
    return 0;
}

#include "rendering/hud/native_score.h"
#include <assert.h>
#include <stdio.h>

static void primary_placement(void) {
    /* Right edge 618 on the shared display, 314 on the first split
       view. Only the second split view pins the left edge at 6. */
    static const struct {
        uint8_t players,split,slot;
        int32_t points;
        uint32_t margin,x,width,text_x,pair_x,pair_text_x,ink;
    } cases[]={
        {1,0,0,INT32_MIN,152,574,44,290,558,282,1},
        {1,0,0,INT32_MAX,152,562,56,284,558,282,1},
        {2,0,0, 999,152,574,44,290,558,282,1},
        {2,0,1, 999,152,574,44,290,558,282,3},
        {2,0,1,1000,152,562,56,284,558,282,3},
        {2,1,0, 999,  0,270,44,138,254,130,1},
        {2,1,0,1000,  0,258,56,132,254,130,1},
        {2,1,1, 999,  0,  6,44,  6,  6,  6,3},
        {2,1,1,1000,  0,  6,56,  6,  6,  6,3}
    };
    for (unsigned i=0;i<sizeof cases/sizeof cases[0];++i) {
        uint32_t margin=fc_score_margin(cases[i].players,cases[i].split);
        assert(margin==cases[i].margin);
        FcScoreView view=fc_score_view(cases[i].slot,cases[i].split);
        uint32_t extra=fc_score_extra(cases[i].points);
        FcScorePanel panel=fc_score_panel(FC_SCORE_POINTS,view.left,margin,extra);
        FcScoreText label=fc_score_text(FC_SCORE_POINTS,view.left,panel.offset);
        if (panel.x!=cases[i].x)
            fprintf(stderr,"split %u slot %u expected panel x %u got %u\n",
                    cases[i].split,cases[i].slot,cases[i].x,panel.x);
        assert(panel.x==cases[i].x && panel.y==4);
        assert(panel.width==cases[i].width && panel.height==20);
        assert(label.x==cases[i].text_x && label.y==2);
        assert(fc_score_ink(view.second,0)==cases[i].ink);
        FcScorePanel pair=fc_score_panel(FC_SCORE_PAIR,view.left,margin,0);
        FcScoreText text=fc_score_text(FC_SCORE_PAIR,view.left,margin);
        assert(pair.x==cases[i].pair_x && pair.y==28);
        assert(pair.width==60 && pair.height==20);
        assert(text.x==cases[i].pair_text_x && text.y==14);
    }
    assert(fc_score_margin(1,1)==152 && fc_score_margin(3,1)==152);
    assert(fc_score_margin(2,255)==0);
    assert(fc_score_panel(FC_SCORE_POINTS,0,0,6).offset==UINT32_MAX-5);
}

static void opposing_placement(void) {
    FcScorePanel narrow=fc_score_panel(FC_SCORE_OTHER_POINTS,0,152,fc_score_extra(999));
    FcScorePanel wide=fc_score_panel(FC_SCORE_OTHER_POINTS,0,152,fc_score_extra(1000));
    assert(narrow.x==574 && narrow.y==52 && narrow.width==44 && narrow.height==20);
    assert(wide.x==562 && wide.y==52 && wide.width==56 && wide.height==20);
    FcScoreText label=fc_score_text(FC_SCORE_OTHER_POINTS,0,wide.offset);
    assert(label.x==284 && label.y==26);
    FcScorePanel pair=fc_score_panel(FC_SCORE_OTHER_PAIR,0,152,0);
    FcScoreText text=fc_score_text(FC_SCORE_OTHER_PAIR,0,152);
    assert(pair.x==558 && pair.y==76 && pair.width==60 && pair.height==20);
    assert(text.x==282 && text.y==38);
    /* A resumed pair uses the live margin without clipping. */
    assert(fc_score_panel(FC_SCORE_OTHER_PAIR,0,UINT32_MAX,0).x==252);
    assert(fc_score_text(FC_SCORE_OTHER_PAIR,0,UINT32_MAX).x==129);
}

static void slots_and_visibility(void) {
    for (int slot=-128;slot<=127;++slot) {
        uint8_t raw=(uint8_t)slot;
        assert(fc_score_slot(raw)==slot);
        FcScoreView shared=fc_score_view(raw,0),split=fc_score_view(raw,128);
        assert(shared.second==(slot!=0) && !shared.left);
        assert(split.second==(slot!=0) && split.left==(slot!=0));
        assert(fc_score_option(raw)==(slot<0?FC_SCORE_NEITHER:
                                      slot==0?FC_SCORE_OPTION_ONE:FC_SCORE_OPTION_TWO));
        assert(fc_score_other_second(1,raw));
        assert(fc_score_other_second(2,raw)==(slot==0));
    }
    assert(fc_score_opponent(1,0,0)==FC_SCORE_CAPTAIN);
    assert(fc_score_opponent(1,1,-1)==FC_SCORE_CAPTAIN);
    assert(fc_score_opponent(2,1,0)==FC_SCORE_HIDDEN);
    assert(fc_score_opponent(2,255,1)==FC_SCORE_HIDDEN);
    assert(fc_score_opponent(2,0,-1)==FC_SCORE_HIDDEN);
    assert(fc_score_opponent(2,0,INT32_MIN)==FC_SCORE_HIDDEN);
    assert(fc_score_opponent(2,0,0)==FC_SCORE_SHARED);
    assert(fc_score_opponent(2,0,INT32_MAX)==FC_SCORE_SHARED);
    assert(fc_score_opponent(0,0,0)==FC_SCORE_SHARED);
    assert(!fc_score_enabled(INT32_MIN) && !fc_score_enabled(-1));
    assert(!fc_score_enabled(0) && fc_score_enabled(1) && fc_score_enabled(INT32_MAX));
}

static void flash_and_ink(void) {
    assert(!fc_score_can_flash(INT32_MIN) && !fc_score_can_flash(29));
    assert(fc_score_can_flash(30) && fc_score_can_flash(INT32_MAX));
    for (unsigned byte=0;byte<256;++byte) assert(fc_score_bright(byte)==(byte>=128));
    assert(fc_score_flash(1,2).active && !fc_score_flash(1,3).active);
    FcScoreFlash sign=fc_score_flash(INT32_MAX,1);
    assert(sign.total==0x80000000u && sign.active);
    FcScoreFlash wrap=fc_score_flash(UINT32_MAX,4);
    assert(wrap.total==3 && wrap.active && !fc_score_flash(UINT32_MAX,5).active);
    assert(fc_score_ink(0,0)==1 && fc_score_ink(1,0)==3);
    assert(fc_score_ink(0,1)==9 && fc_score_ink(1,1)==9);
}

static void printed_values(void) {
    char text[32],title[13]="LEVEL 10";
    fc_score_number(text,INT32_MIN);
    assert(!strcmp(text,"-2147483648"));
    fc_score_pair(text,INT32_MIN,INT32_MAX);
    assert(!strcmp(text,"-2147483648/2147483647"));
    fc_score_pair(text,2,9);
    assert(!strcmp(text,"02/09"));
    fc_score_points(text,-1);
    assert(!strcmp(text,"-01"));
    fc_score_points(text,7);
    assert(!strcmp(text,"007"));
    fc_score_points(text,1000);
    assert(!strcmp(text,"1000"));
    fc_score_captain(text,1);
    assert(!strcmp(text,"L01"));
    fc_score_captain(text,10);
    assert(!strcmp(text,"L10"));
    fc_score_level(title+6,3);
    assert(!strcmp(title,"LEVEL 03"));
    fc_score_level(title+6,INT32_MIN);
    assert(!strcmp(title,"LEVEL 03") && !title[12]);
    fc_score_clock(text,149);
    assert(!strcmp(text,"00:00"));
    fc_score_clock(text,150);
    assert(!strcmp(text,"00:01"));
    fc_score_clock(text,17849);
    assert(!strcmp(text,"00:59"));
    fc_score_clock(text,17850);
    assert(!strcmp(text,"01:00"));
    fc_score_clock(text,(uint32_t)(-61*300-150));
    assert(!strcmp(text,"-1:-1"));
}
int main(void) {
    printed_values();
    primary_placement();
    opposing_placement();
    slots_and_visibility();
    flash_and_ink();
    puts("verified score panels, text, signed slots, visibility, flash and ink");
    return 0;
}

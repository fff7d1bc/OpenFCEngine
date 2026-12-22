/* Synthetic v1 recording shared by the stream and Windows file tests.
   Include after the validator and the library implementation. */
#ifndef FC_REPLAY_TEST_DATA_H
#define FC_REPLAY_TEST_DATA_H

_Static_assert((int)REPLAY_LINE==(int)TAPE_LINE && (int)REPLAY_BYTES==(int)TAPE_LIMIT,"v1 bounds");

static void fixture(FILE *f,unsigned extra,int finish){
    uint8_t p[FC_SAVE_BYTES]={0};
    p[FC_SAVE_PLAYERS]=1;
    p[FC_SAVE_PA]=FC_CUSTOM_SLOT;
    p[FC_SAVE_SELECTED+FC_CUSTOM_SLOT]=7;
    p[FC_SAVE_HEAVY]=p[FC_SAVE_HEAVY+1]=16;
    p[FC_SAVE_SPECIAL]=p[FC_SAVE_SPECIAL+1]=32;
    char progress[137],header[512];
    for(unsigned i=0;i<sizeof p;++i)snprintf(progress+2*i,3,"%02x",p[i]);
    snprintf(header,sizeof header,
        "version=1 exe=%064x archive=Mp sha=%064x progress=%s assisted=1 custom=1 carry=%064x",
        1,2,progress,3);
    replay_output out={.file=f};
    assert(put_record(&out,'H',header));
    assert(put_record(&out,'B',"blocks=4"));
    assert(put_record(&out,'S',"seed=1"));
    assert(put_record(&out,'E',"tick=0 kind=mark"));
    assert(put_record(&out,'T',"tick=1 clock=8 delta=8 a=0 b=0 other=9"));
    assert(put_record(&out,'P',"tick=1 state=unchanged"));
    assert(put_record(&out,'E',"tick=1 kind=bookmark text=4f4c44"));
    for(unsigned i=0;i<extra;i++)assert(put_record(&out,'E',"tick=1 kind=mark"));
    assert(put_record(&out,'A',"tick=1 action=1"));
    assert(put_record(&out,'D',"tick=1 action=resume"));
    assert(put_record(&out,'T',"tick=2 clock=17 delta=9 a=0 b=0 other=9"));
    assert(put_record(&out,'P',"tick=2 state=unchanged"));
    if(finish)assert(put_record(&out,'Z',"tick=2 reason=window-close pause=1"));
    assert(!fflush(f));
}
static const fc_replay_mark notes[]={
    {.tick=2,.text="AT THE END!"}, {.tick=1,.text="FIRST"}, {.tick=0,.text="BEGIN"},
    {.tick=1}, {.tick=1,.text="THIRD"}
};
static void check_details(const fc_replay_details *d){
    assert(d->ticks==2 && d->elapsed==17 && d->total==7 && d->count==7);
    const char *names[]={"","BEGIN","OLD","FIRST","","THIRD","AT THE END!"};
    for(unsigned i=0;i<7;i++){
        unsigned tick=i<2?0:i<6?1:2;
        assert(d->marks[i].tick==tick);
        assert(d->marks[i].elapsed==(tick==2?17:tick*8));
        assert(!strcmp(d->marks[i].text,names[i]));
    }
}

static void check_bookmarks(void){
    assert(fc_replay_decode_bookmark("tick=0 kind=mark",0,NULL)==0);
    assert(fc_replay_decode_bookmark("tick=0 kind=bookmark",0,NULL)==1);
    const char *invalid[]={"","0","0a","01","00","20A0","ff","61","41 junk=7"};
    for(unsigned i=0;i<sizeof invalid/sizeof *invalid;i++){
        char fields[128];
        snprintf(fields,sizeof fields,"tick=0 kind=bookmark text=%s",invalid[i]);
        assert(fc_replay_decode_bookmark(fields,0,NULL)==-1);
    }
    assert(fc_replay_decode_bookmark("tick=3 kind=bookmark",2,NULL)==-1);
}

#endif

/* Synthetic v1 recording shared by the stream and Windows file tests.
   Include after the validator and the library implementation. */
#ifndef FC_REPLAY_TEST_DATA_H
#define FC_REPLAY_TEST_DATA_H

int fc_replay_decode_bookmark(const char *fields,unsigned tick,char text[FC_REPLAY_NOTE_MAX+1]);

_Static_assert((int)REPLAY_LINE==(int)TAPE_LINE && (int)REPLAY_BYTES==(int)TAPE_LIMIT,"v1 bounds");

/* Independent v1 writer for synthetic inputs, including deliberately
   invalid fields. Production annotation must reject those inputs. */
static inline char *record_fields(char row[REPLAY_LINE]){
    size_t len=strlen(row);
    if(len<16 || row[len-1]!='\n')return NULL;
    row[len-1]=0;
    char *fields=strchr(row+11,' ');
    return fields?fields+1:NULL;
}

typedef struct {
    FILE *file;
    unsigned rows,bytes;
} replay_output;

static int put_record(replay_output *out,char kind,const char *fields){
    char row[REPLAY_LINE];
    int n=snprintf(row+9,sizeof row-9,"%c n=%u %s",kind,out->rows,fields);
    if(n<=0 || n+10>=REPLAY_LINE || out->bytes+(unsigned)n+10>REPLAY_BYTES)return 0;
    snprintf(row,10,"%08x",fc_file_crc32(row+9,n));
    row[8]=' ';
    row[n+9]='\n';
    out->bytes+=(unsigned)n+10;
    ++out->rows;
    return fwrite(row,1,n+10,out->file)==(size_t)n+10;
}

static replay_output fixture_load(FILE *f){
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
    return out;
}

static void fixture(FILE *f,unsigned extra,int finish){
    replay_output out=fixture_load(f);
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

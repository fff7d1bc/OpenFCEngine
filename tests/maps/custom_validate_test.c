/* gcc -std=c17 -Isrc src/maps/custom_validate.c tests/maps/custom_validate_test.c -o <test>
   <test> [--pa paths...] [--cw paths...] [--invalid paths...] */
#include "maps/custom_validate.h"
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { BLOCK=0x6000 };
static uint8_t bytes[3*BLOCK];
static unsigned at;

static void put(unsigned offset,uint32_t value){
    for(unsigned i=0;i<4;i++)bytes[offset+i]=(uint8_t)(value>>(8*i));
}
static unsigned chunk(const char *raw,unsigned n){
    unsigned start=at;
    assert(n>=8 && n<=BLOCK-at%BLOCK && at+n<=sizeof bytes);
    memcpy(bytes+at,raw,4);
    put(at+4,n);
    at+=n;
    return start;
}
static unsigned header(const char *type,unsigned n){
    unsigned h=chunk("COHS",56);
    memcpy(bytes+h+16,"RDHS",4);
    memcpy(bytes+h+24,type,4);
    put(h+32,n);
    return h;
}
static unsigned data(unsigned n){
    unsigned h=chunk("COHS",20+n);
    memcpy(bytes+h+16,"TADS",4);
    return h+20;
}
static unsigned resource(const char *type,const char *nested,unsigned n){
    header(type,n);
    unsigned p=data(n);
    if(nested){
        memcpy(bytes+p,nested,4);
        put(p+4,n);
    }
    return p;
}
static void check(FILE *f,const char *name,const char *expected){
    const char *why=fc_custom_problem(f);
    if(!why && ftell(f)!=0)abort();
    if((!expected && why) || (expected && (!why || !strstr(why,expected)))){
        fprintf(stderr,"%s expected %s, got %s\n",name,expected?expected:"PA",why?why:"PA");
        exit(1);
    }
    if(fclose(f))abort();
}
static FILE *fixture_file(unsigned length){
    FILE *f=tmpfile();
    if(!f || fwrite(bytes,1,length,f)!=length)abort();
    rewind(f);
    return f;
}
static void test(unsigned length,const char *expected){
    check(fixture_file(length),"fixture",expected);
}
static void reject(unsigned offset,uint32_t value,const char *reason){
    uint8_t backup[4];
    memcpy(backup,bytes+offset,4);
    put(offset,value);
    test(2*BLOCK,reason);
    memcpy(bytes+offset,backup,4);
}
static void fixtures(void){
    /* A structural fixture only. It has no stream, non-stock actor IDs,
       an odd-sized payload and a player record split across blocks. */
    chunk("LRTC",24);
    put(20,2*BLOCK);
    unsigned script=resource("SNPR",NULL,1);
    unsigned grid=resource("ctpC","BDRG",48);
    put(grid+12,1);
    put(grid+16,1);
    put(grid+20,1);
    unsigned tile=resource("litC","tceS",1488);
    unsigned route=resource("tenC","NtDO",28);
    put(route+14,1);
    resource("nufC","NUFt",13);
    resource("jboC",NULL,4);
    resource("pmbC",NULL,4);
    resource("casC","TCAt",48);
    unsigned player=header("tcaC",48);
    put(player+28,334);
    unsigned start=data(31);
    memcpy(bytes+start,"TCAt",4);
    put(start+4,48);
    put(start+8,334);
    put(start+12,1);
    chunk("LLIF",BLOCK-at-4);
    memcpy(bytes+at,"LLIF",4);
    at+=4;
    unsigned team=data(17)+5;
    bytes[team]=1;
    unsigned other=resource("tcaC","TCAt",48);
    put(other-20-56+28,67);
    put(other+8,67);
    put(other+12,1);
    bytes[other+36]=2;
    resource("rtcC",NULL,20);
    unsigned tail=chunk("LLIF",2*BLOCK-at);
    test(at,NULL);
    test(23,"COMPILED");
    test(at-1,"INCOMPLETE");
    test(BLOCK,"INCOMPLETE");
    reject(0,0,"COMPILED");
    reject(4,28,"COMPILED");
    reject(12,UINT32_MAX,"INCOMPLETE");
    reject(20,BLOCK+1,"INCOMPLETE");
    reject(24+4,19,"HEADER");
    reject(24+48,UINT32_MAX,"HEADER");
    reject(24+16,0,"RESOURCE");
    reject(24+32,0,"EMPTY");
    reject(24+32,2,"INCOMPLETE");
    reject(24+24,0,"SCRIPTS");
    reject(script-20+4,0,"BLOCK");
    reject(grid+12,2,"TERRAIN");
    reject(grid+16,UINT32_MAX,"GRID");
    reject(grid+20,0,"GRID");
    reject(tile+4,12,"SECTION");
    reject(route+14,2,"ROUTE");
    put(route+14,0);
    reject(route+4,16,"NO PA ROUTES");
    put(route+14,1);
    reject(player+32,47,"LENGTH");
    reject(BLOCK-4,0,"BLOCK");
    reject(start+4,36,"START");
    reject(start+12,2,"OPPOSING");
    reject(team,31,"OPPOSING");
    reject(other+36,1,"OPPOSING");
    reject(other-20-56+24,0,"OPPOSING");
    reject(tail+4,BLOCK,"BLOCK");
    put(12,BLOCK);
    test(3*BLOCK,"STREAM");
    chunk("RVWS",36);
    chunk("LLIF",3*BLOCK-at);
    test(at,NULL);
    put(12,BLOCK-24);
    test(at,NULL);
    test(at-1,"INCOMPLETE");
    puts("PASS compiled PA structure, split records, teams, required data and truncation");
}

typedef struct { unsigned count,stop; } Rows;

static int actor_row(void *ctx,int is_template,uint32_t id,uint8_t actor_class){
    Rows *rows=ctx;
    switch(rows->count++){
    case 0: assert(!is_template && id==0xf0000123 && actor_class==14);break;
    case 1: assert(is_template && id==7 && actor_class==28);break;
    case 2: assert(!is_template && id==7 && actor_class==98);break;
    default: abort();
    }
    return rows->count==rows->stop;
}

static void visit(unsigned count,unsigned stop,const char *expected){
    FILE *f=fixture_file(at);
    Rows rows={0,stop};
    const char *why=fc_visit_mission_actors(f,actor_row,&rows);
    assert(rows.count==count);
    if(expected)assert(why && strstr(why,expected));
    else assert(!why && !ftell(f));
    if(fclose(f))abort();
}

static unsigned actor_resource(const char *type,uint32_t id,uint8_t actor_class){
    unsigned h=at;
    unsigned body=resource(type,"TCAt",28);
    put(h+28,id);
    put(body+8,id);
    put(body+12,actor_class);
    return body;
}

static void actor_fixtures(void){
    /* No PA terrain or starts. One tACT splits just before the class
       byte, followed by two resources sharing an ID in file order. */
    memset(bytes,0,sizeof bytes);
    at=0;
    chunk("LRTC",24);
    put(20,2*BLOCK);
    resource("litC",NULL,1);
    unsigned first=header("tcaC",28);
    put(first+28,0xf0000123);
    unsigned body=data(12);
    memcpy(bytes+body,"TCAt",4);
    put(body+4,28);
    put(body+8,0xf0000123);
    chunk("LLIF",BLOCK-at-4);
    memcpy(bytes+at,"LLIF",4);
    at+=4;
    put(data(16),0x8765430e);
    unsigned second=at;
    unsigned next=actor_resource("casC",7,28);
    actor_resource("tcaC",7,98);
    chunk("LLIF",2*BLOCK-at);
    test(at,"SECTION");
    visit(3,0,NULL);
    visit(1,1,"STOPPED");
    put(12,BLOCK-24);
    unsigned stream=chunk("RVWS",36);
    chunk("LLIF",3*BLOCK-at);
    visit(3,0,NULL);
    put(stream,0);
    visit(3,0,"STREAM");
    memcpy(bytes+stream,"RVWS",4);
    put(next+8,8);
    visit(1,0,"ACTOR ID");
    put(next+8,0);
    put(second+28,0);
    visit(1,0,"ACTOR ID");
    put(body+4,29);
    visit(0,0,"tACT");
    puts("PASS mission actor order, split class byte, templates, repeated IDs and errors");
}

int main(int argc,char **argv){
    fixtures();
    actor_fixtures();
    const char *reason=NULL;
    for(int i=1;i<argc;i++){
        if(!strcmp(argv[i],"--pa"))reason=NULL;
        else if(!strcmp(argv[i],"--cw"))reason="OPPOSING";
        else if(!strcmp(argv[i],"--invalid"))reason="";
        else{
            FILE *f=fopen(argv[i],"rb");
            if(!f){perror(argv[i]);return 1;}
            check(f,argv[i],reason);
            printf("PASS %s %s\n",reason?"reject":"allow",argv[i]);
        }
    }
    return 0;
}

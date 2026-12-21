/* PC mission reader. Check the main resource envelopes in one pass.
   The loader still requires trusted maps. This does not evaluate scripts,
   prove reachability, resolve every reference or decode streamed audio. */
#include "custom_validate.h"
#include <stdint.h>
#include <string.h>
#ifdef _WIN32
#include <io.h>
#endif

enum { BLOCK=0x6000, CTRL=24 };

static uint32_t word(const uint8_t *p){
    return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}

/* PC FourCC words have their first character in the high byte. */
static int tag(const uint8_t *p,const char *name){
    return p[3]==name[0] && p[2]==name[1] && p[1]==name[2] && p[0]==name[3];
}

typedef struct {
    uint8_t type[4],prefix[37];
    uint32_t id,length,used;
} Resource;

typedef struct {
    FcActorVisitor visit;
    void *ctx;
    unsigned teams,routes,templates,models,textures,programs,functions,control;
    uint32_t sections,expected;
} Mission;

static int nested(const Resource *r,const char *name,uint32_t minimum){
    return r->length>=minimum && tag(r->prefix,name) &&
           word(r->prefix+4)>=minimum && word(r->prefix+4)<=r->length;
}

static int actor_type(const uint8_t *type){
    return tag(type,"Cact") || tag(type,"Csac");
}

static const char *inspect_actor(Mission *m,const Resource *r){
    /* fc_guest_chunkbody matches both type and ID. The setup and
       template loaders dispatch on the first byte of that body. */
    if(!nested(r,"tACT",28))return "EXPECTED A LEADING tACT RECORD.";
    if(!r->id || word(r->prefix+8)!=r->id)return "ZERO OR MISMATCHED ACTOR ID.";
    if(m->visit(m->ctx,tag(r->type,"Csac"),r->id,r->prefix[12]))
        return "MISSION ACTOR VISITOR STOPPED.";
    return NULL;
}

static const char *inspect_pa(Mission *m,const Resource *r){
    const uint8_t *type=r->type,*p=r->prefix;
    if(actor_type(type)){
        if(!nested(r,"tACT",28))return "INVALID ACTOR RECORD.";
        if(tag(type,"Csac"))m->templates=1;
        /* tACT class 1 is a player start. Retail PA and REACTOR use
           opposing teams 1 and 2. Both Crime War starts use team 31. */
        else if(word(p+12)==1){
            if(word(p+4)<37)return "INVALID PLAYER START.";
            if(p[36]==1 || p[36]==2)m->teams|=p[36];
        }
    }else if(tag(type,"Cptc")){
        if(!nested(r,"GRDB",44))return "INVALID TERRAIN GRID.";
        uint32_t w=word(p+16),h=word(p+20);
        if(!w || !h || w>(word(p+4)-44)/4/h)return "INVALID TERRAIN GRID.";
        m->expected=word(p+12);
    }else if(tag(type,"Ctil")){
        if(!nested(r,"Sect",1488))return "INVALID TERRAIN SECTION.";
        m->sections++;
    }else if(tag(type,"Cnet")){
        if(!nested(r,"ODtN",16))return "INVALID ROUTE DATA.";
        unsigned nodes=p[14]+256u*p[15];
        if(word(p+4)!=16+12*nodes)return "INVALID ROUTE DATA.";
        if(nodes)m->routes=1;
    }else if(tag(type,"Cfun")){
        if(!nested(r,"tFUN",12))return "INVALID MISSION FUNCTIONS.";
        m->functions=1;
    }else if(tag(type,"RPNS"))m->programs=1;
    else if(tag(type,"Cobj"))m->models=1;
    else if(tag(type,"Cbmp"))m->textures=1;
    else if(tag(type,"Cctr"))m->control=1;
    return NULL;
}

static const char *scan_block(Mission *m,Resource *r,const uint8_t *p,uint32_t room){
    while(room){
        if(room==4 && tag(p,"FILL"))return NULL;
        if(room<8)return "INCOMPLETE MISSION BLOCK.";
        uint32_t size=word(p+4);
        if(size<8 || size>room)return "INVALID MISSION BLOCK.";
        if(tag(p,"SHOC")){
            if(size<20)return "INVALID RESOURCE HEADER.";
            if(tag(p+16,"SHDR")){
                if(r->used!=r->length)return "INCOMPLETE MISSION RESOURCE.";
                if(size<56 || (uint64_t)word(p+48)+word(p+52)>size-56)
                    return "INVALID RESOURCE HEADER.";
                memcpy(r->type,p+24,4);
                r->id=word(p+28);
                r->length=word(p+32);
                r->used=0;
                if(!r->length)return "EMPTY MISSION RESOURCE.";
            }else if(tag(p+16,"SDAT")){
                uint32_t n=size-20;
                if(!r->length || n>r->length-r->used)return "INVALID RESOURCE LENGTH.";
                /* Resource data can span SDATs and blocks. Keep only the
                   fields above, including the team byte at tACT+36. */
                int collect=!m->visit || actor_type(r->type);
                if(collect && r->used<sizeof r->prefix){
                    size_t available=sizeof r->prefix-r->used;
                    memcpy(r->prefix+r->used,p+20,n<available?n:available);
                }
                r->used+=n;
                if(r->used==r->length){
                    if(collect){
                        const char *problem=m->visit?inspect_actor(m,r):inspect_pa(m,r);
                        if(problem)return problem;
                    }
                    r->used=r->length=0;
                }
            }else return "UNKNOWN RESOURCE RECORD.";
        }else if(!tag(p,"FILL"))return "INVALID MISSION BLOCK.";
        p+=size;
        room-=size;
    }
    return NULL;
}

static const char *scan_mission(FILE *f,Mission *mission){
    uint8_t block[BLOCK];
    if(!f || fread(block,1,CTRL,f)!=CTRL || !tag(block,"CTRL") || word(block+4)!=CTRL)
        return "EXPECTED A COMPILED PC MISSION.";
#ifdef _WIN32
    /* long is 32 bits on Windows. Measure before narrowing for guest I/O. */
    int64_t length=_filelengthi64(_fileno(f));
#else
    if(fseek(f,0,SEEK_END))return "CANNOT READ MISSION FILE.";
    long length=ftell(f);
    if(fseek(f,CTRL,SEEK_SET))return "CANNOT READ MISSION FILE.";
#endif
    if(length<0 || length>INT32_MAX)return "UNSUPPORTED MISSION SIZE.";
    uint32_t main_size=word(block+20);
    uint64_t declared=(uint64_t)main_size+word(block+16)+word(block+12);
    /* REACTOR excludes CTRL from its music length. Both conventions
       retain complete physical blocks and an absolute main boundary. */
    if(!main_size || main_size%BLOCK || length%BLOCK ||
       (declared!=(uint64_t)length && declared+CTRL!=(uint64_t)length))
        return "INCOMPLETE PC MISSION FILE.";
    Resource resource={0};
    for(uint32_t at=0;at<main_size;at+=BLOCK){
        uint32_t size=at?BLOCK:BLOCK-CTRL;
        if(fread(block,1,size,f)!=size)return "INCOMPLETE PC MISSION FILE.";
        const char *problem=scan_block(mission,&resource,block,size);
        if(problem)return problem;
    }
    if(resource.length)return "INCOMPLETE MISSION RESOURCE.";
    if(main_size<(uint32_t)length && (fread(block,1,4,f)!=4 || !tag(block,"SWVR")))
        return "INVALID MISSION STREAM.";
    return NULL;
}

const char *fc_visit_mission_actors(FILE *file,FcActorVisitor visit,void *ctx){
    if(!visit)return "MISSING MISSION ACTOR VISITOR.";
    Mission mission={.visit=visit,.ctx=ctx};
    const char *problem=scan_mission(file,&mission);
    if(problem)return problem;
    return fseek(file,0,SEEK_SET)?"CANNOT READ MISSION FILE.":NULL;
}

const char *fc_custom_problem(FILE *f){
    Mission mission={0};
    const char *problem=scan_mission(f,&mission);
    if(problem)return problem;
    if(mission.teams!=3)return "PA REQUIRES TWO OPPOSING STARTS.";
    if(!mission.sections || mission.sections!=mission.expected)return "INCOMPLETE TERRAIN.";
    if(!mission.routes)return "NO PA ROUTES.";
    if(!mission.programs || !mission.functions)return "MISSING MISSION SCRIPTS.";
    if(!mission.templates || !mission.models || !mission.textures || !mission.control)
        return "MISSING MISSION RESOURCES.";
    return fseek(f,0,SEEK_SET)?"CANNOT READ MISSION FILE.":NULL;
}

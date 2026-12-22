/* Expected callback IDs indexed by authored class. Occupied classes take
   consecutive slots, even when two classes share their behavior. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "maps/custom_validate.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/rewrite_schedsvc.h"

/* Only the offline reader accepts a path. A record is a possible source
   for an instance, never a request to a direct factory. */
static const char *setup_record(int is_template,uint8_t actor_class) {
#define LOADER_NAME(id,site,loader) [id-FC_CACT_SETUP_FIRST]=#loader,
    static const char *const names[FC_CACT_SETUP_COUNT]={ FC_CACT_LOADERS(LOADER_NAME) };
#undef LOADER_NAME
    uint32_t index=fc_cact_setup_index(actor_class);
    return !is_template && index<FC_CACT_SETUP_COUNT?names[index]:NULL;
}

static void check_setup(int list) {
#define SITE(id,site,loader) [id-FC_CACT_SETUP_FIRST]=site,
    static const unsigned sites[FC_CACT_SETUP_COUNT]={ FC_CACT_LOADERS(SITE) };
#undef SITE
    /* Return sites are a permutation even where the target repeats.
       In particular, classes 90 and 91 break descending order. */
    static const struct { unsigned site,callback; } expected[]={
        {12,0x44a270}, {11,0x438ee0}, {10,0x44a270}, {8,0x438ee0},
        {9,0x42bd90}, {7,0x419a80}, {6,0x44a270}, {5,0x42b870},
        {0,0x41fd50}, {1,0x42fc80}, {2,0x4372d0}, {3,0x44eb80}, {4,0x458c60}
    };
    assert(sizeof expected/sizeof expected[0]==FC_CACT_SETUP_COUNT);
    for (unsigned i=0;i<FC_CACT_SETUP_COUNT;++i) {
        unsigned id=FC_CACT_SETUP_FIRST+i;
        const char *entry=setup_record(0,id);
        assert(entry && sites[i]==expected[i].site);
        /* The host reader checks the actual dispatcher token against
           the registered name for this independently expected ID. */
        if (list) printf("%u setup %08x %s\n",id,expected[i].callback,entry);
    }
    for (unsigned id=0;id<=255;id++) {
        assert(!!setup_record(0,id)==(id>=87 && id<=99));
        assert(!setup_record(1,id));
    }
    assert(!strcmp(setup_record(0,87),setup_record(0,89)));
    assert(!strcmp(setup_record(0,87),setup_record(0,93)));
    assert(!strcmp(setup_record(0,88),setup_record(0,90)));
}

enum { MAX_LISTED_RECORDS=65536 };
static int list_record(void *ctx,int is_template,uint32_t id,uint8_t actor_class) {
    unsigned *count=ctx;
    if (++*count>MAX_LISTED_RECORDS) return 1;
    const char *loader=setup_record(is_template,actor_class);
    printf("%s %u %u %s\n",is_template?"Csac":"Cact",(unsigned)id,(unsigned)actor_class,
           loader?loader:"catalog");
    return 0;
}

static int list_mission(const char *path) {
    FILE *file=fopen(path,"rb");
    if (!file) {
        perror("Cannot open mission");
        return 1;
    }
    unsigned count=0;
    puts("mission");
    const char *error=fc_visit_mission_actors(file,list_record,&count);
    fclose(file);
    if (error) {
        if (count>MAX_LISTED_RECORDS)
            fprintf(stderr,"More than %u mission records\n",MAX_LISTED_RECORDS);
        else fprintf(stderr,"%s\n",error);
        return 1;
    }
    printf("scanned %u\n",count);
    return 0;
}

int main(int argc,char **argv) {
    int list=argc>=2 && !strcmp(argv[1],"--list");
    static const uint32_t by_class[81]={
        [1]=0x446800, [5]=0x424e60, [6]=0x41bc60, [8]=0x41bc60,
        [9]=0x420240, [10]=0x4301e0, [11]=0x41ce30, [12]=0x430810,
        [13]=0x41cc90, [14]=0x41f4c0, [16]=0x41e470, [20]=0x425710,
        [25]=0x41dd00, [26]=0x41aac0, [27]=0x41d130, [28]=0x426080,
        [29]=0x41f230, [30]=0x41bc60, [31]=0x4265c0, [32]=0x41ebb0,
        [33]=0x41bc60, [34]=0x430990, [35]=0x430e70, [36]=0x41bc60,
        [37]=0x421090, [38]=0x41f4c0, [80]=0x426380
    };
    static const uint32_t direct[81]={
        [2]=0x422ce0, [4]=0x429910, [7]=0x423a90, [15]=0x424080,
        [18]=0x4479f0, [21]=0x4253c0, [23]=0x41fc20
    };
    unsigned next=0,constructed=0;
    for (unsigned id=1;id<=80;id++) {
        unsigned selector=fc_catalog_slot(id);
        unsigned expected=by_class[id]?next++:27;
        assert(selector==expected);
        uint32_t callback=pc_actor_callback(fc_catalog_handler(selector));
        assert(callback==by_class[id]);
        if (list && callback) printf("%u %u %08x\n",id,selector,(unsigned)callback);
        /* Requests for shots, debris, attachments and fallback remains bypass
           the catalog. Treating the class as a slot selects other code. */
        uint32_t method=pc_constructed_callback(id);
        assert(method==direct[id]);
        if (method) {
            assert(!callback && selector==27);
            constructed++;
            if (list) printf("%u direct %08x\n",id,(unsigned)method);
        }
    }
    assert(next==27 && pc_actor_callback(FC_ACTOR_NONE)==0);
    assert(constructed==7 && !pc_constructed_callback(0) && !pc_constructed_callback(81));
    assert(fc_catalog_slot(0)==27 && fc_catalog_slot(81)==27 && fc_catalog_slot(UINT32_MAX)==27);
    assert(fc_catalog_slot(FC_CLASS_CAPTAIN)==24 && fc_catalog_handler(24)==FC_ACTOR_STRATEGIST);
    assert(fc_catalog_slot(FC_CLASS_TURRET)==3 && fc_catalog_slot(FC_CLASS_CAPTURE)==23);
    assert(fc_catalog_handler(3)==FC_ACTOR_AIMING && fc_catalog_handler(23)==FC_ACTOR_AIMING);
    check_setup(list);
    if (list) printf("checked %u %u %u\n",next,constructed,(unsigned)FC_CACT_SETUP_COUNT);
    if (list && argc==3) return list_mission(argv[2]);
    return 0;
}

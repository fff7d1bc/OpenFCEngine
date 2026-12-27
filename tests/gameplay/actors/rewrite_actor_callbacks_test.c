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
#define LOADER_NAME(id,loader) [id-FC_CACT_SETUP_FIRST]=#loader,
    static const char *const names[FC_CACT_SETUP_COUNT]={ FC_CACT_LOADERS(LOADER_NAME) };
#undef LOADER_NAME
    uint32_t index=fc_cact_setup_index(actor_class);
    return !is_template && index<FC_CACT_SETUP_COUNT?names[index]:NULL;
}

static void check_setup(int list) {
    static const char *const expected[]={
        "fc_load_visual_effect","fc_load_strand_or_pieces_effect",
        "fc_load_visual_effect","fc_load_strand_or_pieces_effect",
        "fc_load_effect_aggregate","fc_load_ring_effect","fc_load_visual_effect",
        "fc_load_cloud_effect","fc_load_mission_region","fc_load_mission_prop",
        "fc_load_permanent_sprite","fc_load_actor_fire_config","fc_load_player_weapon"
    };
    assert(sizeof expected/sizeof expected[0]==FC_CACT_SETUP_COUNT);
    for (unsigned i=0;i<FC_CACT_SETUP_COUNT;++i) {
        unsigned id=FC_CACT_SETUP_FIRST+i;
        const char *entry=setup_record(0,id);
        assert(entry && !strcmp(entry,expected[i]));
        if (list) printf("%u setup %08x %s\n",id,id,entry);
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
    static const enum FcActorHandler by_class[81]={
        [1]=FC_ACTOR_PLAYER, [5]=FC_ACTOR_ANIMATED, [6]=FC_ACTOR_AIMING, [8]=FC_ACTOR_AIMING,
        [9]=FC_ACTOR_FLIGHT, [10]=FC_ACTOR_MOVING_SUPPORT, [11]=FC_ACTOR_LINKED_MODEL, [12]=FC_ACTOR_FIXED_SUPPORT,
        [13]=FC_ACTOR_CLASS_13, [14]=FC_ACTOR_TRIGGER, [16]=FC_ACTOR_PICKUP, [20]=FC_ACTOR_CARRIER,
        [25]=FC_ACTOR_PLATFORM, [26]=FC_ACTOR_RIG, [27]=FC_ACTOR_FIELD, [28]=FC_ACTOR_SQUAD,
        [29]=FC_ACTOR_TELEPORT, [30]=FC_ACTOR_AIMING, [31]=FC_ACTOR_FORCE, [32]=FC_ACTOR_SUPPLY_PAD,
        [33]=FC_ACTOR_AIMING, [34]=FC_ACTOR_VIDEO, [35]=FC_ACTOR_MARKER, [36]=FC_ACTOR_AIMING,
        [37]=FC_ACTOR_STRATEGIST, [38]=FC_ACTOR_TRIGGER, [80]=FC_ACTOR_ACTIVATION_CENTER
    };
    static const enum FcActorHandler direct[81]={
        [2]=FC_ACTOR_SHOT, [4]=FC_ACTOR_BREAKUP, [7]=FC_ACTOR_SPLIT, [15]=FC_ACTOR_MINE,
        [18]=FC_ACTOR_PLAYER_PROXY, [21]=FC_ACTOR_COMPOUND_PART, [23]=FC_ACTOR_REMAINS
    };
#define NAME(kind,function) [kind]=#function,
    static const char *const names[]={ FC_ACTOR_HANDLERS(NAME) };
#undef NAME
    unsigned next=0,constructed=0;
    for (unsigned id=1;id<=80;id++) {
        unsigned selector=fc_catalog_slot(id);
        unsigned expected=by_class[id]?next++:27;
        assert(selector==expected);
        uint32_t callback=fc_actor_handler(id);
        assert(callback==by_class[id]);
        if (list && callback) printf("%u %u %08x %s\n",id,selector,(unsigned)callback,names[callback]);
        /* Requests for shots, debris, attachments and fallback remains bypass
           the catalog. Treating the class as a slot selects other code. */
        uint32_t method=fc_constructed_handler(id);
        assert(method==direct[id]);
        if (method) {
            assert(!callback && selector==27);
            constructed++;
            if (list) printf("%u direct %08x %s\n",id,(unsigned)method,names[method]);
        }
    }
    assert(next==27 && fc_catalog_handler(27)==FC_ACTOR_NONE);
    assert(constructed==7 && !fc_constructed_handler(0) && !fc_constructed_handler(81));
    assert(fc_catalog_slot(0)==27 && fc_catalog_slot(81)==27 && fc_catalog_slot(UINT32_MAX)==27);
    assert(fc_catalog_slot(FC_CLASS_CAPTAIN)==24 && fc_catalog_handler(24)==FC_ACTOR_STRATEGIST);
    assert(fc_catalog_slot(FC_CLASS_TURRET)==3 && fc_catalog_slot(FC_CLASS_CAPTURE)==23);
    assert(fc_catalog_handler(3)==FC_ACTOR_AIMING && fc_catalog_handler(23)==FC_ACTOR_AIMING);
    check_setup(list);
    if (list) printf("checked %u %u %u\n",next,constructed,(unsigned)FC_CACT_SETUP_COUNT);
    if (list && argc==3) return list_mission(argv[2]);
    return 0;
}

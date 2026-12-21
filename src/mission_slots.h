#ifndef FC_MISSION_SLOTS_H
#define FC_MISSION_SLOTS_H
#include "native_progression.h"
#include <stddef.h>
#include <string.h>
#ifndef _WIN32
#include <strings.h>
#endif

/* PC menu order. Lax2 is the continuation of the Lax1 entry. */
static const char *const fc_pa_files[]={"Slim","Conft","Hk","Ovmp","Mp","Joke"};
static const char *const fc_cw_files[]={"M2c","M3a","M3b","Ov","M1a1","Un","Lax1","M4a1"};
_Static_assert(sizeof fc_pa_files/sizeof *fc_pa_files==FC_ASSAULT_SLOTS,"Assault slots");
_Static_assert(sizeof fc_cw_files/sizeof *fc_cw_files==FC_CAMPAIGN_SLOTS,"Crime War slots");
static inline const char *fc_slot_file(int campaign,unsigned index){
    if(campaign)return index<sizeof fc_cw_files/sizeof *fc_cw_files?fc_cw_files[index]:NULL;
    return index<sizeof fc_pa_files/sizeof *fc_pa_files?fc_pa_files[index]:NULL;
}
/* The second airport visit inherits state from the first. It is valid
   as a continuation, never as the entry point of a replay. */
static inline int fc_archive_requires_previous(const char *name){
    return !strcasecmp(name,"Lax2");
}
static inline const char *fc_archive_name(const char *name){
    if(fc_archive_requires_previous(name))return "Lax2";
    for(int cw=0;cw<=1;cw++){
        const char *file;
        for(unsigned i=0;(file=fc_slot_file(cw,i))!=NULL;i++)
            if(!strcasecmp(name,file))return file;
    }
    return NULL;
}
const char *fc_mission_problem(const char *name);
#endif

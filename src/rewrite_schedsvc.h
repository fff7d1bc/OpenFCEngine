#ifndef FC_REWRITE_SCHEDSVC_H
#define FC_REWRITE_SCHEDSVC_H
#include <stdint.h>

void fc_guest_broadcastactive(void);
void fc_guest_processactive(void);
void fc_guest_nearestcontact(void);
void fc_guest_palettephase(void);
void fc_guest_createactor(void);
void fc_guest_assignidentity(void);
void fc_guest_createordered(void);
void fc_guest_allocactor(void);
void fc_guest_appendactor(void);
void fc_guest_requestactor(void);
void fc_guest_resume_requestactor_0(void);
void fc_guest_resume_requestactor_1(void);
void fc_guest_resume_requestactor_2(void);
void fc_guest_resume_requestactor_3(void);
void fc_guest_resume_requestactor_4(void);
void fc_guest_releaseactor(void);
void fc_guest_resume_releaseactor_0(void);
void fc_guest_resume_releaseactor_1(void);
void fc_guest_resume_releaseactor_2(void);
void fc_guest_resume_releaseactor_3(void);
void fc_guest_resume_releaseactor_4(void);
void fc_guest_resume_releaseactor_5(void);
void fc_guest_resume_releaseactor_6(void);
void fc_guest_resume_releaseactor_7(void);
void fc_guest_resume_releaseactor_8(void);
void fc_guest_resume_releaseactor_9(void);
void fc_guest_clearactors(void);
void fc_guest_sweepactors(void);
void fc_guest_contactpair(void);
void fc_guest_withinbucket(void);
void fc_guest_acrossbuckets(void);
void fc_guest_contactgrid(void);
void fc_guest_preparecontacts(void);
void fc_guest_splitgrid(void);

/* Cact class, return-site index, loader. Several classes share a loader
   but return to distinct sites. Keep each row together for both the
   runtime dispatcher and the offline mission listing. */
#define FC_CACT_LOADERS(X) \
    X(87,12,FC_ENTRY(fc_guest_load_visual_effect)) \
    X(88,11,FC_ENTRY(fc_guest_load_strand_or_pieces_effect)) \
    X(89,10,FC_ENTRY(fc_guest_load_visual_effect)) \
    X(90, 8,FC_ENTRY(fc_guest_load_strand_or_pieces_effect)) \
    X(91, 9,FC_ENTRY(fc_guest_load_effect_aggregate)) \
    X(92, 7,FC_ENTRY(fc_guest_load_ring_effect)) \
    X(93, 6,FC_ENTRY(fc_guest_load_visual_effect)) \
    X(94, 5,FC_ENTRY(fc_guest_load_cloud_effect)) \
    X(95, 0,FC_ENTRY(fc_guest_load_mission_region)) \
    X(96, 1,FC_ENTRY(fc_guest_load_mission_prop)) \
    X(97, 2,FC_ENTRY(fc_guest_load_permanent_sprite)) \
    X(98, 3,FC_ENTRY(fc_guest_load_actor_fire_config)) \
    X(99, 4,FC_ENTRY(fc_guest_load_player_weapon))

void fc_guest_setupactor(void);
void fc_guest_resume_setupactor_0(void);
void fc_guest_resume_setupactor_1(void);
void fc_guest_resume_setupactor_2(void);
void fc_guest_resume_setupactor_3(void);
void fc_guest_resume_setupactor_4(void);
void fc_guest_resume_setupactor_5(void);
void fc_guest_resume_setupactor_6(void);
void fc_guest_resume_setupactor_7(void);
void fc_guest_resume_setupactor_8(void);
void fc_guest_resume_setupactor_9(void);
void fc_guest_resume_setupactor_10(void);
void fc_guest_resume_setupactor_11(void);
void fc_guest_resume_setupactor_12(void);

#endif

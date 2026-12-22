#ifndef FC_REWRITE_SETUPSVC_H
#define FC_REWRITE_SETUPSVC_H
#include <stdint.h>

void fc_guest_riginit(void);
void fc_guest_rigevent(void);
void fc_guest_rigstop(void);
void fc_guest_rigtouch(void);
void fc_guest_linkinit(void);
void fc_guest_allowuse(void);
void fc_guest_resume_allowuse_0(void);
void fc_guest_resume_allowuse_1(void);
void fc_guest_resume_allowuse_2(void);
void fc_guest_resume_allowuse_3(void);
void fc_guest_resume_allowuse_4(void);
void fc_guest_resume_allowuse_5(void);
void fc_guest_resume_allowuse_6(void);
void fc_guest_resume_allowuse_7(void);
void fc_guest_resume_allowuse_8(void);
void fc_guest_iteminit(void);
void fc_guest_itemapply(void);
void fc_guest_itemaward(void);
void fc_guest_itemnotify(void);
void fc_guest_teleport_init(void);
void fc_guest_sky_captain_init(void);
void fc_guest_deviceinit(void);
void fc_guest_signaltick(void);
void fc_guest_markerinit(void);
void fc_guest_sourcelookup(void);
void fc_guest_pilotinit(void);
void fc_guest_resume_pilotinit_0(void);
void fc_guest_resume_pilotinit_1(void);
void fc_guest_resume_pilotinit_2(void);
void fc_guest_resume_pilotinit_3(void);
void fc_guest_resume_pilotinit_4(void);
void fc_guest_pilotreset(void);
void fc_guest_resume_pilotreset_0(void);
void fc_guest_resume_pilotreset_1(void);
void fc_guest_resume_pilotreset_2(void);
void fc_guest_resume_pilotreset_3(void);
void fc_guest_resume_pilotreset_4(void);
void fc_guest_resume_pilotreset_5(void);
void fc_guest_resume_pilotreset_6(void);
void fc_guest_supplycount(void);
void fc_guest_supplyrefill(void);
void fc_guest_supplycheck(void);
void fc_guest_resume_supplycheck_0(void);
void fc_guest_resume_supplycheck_1(void);
void fc_guest_resume_supplycheck_2(void);
void fc_guest_resume_supplycheck_3(void);

#if defined(FC_TEST_FRAME_TRACE) && FC_TEST_FRAME_TRACE
uint32_t fc_setupsvc_trace_operand(uint32_t address,uint32_t value,unsigned width,unsigned store);
#endif
#if defined(FC_TEST_FRAME_TRACE) && FC_TEST_FRAME_TRACE
void fc_setupsvc_trace_child(uint32_t site,unsigned after);
#endif
#endif

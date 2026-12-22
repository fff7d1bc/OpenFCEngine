#ifndef FC_REWRITE_CONFIGSVC_H
#define FC_REWRITE_CONFIGSVC_H
#include <stdint.h>

void fc_guest_recoveryset(void);
void fc_guest_regsetdword(void);
void fc_guest_recoveryclear(void);
void fc_guest_reggetdword(void);
void fc_guest_volumeload(void);
void fc_guest_volumesave(void);
void fc_guest_prefsload(void);
void fc_guest_prefssave(void);
void fc_guest_reggetvalue(void);
void fc_guest_regsetvalue(void);
void fc_guest_backendname(void);
void fc_guest_backenddevice(void);
void fc_guest_installinit(void);
void fc_guest_installend(void);
void fc_guest_datapath(void);
void fc_guest_installdir(void);
void fc_guest_mediarefresh(void);
void fc_guest_settingsinit(void);
void fc_guest_missionpath(void);
void fc_guest_resolutionpick(void);
void fc_guest_bindingparse(void);
void fc_guest_bindingtext(void);
void fc_guest_bindingsload(void);
void fc_guest_bindingssave(void);
void fc_guest_resume_findbyte_0(void);
void fc_guest_findbyte(void);
void fc_guest_resume_findbyte_1(void);
void fc_guest_resume_findbyte_2(void);
void fc_guest_findtext(void);

#endif

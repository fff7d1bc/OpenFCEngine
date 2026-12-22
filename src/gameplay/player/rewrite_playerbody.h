#ifndef FC_REWRITE_PLAYERBODY_H
#define FC_REWRITE_PLAYERBODY_H
#include <stdint.h>

void fc_guest_playerinitialize(void);
void fc_guest_playerattach(void);
void fc_guest_proxyinitialize(void);
void fc_guest_metersreset(void);
void fc_guest_meterattach(void);
void fc_guest_meterreset(void);
void fc_guest_meterset(void);
void fc_guest_playerfire(void);
void fc_guest_playerhit(void);
void fc_guest_playerimpact(void);
void fc_guest_playertick(void);
void fc_guest_meterupdate(void);
void fc_guest_playerfinalize(void);
void fc_guest_resume_playerfinalize_0(void);
void fc_guest_playerrespawn(void);
void fc_guest_playerdeath(void);
void fc_guest_deathpart(void);
void fc_guest_proxydraw(void);
void fc_guest_proxyglow(void);
void fc_guest_proxybeam(void);

#endif

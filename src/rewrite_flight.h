#ifndef FC_REWRITE_FLIGHT_H
#define FC_REWRITE_FLIGHT_H
#include <stdint.h>

void fc_guest_flightinit(void);
void fc_guest_homepoint(void);
void fc_guest_recovery(void);
void fc_guest_resume_recovery_0(void);
void fc_guest_resume_recovery_1(void);
void fc_guest_resume_recovery_2(void);
void fc_guest_recoveryreset(void);
void fc_guest_recoveryturn(void);
void fc_guest_capvector(void);
void fc_guest_resume_capvector_0(void);
void fc_guest_recoverycheck(void);
void fc_guest_find_actor_by_id(void);
#endif

#ifndef FC_REWRITE_MATHINIT_H
#define FC_REWRITE_MATHINIT_H
#include <stdint.h>

void fc_guest_mathstartup(void);
void fc_guest_testdivision(void);
void fc_guest_divisionprobe(void);
void fc_guest_counterfloor(void);
void fc_guest_roundintegral(void);
void fc_guest_setrounding(void);

#endif

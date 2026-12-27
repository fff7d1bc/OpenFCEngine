#ifndef FC_SOFTWARE_SUBMIT_H
#define FC_SOFTWARE_SUBMIT_H

#include <stdint.h>

void fc_packet_setup(void);
void fc_submit_view(uint32_t view);
void fc_submit_packets(int full_width);

#endif

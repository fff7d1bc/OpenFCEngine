#ifndef FC_REWRITE_VIEWCLIP_H
#define FC_REWRITE_VIEWCLIP_H
#include <stdint.h>
#include <string.h>

static inline float fc_viewclip_float(uint32_t bits) {
    float value;
    memcpy(&value,&bits,sizeof value);
    return value;
}

void fc_guest_clipviewline(void);
void fc_guest_resume_clipviewline_0(void);
void fc_guest_resume_clipviewline_1(void);
void fc_guest_resume_clipviewline_2(void);
void fc_guest_resume_clipviewline_3(void);
void fc_guest_resume_clipviewline_4(void);
void fc_guest_resume_clipviewline_5(void);

#endif

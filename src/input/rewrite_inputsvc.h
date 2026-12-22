#ifndef FC_REWRITE_INPUTSVC_H
#define FC_REWRITE_INPUTSVC_H
#include <stdint.h>

void fc_guest_joycount(void);
void fc_guest_joysetup(void);
void fc_guest_joyrelease(void);
void fc_guest_joyenumerate(void);
void fc_guest_joyacquire(void);
void fc_guest_joyread(void);
void fc_guest_joybutton(void);
void fc_guest_resume_joybutton_0(void);
void fc_guest_resume_joybutton_1(void);
void fc_guest_resume_joybutton_2(void);
void fc_guest_resume_joybutton_3(void);
void fc_guest_inputactions(void);
void fc_guest_inputbinding(void);
void fc_guest_inputrelease(void);
void fc_guest_inputsetup(void);
void fc_guest_inputshortcuts(void);

#endif

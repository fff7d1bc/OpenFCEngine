#ifndef FC_CAMERA_QUERIES_H
#define FC_CAMERA_QUERIES_H
#include <stdint.h>
#include <stddef.h>

/* Each null callback keeps the real operation. */
void fc_test_camera(uint32_t (*draw)(void),
                    void (*update)(uint32_t,uint32_t,uint32_t),
                    void (*shake)(uint32_t,uint32_t),
                    void (*latch)(uint32_t,uint32_t));
void fc_prepare_camera_heights(void);
void fc_start_camera(uint32_t actor,unsigned mode);
void fc_update_camera(uint32_t actor,uint32_t elapsed,uint32_t steps);
#endif

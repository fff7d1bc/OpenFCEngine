#ifndef FC_NATIVE_LIFETIME_H
#define FC_NATIVE_LIFETIME_H
#include <stdint.h>

typedef struct {
    uint32_t step,rows,columns,vertices,faces;
} FcAreaMeshLayout;

FcAreaMeshLayout fc_area_mesh_layout(int16_t requested);
uint32_t fc_region_layer(int8_t selector);
int fc_cloud_bands(int8_t value);
uint32_t fc_norm_table_entry(uint32_t root,int scale);

typedef uint32_t (*FcHeightByte)(uint32_t address);
typedef struct {
    int32_t center,filtered;
} FcFieldSample;

static inline int32_t fc_field_height(FcFieldSample sample) {
    return sample.filtered>sample.center?sample.filtered:sample.center;
}
int32_t fc_section_peak(FcHeightByte read,uint32_t source);
FcFieldSample fc_field_sample(FcHeightByte read,uint32_t previous,uint32_t row,
                              uint32_t next,int edge);
#endif

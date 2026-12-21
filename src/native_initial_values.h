#ifndef FC_NATIVE_INITIAL_VALUES_H
#define FC_NATIVE_INITIAL_VALUES_H

#include "native_initial_controls.h"
#include "native_initial_geometry.h"
#include "native_initial_host.h"
#include "native_initial_language.h"
#include "native_initial_menus.h"
#include "native_initial_raster.h"
#include "native_initial_runtime.h"

/* image starts at simulated address 0x400000. The VM has reserved and
   zeroed the storage. The only copied resource here is the command
   window. Finish the mutable defaults before exposing the module. */
static inline void fc_initial_values(unsigned char *image) {
    fc_init_host(image);
    fc_init_runtime(image);
    fc_init_language(image);
    fc_init_menus(image);
    fc_init_controls(image);
    fc_init_geometry(image);
    fc_init_raster(image);
}

#endif

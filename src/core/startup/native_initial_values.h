#ifndef FC_NATIVE_INITIAL_VALUES_H
#define FC_NATIVE_INITIAL_VALUES_H

#include "native_initial_controls.h"
#include "native_initial_geometry.h"
#include "native_initial_host.h"
#include "native_initial_language.h"
#include "native_initial_menus.h"
#include "native_initial_raster.h"

/* Fill the cleared world records in dependency order. The menu and
   control tables both point into the text slots set up by fc_init_language. */
static inline void fc_initial_values(unsigned char *image) {
    fc_init_host(image);
    fc_init_language(image);
    fc_init_menus(image);
    fc_init_controls(image);
    fc_init_geometry(image);
    fc_init_raster(image);
}

#endif

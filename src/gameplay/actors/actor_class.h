/* Values in actor records. Several can use the same handler, and
   locally created parts need no class-table entry. The names reflect
   common roles. Class 8 is one turret family. Class 28 can drive both
   a PA Dreadnought and a Hell's Gate objective turret. */
#ifndef FC_ACTOR_CLASS_H
#define FC_ACTOR_CLASS_H
#include <stdint.h>

/* These Cact records supply data such as weapon definitions. Csac
   templates never take this route. Keep the unsigned subtraction so
   classes below the first loader fall outside the range too. */
enum { FC_CACT_SETUP_FIRST=87, FC_CACT_SETUP_COUNT=13 };
static inline uint32_t fc_cact_setup_index(uint32_t actor_class) {
    return actor_class-FC_CACT_SETUP_FIRST;
}

enum {
    FC_CLASS_PLAYER=1, FC_CLASS_SHOT=2, FC_CLASS_BREAKUP=4, FC_CLASS_ANIMATED=5,
    FC_CLASS_SPLIT=7, FC_CLASS_TURRET=8, FC_CLASS_AIRCRAFT=9,
    FC_CLASS_MOVING_SUPPORT=10, FC_CLASS_LINKED_MODEL=11,
    FC_CLASS_CONTACT_TRIGGER=14, FC_CLASS_MINE=15, FC_CLASS_PLAYER_PROXY=18,
    FC_CLASS_CARRIER=20, FC_CLASS_COMPOUND_PART=21, FC_CLASS_REMAINS=23,
    FC_CLASS_SQUAD=28, FC_CLASS_CAPTURE=36, FC_CLASS_CAPTAIN=37, FC_CATALOG_CLASSES=80
};

/* Both factories query size before allocating and installing the
   current handler. The active pass reports negative health. A sweep releases
   an actor only after its ID has been cleared. These methods can run
   on different ticks and the class decides how to handle each one. */
enum {
    FC_ACTOR_SIZE_METHOD=1, FC_ACTOR_INIT_METHOD=2,
    FC_ACTOR_DRAW_METHOD=3, FC_ACTOR_DEATH_METHOD=4, FC_ACTOR_RELEASE_METHOD=5,
    FC_ACTOR_TICK_METHOD=6, FC_ACTOR_QUERY_METHOD=10
};
#endif

#ifndef FC_NATIVE_TRAVEL_H
#define FC_NATIVE_TRAVEL_H
#include <stdint.h>

typedef struct {
    uint32_t distance; /* Unwrapped separation for the dead zone. */
    uint32_t raw;      /* Next heading before the caller wraps it. */
} FcTravelTurn;

FcTravelTurn fc_travel_turn(uint32_t from,uint32_t to,uint32_t elapsed);
uint32_t fc_travel_clip(uint32_t draw);
int fc_travel_clear(uint32_t clip);

typedef enum {
    FC_ROUTE_COMMAND, FC_ROUTE_MODE, FC_ROUTE_HOLD, FC_ROUTE_GATE,
    FC_ROUTE_SPEED, FC_ROUTE_SKIP, FC_ROUTE_NEXT
} FcRouteCommand;
FcRouteCommand fc_route_command(uint32_t code);
uint32_t fc_route_rate(uint32_t value);

typedef struct {
    uint32_t projection,denominator,scaled,product;
} FcFollowAlignment;
FcFollowAlignment fc_follow_alignment(uint32_t dot,uint32_t length);

uint32_t fc_capture_radius(uint32_t trigger,uint32_t reach);
uint32_t fc_capture_side(uint32_t first_team,uint32_t entrant);

typedef struct { uint32_t step,bias; } FcDriveStep;
FcDriveStep fc_drive_step(uint32_t rate,uint32_t elapsed);
typedef struct { int32_t actual; int16_t target; } FcDriveSpeed;
uint32_t fc_drive_adjust(FcDriveSpeed speed,uint32_t step);
uint32_t fc_drive_pitch(uint32_t angle);
uint32_t fc_drive_limit(uint32_t difference);
uint32_t fc_drive_corner_factor(uint32_t turn,uint32_t limit);
uint32_t fc_drive_fraction(uint32_t length,uint32_t progress);
#endif

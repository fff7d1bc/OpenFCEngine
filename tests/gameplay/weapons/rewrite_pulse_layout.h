/* Up to four sources can hold pulses. Each stores the owner's ID to
   detect a recycled actor slot, plus its own pose and twelve endpoints.
   The dome has separate drawing and direction flags. Offsets are bytes. */
#ifndef FC_REWRITE_PULSE_LAYOUT_H
#define FC_REWRITE_PULSE_LAYOUT_H

enum {
    PC_PULSE_SLOTS=0x4a2c98, PC_PULSE_SLOT_COUNT=4,
    PC_PULSE_SLOT_END=PC_PULSE_SLOTS+4*PC_PULSE_SLOT_COUNT
};

enum {
    PC_PULSE_DOME=0, PC_PULSE_OWNER=4, PC_PULSE_OWNER_ID=8,
    PC_PULSE_DEADLINE=12, PC_PULSE_INTERVAL=16, PC_PULSE_NEXT_DRAIN=20, /* 300 Hz */
    PC_PULSE_BASIS=24, PC_PULSE_FORWARD=PC_PULSE_BASIS+24,
    PC_PULSE_X=60, PC_PULSE_Y=64, PC_PULSE_Z=68,
    PC_PULSE_RADIUS=72, PC_PULSE_VELOCITY=74, PC_PULSE_GOAL=76, /* i16 */
    PC_PULSE_BOX_LIMIT=78, PC_PULSE_AMOUNT=80,
    PC_PULSE_FLAGS=82, PC_PULSE_WEAPON_SLOT=84,
    PC_PULSE_ENDPOINTS=88, PC_PULSE_ENDPOINT_COUNT=12,
    PC_PULSE_COLOR=424, PC_PULSE_FLASH_COLOR=427, PC_PULSE_FLASH_DRAWS=430,
    PC_PULSE_BYTES=432
};

/* Each axis has two signed angles. TURN selects the lane to write.
   Flip it after the strand is emitted. PENDING is independent of TURN. */
enum {
    PC_ENDPOINT_DX=0, PC_ENDPOINT_DY=4, PC_ENDPOINT_DZ=8,
    PC_ENDPOINT_ANGLE_Y=12, PC_ENDPOINT_ANGLE_X=16,
    PC_ENDPOINT_DEADLINE=20, PC_ENDPOINT_TURN=24, PC_ENDPOINT_FLAGS=25,
    PC_ENDPOINT_BYTES=28, PC_PULSE_ENDPOINT_BYTES=PC_PULSE_ENDPOINT_COUNT*PC_ENDPOINT_BYTES,
    PC_PULSE_FIRST_ENDPOINT_FLAGS=PC_PULSE_ENDPOINTS+PC_ENDPOINT_FLAGS
};
_Static_assert(PC_PULSE_ENDPOINTS+PC_PULSE_ENDPOINT_BYTES==PC_PULSE_COLOR,
               "the endpoint array ends where the pulse colors begin");

/* A boosted shot enables links on the pulse and clears the forward
   restriction on its dome. The same bit value has different owners. */
enum {
    PC_PULSE_ACTIVE=1, PC_PULSE_LINKS=4,
    PC_ENDPOINT_PENDING=1
};
#endif

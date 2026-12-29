/* The route directory and offsets within a graph, a vehicle's motion
   state and its actor. These are distinct records even when the same
   offsets hold three components in both. */
#ifndef FC_REWRITE_ROUTE_LAYOUT_H
#define FC_REWRITE_ROUTE_LAYOUT_H
#include "gameplay/actors/rewrite_actor_layout.h"

/* A scripted camera follows the center actor's route heading. */
enum { PC_CENTER_ROUTE=160 };

enum {
    FC_NODE_CLOSED=2,
    PC_GRAPH_TABLE=0x4a2b60, PC_GRAPH_COUNT=0x4a2be0,
    PC_ROUTE_COUNT=2,                 /* signed halfword */
    PC_ROUTE_NODES=4, PC_NODE_BYTES=12,
    PC_NODE_LINKS=0,                  /* three 10-bit indices and two flags */
    PC_NODE_TAIL=4,                   /* fourth index, low nibble is traffic */
    /* The three signed halfwords change meaning during load. */
    PC_FILE_NODE_Z=6, PC_FILE_NODE_X=8, PC_FILE_NODE_HEIGHT=10,
    PC_NODE_X=6, PC_NODE_Y=8, PC_NODE_Z=10  /* resolved world positions >> 8 */
};
static inline uint32_t pc_route_graph_slot(uint32_t index) {
    return PC_GRAPH_TABLE+4*index;
}
static inline uint32_t pc_route_node(uint32_t graph,uint32_t index) {
    return graph+PC_ROUTE_NODES+index*PC_NODE_BYTES;
}

/* Route configuration copied into the live state. Halfwords except
   for the mode byte. The rate fields use units per 300 ticks. */
enum {
    PC_ROUTE_CFG_FLAGS=0, PC_ROUTE_CFG_SPEED=2, PC_ROUTE_CFG_HEIGHT=4,
    PC_ROUTE_CFG_FACTOR=6, PC_ROUTE_CFG_ACCEL=8, PC_ROUTE_CFG_DECEL=10,
    PC_ROUTE_CFG_THRESHOLD=12, PC_ROUTE_CFG_RANGE=14,
    PC_ROUTE_CFG_SELECTOR=16, PC_ROUTE_CFG_MODE=18
};

/* Signed halfwords unless stated otherwise. Positions, link deltas and
   lengths use graph units. Progress keeps eight more fractional bits. */
enum {
    PC_ROUTE_GRAPH=0,                 /* pointer to graph header */
    PC_ROUTE_X=4, PC_ROUTE_Y=6, PC_ROUTE_Z=8,
    PC_ROUTE_DX=10, PC_ROUTE_DY=12, PC_ROUTE_DZ=14,
    PC_ROUTE_NEXT_DX=16, PC_ROUTE_NEXT_DY=18, PC_ROUTE_NEXT_DZ=20,
    PC_ROUTE_BLEND=22,                /* three corner corrections */
    PC_ROUTE_PROGRESS=28,             /* i32 */
    PC_ROUTE_LENGTH=32, PC_ROUTE_NEXT_LENGTH=34, PC_ROUTE_TURN_EXTENT=36,
    PC_ROUTE_HEIGHT=38,               /* offset converted to world units by << 4 */
    PC_ROUTE_YAW_CHANGE=40, PC_ROUTE_TURN_SCALE=42, PC_ROUTE_PITCH_CHANGE=44,
    PC_ROUTE_RANGE=46,                /* actor search radius before << 4 */
    PC_ROUTE_SPEED=48, PC_ROUTE_TARGET_SPEED=50, PC_ROUTE_SPEED_FACTOR=52,
    PC_ROUTE_ACCEL=54, PC_ROUTE_DECEL=56,
    PC_ROUTE_DRAW_THRESHOLD=58,       /* compared against a 12-bit draw */
    PC_ROUTE_FLAGS=60,                /* u32 including mode and turn flags */
    PC_ROUTE_TIMER=64, PC_ROUTE_SELECTOR=66,
    PC_ROUTE_CURRENT=68, PC_ROUTE_NEXT=70, PC_ROUTE_PREVIOUS=72, PC_ROUTE_OLDER=74,
    PC_ROUTE_START_YAW=76, PC_ROUTE_YAW=78, PC_ROUTE_NEXT_YAW=80,
    PC_ROUTE_START_PITCH=82, PC_ROUTE_PITCH=84, PC_ROUTE_NEXT_PITCH=86,
    PC_ROUTE_BANK=88, PC_ROUTE_BANK_AMOUNT=90,
    PC_ROUTE_TARGET=92, PC_ROUTE_TARGET_ID=96,  /* pointer and full u32 ID */
    /* i32 facing components followed by the next segment's i32 vector */
    PC_ROUTE_DIRECTION_X=100, PC_ROUTE_DIRECTION_Y=104, PC_ROUTE_DIRECTION_Z=108,
    PC_ROUTE_NEXT_X=112, PC_ROUTE_NEXT_Y=116, PC_ROUTE_NEXT_Z=120
};

/* Current segment vector and speed are on the vehicle actor, all i32. */
enum {
    PC_VEHICLE_DIRECTION_X=120, PC_VEHICLE_DIRECTION_Y=124, PC_VEHICLE_DIRECTION_Z=128,
    PC_VEHICLE_SPEED=132
};
#endif

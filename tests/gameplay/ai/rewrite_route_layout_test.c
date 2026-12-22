/* Independent byte records for the graph, vehicle and motion state.
   Never cast a live record to one of these test types. */
#include <assert.h>
#include <stddef.h>
#include "gameplay/ai/rewrite_route_layout.h"

#define FIELD(type,member,value) \
    _Static_assert(offsetof(type,member)==(value),#type "." #member)
typedef struct { uint32_t packed; uint16_t tail; int16_t x,y,z; } Node;
typedef struct { uint16_t reserved; int16_t count; Node nodes[2]; } Graph;
_Static_assert(sizeof(Node)==PC_NODE_BYTES,"node size");
FIELD(Graph,count,PC_ROUTE_COUNT);
FIELD(Graph,nodes,PC_ROUTE_NODES);
FIELD(Node,packed,PC_NODE_LINKS);
FIELD(Node,tail,PC_NODE_TAIL);
FIELD(Node,x,PC_NODE_X);
FIELD(Node,y,PC_NODE_Y);
FIELD(Node,z,PC_NODE_Z);

typedef struct { uint32_t packed; uint16_t tail; int16_t z,x,height; } FileNode;
_Static_assert(sizeof(FileNode)==sizeof(Node),"graph nodes convert in place");
FIELD(FileNode,z,PC_FILE_NODE_Z);
FIELD(FileNode,x,PC_FILE_NODE_X);
FIELD(FileNode,height,PC_FILE_NODE_HEIGHT);

typedef struct {
    uint16_t flags;
    int16_t speed,height,factor,accel,decel,threshold,range,selector;
    uint8_t mode;
} Config;
#define CONFIG(member,name) FIELD(Config,member,PC_ROUTE_CFG_##name)
CONFIG(flags,FLAGS);
CONFIG(speed,SPEED);
CONFIG(height,HEIGHT);
CONFIG(factor,FACTOR);
CONFIG(accel,ACCEL);
CONFIG(decel,DECEL);
CONFIG(threshold,THRESHOLD);
CONFIG(range,RANGE);
CONFIG(selector,SELECTOR);
CONFIG(mode,MODE);

typedef struct {
    uint32_t graph;
    int16_t start[3],delta[3],next_delta[3],blend[3];
    int32_t progress;
    int16_t length,next_length,extent,height,yaw_change,scale,pitch_change,range;
    int16_t speed,target_speed,factor,accel,decel,threshold;
    uint32_t flags;
    int16_t timer,selector,current,next,previous,older;
    int16_t yaw[3],pitch[3],bank,amount;
    uint32_t target,id;
    int32_t facing[3],direction[3];
} Motion;
#define ROUTE(member,name) FIELD(Motion,member,PC_ROUTE_##name)
ROUTE(graph,GRAPH);
ROUTE(start[0],X);
ROUTE(start[1],Y);
ROUTE(start[2],Z);
ROUTE(delta[0],DX);
ROUTE(delta[1],DY);
ROUTE(delta[2],DZ);
ROUTE(next_delta[0],NEXT_DX);
ROUTE(next_delta[1],NEXT_DY);
ROUTE(next_delta[2],NEXT_DZ);
ROUTE(blend,BLEND);
ROUTE(progress,PROGRESS);
ROUTE(length,LENGTH);
ROUTE(next_length,NEXT_LENGTH);
ROUTE(extent,TURN_EXTENT);
ROUTE(height,HEIGHT);
ROUTE(yaw_change,YAW_CHANGE);
ROUTE(scale,TURN_SCALE);
ROUTE(pitch_change,PITCH_CHANGE);
ROUTE(range,RANGE);
ROUTE(speed,SPEED);
ROUTE(target_speed,TARGET_SPEED);
ROUTE(factor,SPEED_FACTOR);
ROUTE(accel,ACCEL);
ROUTE(decel,DECEL);
ROUTE(threshold,DRAW_THRESHOLD);
ROUTE(flags,FLAGS);
ROUTE(timer,TIMER);
ROUTE(selector,SELECTOR);
ROUTE(current,CURRENT);
ROUTE(next,NEXT);
ROUTE(previous,PREVIOUS);
ROUTE(older,OLDER);
ROUTE(yaw[0],START_YAW);
ROUTE(yaw[1],YAW);
ROUTE(yaw[2],NEXT_YAW);
ROUTE(pitch[0],START_PITCH);
ROUTE(pitch[1],PITCH);
ROUTE(pitch[2],NEXT_PITCH);
ROUTE(bank,BANK);
ROUTE(amount,BANK_AMOUNT);
ROUTE(target,TARGET);
ROUTE(id,TARGET_ID);
ROUTE(facing[0],DIRECTION_X);
ROUTE(facing[1],DIRECTION_Y);
ROUTE(facing[2],DIRECTION_Z);
ROUTE(direction[0],NEXT_X);
ROUTE(direction[1],NEXT_Y);
ROUTE(direction[2],NEXT_Z);

typedef struct { uint8_t prefix[120]; int32_t direction[3],speed; } Vehicle;
FIELD(Vehicle,direction[0],PC_VEHICLE_DIRECTION_X);
FIELD(Vehicle,direction[1],PC_VEHICLE_DIRECTION_Y);
FIELD(Vehicle,direction[2],PC_VEHICLE_DIRECTION_Z);
FIELD(Vehicle,speed,PC_VEHICLE_SPEED);

int main(void) {
    assert(pc_route_graph_slot(0)==0x4a2b60 && pc_route_graph_slot(31)==0x4a2bdc);
    assert(PC_GRAPH_COUNT==0x4a2be0);
    assert(pc_route_node(0x1000,1)+PC_NODE_TAIL==0x1014);
    assert(pc_route_node(0x1000,1022)+PC_NODE_Z==0x3ff6);
    /* Route initialization continues to read the pose on a failed pick. */
    assert(pc_route_node(0x1000,(uint32_t)-2)==0xfec);
    return 0;
}

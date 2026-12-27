/* Stream order determines when relative references acquire a base.
   A control record can freeze the tail until play ends. */
#include "mission_catalogue.h"
#include <stdio.h>
#include "descriptor_list.h"
#include "game_pool.h"
#include "game_stream.h"
#include "native_lifetime.h"
#include "platform/records.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/rewrite_actor_order.h"
#include "gameplay/ai/rewrite_route_layout.h"
#include "gameplay/physics/floor.h"
#include "gameplay/missions/native_progression.h"
#include "gameplay/rewrite_session_layout.h"
#include "rendering/effects/rewrite_sprite_layout.h"
#include "math/native_rng.h"
#include "math/native_vector.h"

static uint32_t first,last;

void fc_reset_resource_queue(void) {
    first=last=0;
}

void fc_poll_resource_queue(void) {
    for (uint32_t item=fc_poll_resource(1);item;item=fc_poll_resource(0)) {
        fc_set_u32(item+PC_RESOURCE_NEXT,0);
        fc_set_u32(item+PC_RESOURCE_PREVIOUS,last);
        if (last) fc_set_u32(last+PC_RESOURCE_NEXT,item);
        else first=item;
        last=item;
    }
}

static uint32_t remove_first(void) {
    uint32_t item=first;
    first=fc_get_u32(item+PC_RESOURCE_NEXT);
    if (first) fc_set_u32(first+PC_RESOURCE_PREVIOUS,0);
    else last=0;
    return item;
}

uint32_t fc_take_resource(void) {
    if (!first || fc_get_u32(PC_PHASE)==FC_PHASE_PLAY) return 0;
    uint32_t item=remove_first();
    for (unsigned i=0;i<3;i++) {
        uint32_t field=pc_resource_offset_slot(item,i);
        fc_set_u32(field,fc_get_u32(field)+fc_get_u32(PC_RPNS_BASE));
    }
    return item;
}

void fc_reject_resource_queue(void) {
    while (first) fc_pool_free(remove_first());
    fc_set_u32(PC_PHASE,FC_PHASE_LEAVE);
}

static int register_once(uint32_t resource) {
    if (fc_has_descriptor(resource)) {
        fc_discard_duplicate(resource);
        return 0;
    }
    fc_set_u32(resource+8,0);
    fc_add_descriptor(resource);
    return 1;
}

void fc_load_sprite_sequence(uint32_t resource) {
    if (!register_once(resource)) return;
    uint32_t bitmaps=fc_get_u32(resource)+8;
    fc_set_u32(PC_SPRITE_TYPE_COUNT,fc_get_u32(bitmaps));
    fc_set_u32(PC_SPRITE_BITMAPS,bitmaps);
}

static void resolve_graph_node(uint32_t node) {
    /* The file stores Z, X and a selector. Save both coordinates before
       replacing those same fields with the runtime X, Y, Z triple. */
    uint32_t x=(uint32_t)(int16_t)fc_get_u16(node+PC_FILE_NODE_X);
    uint32_t z=(uint32_t)(int16_t)fc_get_u16(node+PC_FILE_NODE_Z);
    uint32_t raw=(uint32_t)(int16_t)fc_get_u16(node+PC_FILE_NODE_HEIGHT);
    uint32_t point[3]={x<<8,0,z<<8};
    unsigned layer=raw&15;
    uint32_t y=layer==5 ? raw<<4 : fc_ranked_floor(point,(int32_t)fc_region_layer(layer));
    fc_set_u16(node+PC_NODE_X,x);
    fc_set_u16(node+PC_NODE_Y,fc_shift_signed(y+127,8));
    fc_set_u16(node+PC_NODE_Z,z);
    fc_set_u8(node+PC_NODE_TAIL,fc_get_u8(node+PC_NODE_TAIL)&0xf0);
}

void fc_load_route_graph(uint32_t resource) {
    if (!register_once(resource)) return;
    uint32_t graph=fc_get_u32(resource)+PC_CHUNK_HEADER_BYTES;
    uint32_t slot=fc_get_u32(PC_GRAPH_COUNT);
    fc_set_u32(pc_route_graph_slot(slot),graph);
    fc_set_u32(PC_GRAPH_COUNT,slot+1);
    int nodes=(int16_t)fc_get_u16(graph+PC_ROUTE_COUNT);
    for (int i=0;i<nodes;i++) resolve_graph_node(pc_route_node(graph,i));
}

static void prepare_period(uint32_t order) {
    uint16_t period=(uint16_t)(5*fc_get_u16(order+PC_ORDER_PERIOD));
    fc_set_u16(order+PC_ORDER_LIVE,0);
    fc_set_u16(order+PC_ORDER_PERIOD,period);
    uint16_t delay;
    if ((int16_t)period<0) {
        delay=(uint16_t)(0u-period);
        fc_set_u16(order+PC_ORDER_PERIOD,delay);
    } else {
        /* Zero still advances the shared primary stream. */
        uint32_t draw=fc_random_primary();
        delay=period ? draw%period : 0;
    }
    fc_set_u16(order+PC_ORDER_TIME,delay);
}

int fc_read_actor_resource(uint32_t item,FcActorResource *actor) {
    uint32_t start=fc_get_u32(item),bytes=fc_get_u32(item+32),id=fc_get_u32(item+PC_RESOURCE_ID);
    if (!fc_game_readable(start,bytes)) return 0;
    *actor=(FcActorResource){.item=item};
    for (uint32_t offset=0;offset<bytes;) {
        if (bytes-offset<PC_CHUNK_HEADER_BYTES) return 0;
        uint32_t chunk=start+offset;
        uint32_t length=fc_get_u32(chunk+PC_CHUNK_SPAN);
        if (length<PC_CHUNK_HEADER_BYTES || length>bytes-offset) return 0;
        offset+=length;
        if (fc_get_u32(chunk+8)!=id) continue;
        switch (fc_get_u32(chunk)) {
        case 0x74414354: /* tACT */
            if (actor->definition || length==PC_CHUNK_HEADER_BYTES) return 0;
            actor->definition=chunk+8;
            actor->bytes=length-8;
            break;
        case 0x6152534c: /* aRSL */
            if (actor->references || (length-PC_CHUNK_HEADER_BYTES)%8) return 0;
            actor->references=chunk+8;
            actor->count=(length-PC_CHUNK_HEADER_BYTES)/8;
            break;
        case 0x74534143: /* tSAC */
            if (actor->order || length<PC_ORDER_REQUEST+16) return 0;
            actor->order=chunk;
            break;
        }
    }
    return actor->definition!=0;
}

int fc_reject_actor_resource(uint32_t resource,const char *reason) {
    fprintf(stderr,"Cannot load mission actor %u (%s)\n",fc_get_u32(resource+PC_RESOURCE_ID),reason);
    fc_pool_free(resource);
    return 0;
}

uint32_t fc_resolve_actor_references(const FcActorResource *actor) {
    uint32_t table=actor->references;
    fc_set_u32(table,actor->count);
    for (uint32_t i=0;i<actor->count;i++) {
        uint32_t slot=table+8+8*i;
        uint32_t key=fc_get_u32(slot);
        if (key) fc_set_u32(slot,fc_find_descriptor(fc_get_u32(slot-4),key));
    }
    return table;
}

int fc_load_actor_template(uint32_t resource) {
    FcActorResource actor;
    if (!fc_read_actor_resource(resource,&actor) || !actor.order || !actor.references)
        return fc_reject_actor_resource(resource,"incomplete template");
    fc_add_descriptor(resource);
    uint32_t table=fc_get_u32(PC_ORDER_TABLE);
    uint32_t count=fc_get_u32(table);
    fc_set_u32(table+4+4*count,resource);
    fc_set_u32(table,count+1);
    uint32_t order=actor.order;
    fc_set_u32(resource+PC_ORDER_DESCRIPTOR,order);
    fc_set_u32(resource+8,0);
    prepare_period(order);
    fc_set_u32(order+PC_ORDER_CONDITION,resource+56);
    fc_set_u32(order+PC_ORDER_ACTION,resource+56+fc_get_u32(resource+48));

    fc_set_u32(order+PC_ORDER_TEMPLATE,actor.definition);
    fc_set_u32(order+PC_ORDER_REQUEST+4,fc_resolve_actor_references(&actor));
    uint32_t actor_class=fc_get_u8(actor.definition+4);
    fc_set_u32(order+PC_ORDER_REQUEST,fc_actor_handler(actor_class));
    fc_set_u32(order+PC_ORDER_REQUEST+12,resource);
    return 1;
}

/* Active actor iteration, creation, retirement and contact processing. */
#include "gameplay/rewrite_session_layout.h"
#include "rendering/effects/actor_effects.h"
#include "gameplay/weapons/native_projectile.h"
#include "gameplay/actors/actor_factory.h"
#include "gameplay/physics/model_contact.h"
#include "resources/actor_data.h"
#include "resources/level_terrain.h"
#include "resources/game_pool.h"
#include "gameplay/scripts/rewrite_expression.h"
#include "resources/descriptor_list.h"
#include "gameplay/actors/actor_lifecycle.h"
#include "gameplay/actors/actor_callbacks.h"
#include "core/play_session.h"
#include "native_schedsvc.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "rendering/view/rewrite_view_layout.h"
#include "actor_class.h"
#include "force_release.h"
#include "gameplay/scripts/native_commands.h"
#include "math/native_vector.h"
#include "platform/records.h"
#include "native_actor_selection.h"
#include "gameplay/scripts/rewrite_message_layout.h"
#include "rewrite_actor_layout.h"
#include "rewrite_actor_order.h"
#include "gameplay/ai/rewrite_aircraft_layout.h"

#define ACTIVE_COUNT PC_ACTIVE_COUNT
#define ACTIVE_SLOTS PC_ACTIVE_SLOTS

/* Nearest actor and signed distance in units of 256. Method 13
   consumes this pair before the next search starts. */
enum { PC_CONTACT_NEAREST=136, PC_CONTACT_GAP=144 };

/* Initialization, a paired contact or a script may replace the handler.
   Resolve it from the live instance immediately before each delivery. */
static inline uint32_t actor_message(FcActorMessage message) {
    return fc_actor_dispatch(fc_get_u32(message.actor+PC_ACTOR_METHOD),message);
}

void fc_publish_actor_palette(void) {
    FcPalettePulse p=fc_actor_pulse(fc_get_u32(PC_MISSION_CLOCK));
    fc_set_u32(pc_actor_colour_slot(17),p.pulse);
    fc_set_u32(pc_actor_colour_slot(18),p.tint);
    fc_set_u32(pc_actor_colour_slot(19),p.full);
}

void fc_broadcast_active(uint32_t method,uint32_t argument,uint32_t extra) {
    /* Take the length once. Handlers can change the next array element. */
    int32_t count=(int32_t)fc_get_u32(ACTIVE_COUNT);
    FcFieldRelease release={0};
    for (int32_t i=0;i<count;++i) {
        uint32_t actor=fc_get_u32(ACTIVE_SLOTS+4u*i);
        if (!fc_active_identity(fc_get_u32(actor+PC_ACTOR_ID))) continue;
        enum FcActorHandler kind=fc_get_u32(actor+PC_ACTOR_METHOD);
        FcActorMessage message=fc_actor_message(method,actor,argument,extra);
        if (method==FC_ACTOR_TICK_METHOD) fc_field_before_actor(&release,kind,&message);
        fc_actor_dispatch(kind,message);
    }
}

static void process_actor_health(uint32_t actor) {
    uint16_t health=fc_get_u16(actor+PC_ACTOR_HEALTH);
    uint32_t flags=fc_actor_dying(health)?0:fc_get_u32(actor+PC_ACTOR_FLAGS);
    FcActiveUpdate update=fc_active_update(health,flags);
    if (update.event==FC_ACTIVE_DEATH) {
        actor_message(fc_actor_message(FC_ACTOR_DEATH_METHOD,actor,0,0));
    } else if (update.event==FC_ACTIVE_SIGNAL) {
        /* Consume the notice before looking up the damage channels.
           The publication callback can set another notice. */
        fc_set_u32(actor+PC_ACTOR_FLAGS,update.flags);
        uint8_t kind=fc_get_u8(actor+PC_ACTOR_DAMAGE_KIND);
        fc_publish_injury_effects(actor,fc_impact_damage_mask(kind));
    }
}

void fc_process_active(void) {
    /* Unlike broadcast, reread the count as well as the next slot.
       Either callback can change the active list. */
    for (int32_t i=0;i<(int32_t)fc_get_u32(ACTIVE_COUNT);++i) {
        uint32_t actor=fc_get_u32(ACTIVE_SLOTS+4u*i);
        if (fc_active_identity(fc_get_u32(actor+PC_ACTOR_ID))) process_actor_health(actor);
    }
}

void fc_notify_nearest(void) {
    int32_t count=(int32_t)fc_get_u32(ACTIVE_COUNT);
    for (int32_t i=0;i<count;++i) {
        uint32_t actor=fc_get_u32(ACTIVE_SLOTS+4u*i);
        if ((int32_t)fc_get_u32(actor+PC_ACTOR_ID)<=0) continue;
        if (!fc_get_u32(actor+PC_CONTACT_NEAREST)) continue;
        actor_message(fc_actor_message(FC_PAIR_NEAREST_METHOD,actor,0,0));
        fc_set_u32(actor+PC_CONTACT_NEAREST,0);
        fc_set_u16(actor+PC_CONTACT_GAP,0x7f00);
    }
}

void fc_append_actor(uint32_t actor) {
    uint32_t tail=fc_get_u32(PC_ACTOR_TAIL);
    fc_set_u32(pc_actor_link_after(tail),actor);
    fc_set_u32(PC_ACTOR_TAIL,actor);
    fc_set_u32(actor+PC_ACTOR_NEXT,0);
}

/* Allocate identities before initialization. An initializer sees its own
   number and may create more actors before this one reaches the list. */
static void assign_actor_serial(uint32_t actor) {
    uint32_t id=fc_get_u32(PC_ACTOR_SERIAL)+1;
    fc_set_u32(PC_ACTOR_SERIAL,id);
    fc_set_u32(actor+PC_ACTOR_ID,id);
}

uint32_t fc_allocate_actor(uint32_t bytes) {
    uint32_t actor=fc_pool_alloc(bytes,3);
    assign_actor_serial(actor);
    fc_append_actor(actor);
    return actor;
}

static enum FcActorHandler creation_handler(FcActorMessage init) {
    if (init.request) return init.request->target;
    if (init.setup) return init.setup->target;
    return fc_get_u32(init.argument);
}

static uint32_t make_actor(FcActorMessage init) {
    /* The packed handler can change during allocation. The initialization
       callback can append an actor, so read the tail only after it returns. */
    enum FcActorHandler target=creation_handler(init);
    uint32_t size=fc_actor_dispatch(target,fc_actor_message(FC_ACTOR_SIZE_METHOD,0,0,0));
    uint32_t actor=fc_pool_alloc(size,3);
    fc_set_u32(actor+PC_ACTOR_METHOD,creation_handler(init));
    assign_actor_serial(actor);
    init.actor=actor;
    actor_message(init);
    fc_append_actor(actor);
    return actor;
}

uint32_t fc_create_actor(uint32_t request) {
    return make_actor(fc_actor_message(FC_ACTOR_INIT_METHOD,0,request,0));
}

uint32_t fc_create_local_actor(const FcActorRequest *request) {
    return make_actor(fc_init_message(0,request));
}

uint32_t fc_create_setup_actor(const FcActorSetup *setup) {
    return make_actor((FcActorMessage){.method=FC_ACTOR_INIT_METHOD,.setup=setup});
}

uint32_t fc_create_ordered_actor(uint32_t request) {
    uint32_t actor=fc_create_actor(request);
    /* Read both fields from the linked record. */
    uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS)|FC_ACTOR_ORDERED;
    fc_set_u32(actor+PC_ACTOR_FLAGS,flags);
    return fc_get_u32(actor+PC_ACTOR_ID);
}

static inline void increment_actor_count(uint32_t p) {
    uint32_t value=fc_get_u16(p);
    fc_set_u16(p,value+1);
}

typedef struct { uint32_t descriptor,definition,player; } ActorRequest;

static void request_remaining(void *ctx,uint16_t remaining) {
    ActorRequest *request=ctx;
    fc_set_u16(request->descriptor+PC_ORDER_REMAINING,remaining);
}
static void request_live(void *ctx) {
    ActorRequest *request=ctx;
    increment_actor_count(request->descriptor+PC_ORDER_LIVE);
}
static uint32_t request_mode(void *ctx) {
    (void)ctx;
    return fc_get_u32(fc_get_u32(PC_SESSION)+PC_SESSION_MODE);
}
static void request_create(void *ctx) {
    ActorRequest *request=ctx;
#ifdef FC_TEST_ORDERED
    extern uint32_t fc_test_create_ordered(uint32_t request);
    fc_test_create_ordered(request->descriptor+PC_ORDER_REQUEST);
#else
    fc_create_ordered_actor(request->descriptor+PC_ORDER_REQUEST);
#endif
}
static void request_action(void *ctx) {
    ActorRequest *request=ctx;
    uint32_t action=fc_get_u32(request->descriptor+PC_ORDER_ACTION);
    fc_run_expression(action,0,UINT32_MAX,0);
}
static int request_player(void *ctx,unsigned slot) {
    ActorRequest *request=ctx;
    uint32_t player=fc_get_u32(pc_order_player(slot));
    if (!player) return 0;
    uint32_t team=fc_get_u8(request->definition+PC_ORDER_TEAM);
    request->player=player;
    return team==fc_get_u8(player+PC_ACTOR_TEAM);
}

/* Check the CPU before either human. Its counters follow the controller
   state, while players keep theirs at the start of the player record. */
static void request_account(void *ctx) {
    ActorRequest *request=ctx;
    uint32_t captain=fc_get_u32(PC_CAPTAIN_ACTOR);
    uint32_t definition=fc_get_u32(request->descriptor+PC_ORDER_TEMPLATE);
    request->definition=definition;
    int cpu=0;
    if (captain) {
        uint32_t team=fc_get_u8(captain+PC_ACTOR_TEAM);
        cpu=team==fc_get_u8(definition+PC_ORDER_TEAM);
    }
    enum FcOrderOwner owner=fc_request_owner(cpu,ctx,request_player);
    if (owner==FC_ORDER_NONE) return;
    uint32_t counters=owner==FC_ORDER_CPU?0:fc_get_u32(request->player+PC_ACTOR_PLAYER);
    FcOrderCategory category=fc_order_category(fc_get_u8(definition+PC_ORDER_KIND));
    if (!category.valid) return;
    if (!counters) counters=fc_get_u32(captain+PC_ACTOR_CAPTAIN_STATE)+PC_ORDER_CPU_COUNTERS;
    increment_actor_count(pc_order_counter(counters,category.index,PC_ORDER_CREATED));
}

void fc_request_actor(uint32_t entry) {
    uint32_t descriptor=fc_get_u32(entry+PC_ORDER_DESCRIPTOR);
    uint32_t condition=fc_get_u32(descriptor+PC_ORDER_CONDITION);
    if (!fc_run_expression(condition,0,UINT32_MAX,0)) return;
    ActorRequest request={descriptor,0,0};
    FcActorOrder order={&request,request_remaining,request_live,request_mode,
                        request_account,request_create,request_action};
    fc_commit_order(&order,fc_get_u16(descriptor+PC_ORDER_REMAINING));
}

/* Releasing a player order zeroes the strategy countdown. The movement
   and weapon targets both remain in place. */
static void release_credit(uint32_t captain,uint32_t counters,unsigned category) {
    if (counters) {
        increment_actor_count(pc_order_counter(counters,category,PC_ORDER_RELEASED));
        captain=fc_get_u32(PC_CAPTAIN_ACTOR);
        if (captain) {
            uint32_t state=fc_get_u32(captain+PC_ACTOR_CAPTAIN_STATE);
            fc_set_u16(state+PC_CAPTAIN_COUNTDOWN,0);
        }
    } else if (captain) {
        uint32_t state=fc_get_u32(captain+PC_ACTOR_CAPTAIN_STATE);
        increment_actor_count(pc_order_counter(state+PC_ORDER_CPU_COUNTERS,category,PC_ORDER_RELEASED));
    }
}

static void release_match(uint32_t entry,uint32_t number) {
    uint32_t descriptor=fc_get_u32(entry+PC_ORDER_DESCRIPTOR);
    uint32_t definition=fc_get_u32(descriptor+PC_ORDER_TEMPLATE);
    if (fc_get_u32(definition)!=number) return;
    uint32_t live=fc_get_u16(descriptor+PC_ORDER_LIVE);
    fc_set_u16(descriptor+PC_ORDER_LIVE,live-1);
    if (fc_get_u32(fc_get_u32(PC_SESSION)+PC_SESSION_MODE)!=FC_SESSION_ASSAULT) return;

    uint32_t captain=fc_get_u32(PC_CAPTAIN_ACTOR);
    int match;
    uint32_t player=0;
    if (captain) {
        uint32_t team=fc_get_u8(captain+PC_ACTOR_TEAM);
        match=team==fc_get_u8(definition+PC_ORDER_TEAM);
    } else {
        player=fc_get_u32(pc_order_player(0));
        uint32_t team=fc_get_u8(definition+PC_ORDER_TEAM);
        match=team==fc_get_u8(player+PC_ACTOR_TEAM);
    }
    enum FcOrderOwner recipient=fc_release_owner(captain!=0,match);
    uint32_t counters=0;
    if (recipient!=FC_ORDER_CPU) {
        if (captain || recipient==FC_ORDER_SECOND)
            player=fc_get_u32(pc_order_player(recipient==FC_ORDER_SECOND));
        counters=fc_get_u32(player+PC_ACTOR_PLAYER);
    }
    FcOrderCategory category=fc_order_category(fc_get_u8(definition+PC_ORDER_KIND));
    if (category.valid) release_credit(captain,counters,category.index);
}

void fc_release_actor_order(uint32_t actor) {
    /* Release scans the whole table, including duplicate IDs. Compare
       the actor's unsigned 16-bit code with the full template word. */
    uint32_t table=fc_get_u32(PC_ORDER_TABLE);
    int32_t count=(int32_t)fc_get_u32(table);
    uint32_t number=fc_get_u16(actor+PC_ACTOR_NUMBER);
    for (int32_t i=0;i<count;++i) release_match(fc_get_u32(table+4+4u*i),number);
}

void fc_clear_actors(void) {
    uint32_t actor=fc_get_u32(PC_ACTOR_HEAD);
    while (actor) {
        if (fc_get_u32(actor+PC_ACTOR_ID)) {
            uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS)|FC_COMMAND_RETIRING;
            fc_set_u32(actor+PC_ACTOR_FLAGS,flags);
            fc_retire_actor(actor);
        }
        /* A retirement script can append to the list being cleared. */
        actor=fc_get_u32(actor+PC_ACTOR_NEXT);
    }
    fc_sweep_actors();
    fc_set_u32(PC_ACTOR_SERIAL,0);
    fc_set_u32(PC_PLAYER_ACTORS,0);
    fc_set_u32(PC_PLAYER_ACTORS+4,0);
}

static void release_swept_actor(uint32_t actor,uint32_t previous) {
    if (fc_get_u32(actor+PC_ACTOR_FLAGS)&FC_ACTOR_ORDERED) fc_release_actor_order(actor);
    actor_message(fc_actor_message(FC_ACTOR_RELEASE_METHOD,actor,0,0));
    /* Reconnect the live link. Either callback may have appended another
       actor since the sweep took its copy of the original successor. */
    uint32_t successor=fc_get_u32(actor+PC_ACTOR_NEXT);
    fc_set_u32(pc_actor_link_after(previous),successor);
    if (!successor) fc_set_u32(PC_ACTOR_TAIL,previous);
    fc_pool_free(actor);
}

void fc_sweep_actors(void) {
    uint32_t actor=fc_get_u32(PC_ACTOR_HEAD),previous=0;
    while (actor) {
        uint32_t next=fc_get_u32(actor+PC_ACTOR_NEXT);
        if (fc_get_u32(actor+PC_ACTOR_ID)) previous=actor;
        else release_swept_actor(actor,previous);
        actor=next;
    }
}

/* The small eight-entry ring is per player. Each entry remembers both
   a pointer and a serial, since the actor pool reuses addresses. */
static inline void remember_contact(uint32_t first,uint32_t second) {
    uint32_t source=second,other=first;
    if (fc_get_u8(first+PC_ACTOR_CLASS)==FC_CLASS_PLAYER) { source=first; other=second; }
    uint32_t profile=fc_get_u32(source+PC_ACTOR_PLAYER);
    uint32_t ring=pc_contact_ring((uint32_t)(int8_t)fc_get_u8(profile+PC_PLAYER_INDEX));
    FcContactInsert entry=fc_contact_insert(fc_get_u8(ring));
    uint32_t at=pc_contact_entry(ring,entry.slot);
    fc_set_u8(ring,entry.next);
    uint32_t id=fc_get_u32(other+PC_ACTOR_ID);
    fc_set_u32(at+PC_CONTACT_ACTOR,other);
    fc_set_u32(at+PC_CONTACT_ID,id);
}

static inline void nearest_actor(uint32_t actor,uint32_t other,uint32_t distance) {
    uint32_t previous=(uint32_t)(int16_t)fc_get_u16(actor+PC_CONTACT_GAP);
    if ((int32_t)previous<=(int32_t)distance) return;
    uint32_t flags=fc_get_u32(other+PC_ACTOR_FLAGS);
    if (flags&FC_PAIR_NEIGHBOR) {
        fc_set_u16(actor+PC_CONTACT_GAP,distance);
        fc_set_u32(actor+PC_CONTACT_NEAREST,other);
    }
}

/* Only strict overlap of both compact shape extents reaches the model
   test. The complete result contains one halfword of detail per actor. */
static uint32_t contact_shapes(uint32_t first,uint32_t second,uint32_t horizontal,uint32_t vertical) {
    uint32_t gap=horizontal-((uint32_t)(int16_t)fc_get_u16(second+PC_SHAPE_RADIUS)<<4);
    gap-=(uint32_t)(int16_t)fc_get_u16(first+PC_SHAPE_RADIUS)<<4;
    if ((int32_t)gap>=0) return 0;
    gap=fc_magnitude32(vertical)-((uint32_t)(int16_t)fc_get_u16(second+PC_SHAPE_HEIGHT)<<4);
    gap-=(uint32_t)(int16_t)fc_get_u16(first+PC_SHAPE_HEIGHT)<<4;
    if ((int32_t)gap>=0) return 0;
    return fc_model_overlap(first,second);
}

/* Test the horizontal gap before reading either height. Reuse that
   approximation as one leg of the 3D test, including its rounding. */
static void contact_pair(uint32_t first,uint32_t second,uint32_t flags) {
    uint32_t a=first+PC_ACTOR_MODEL,b=second+PC_ACTOR_MODEL;
    uint32_t x2=fc_get_u32(b+PC_SHAPE_X);
    uint32_t x1=fc_get_u32(a+PC_SHAPE_X);
    uint32_t z2=fc_get_u32(b+PC_SHAPE_Z);
    uint32_t z1=fc_get_u32(a+PC_SHAPE_Z);
    uint32_t horizontal=fc_distance_value(fc_distance2(x1-x2,z1-z2));
    uint32_t radius=fc_get_u32(a+PC_SHAPE_VOLUME_RADIUS);
    radius+=fc_get_u32(b+PC_SHAPE_VOLUME_RADIUS);
    if (!fc_pair_in_range(horizontal-radius)) return;
    uint32_t vertical=fc_get_u32(a+PC_SHAPE_Y);
    vertical-=fc_get_u32(b+PC_SHAPE_Y);
    uint32_t gap=fc_distance_value(fc_distance2(vertical,horizontal))-radius;
    if (!fc_pair_in_range(gap)) return;
    FcPairApproach approach=fc_pair_approach(flags,gap);
    if (approach.remember) remember_contact(first,second);
    uint32_t hit=approach.test_shapes?contact_shapes(a,b,horizontal,vertical):0;
    if (hit) {
        actor_message(fc_actor_message(FC_HIT_CONTACT,first,second,hit));
        actor_message(fc_actor_message(FC_HIT_CONTACT,second,first,fc_pair_other_hit(hit)));
    } else {
        uint32_t distance=fc_shift_signed(approach.nearest_gap,8);
        nearest_actor(first,second,distance);
        nearest_actor(second,first,distance);
    }
}

/* Compare each pair once in a cell. On a shared boundary the second
   list starts from its head for every actor in the first. Cache links
   before either contact callback can modify the list. */
static void bucket_pairs(uint32_t head,uint32_t neighbor) {
    while (head) {
        uint32_t first=fc_get_u32(head);
        head=fc_get_u32(head+4);
        uint32_t first_flags=fc_get_u32(first+PC_ACTOR_FLAGS);
        uint32_t cursor=neighbor?neighbor:head;
        while (cursor) {
            uint32_t second=fc_get_u32(cursor);
            cursor=fc_get_u32(cursor+4);
            uint32_t flags=first_flags|fc_get_u32(second+PC_ACTOR_FLAGS);
            if (!fc_pair_candidate(flags)) continue;
            if ((first_flags&FC_PAIR_QUERY) &&
                !actor_message(fc_actor_message(FC_PAIR_QUERY_METHOD,first,second,0))) continue;
            /* The first callback may change the next query bit, but the
               original pair mask still controls the geometry test. */
            if ((fc_get_u32(second+PC_ACTOR_FLAGS)&FC_PAIR_QUERY) &&
                !actor_message(fc_actor_message(FC_PAIR_QUERY_METHOD,second,first,0))) continue;
            contact_pair(first,second,flags);
        }
    }
}

static void visit_neighbor(uint32_t first,uint32_t cell) {
    uint32_t index=fc_get_u8(cell);
    if (index) bucket_pairs(first,pc_grid_node(index));
}

/* Later cells in row order are visited right, below, below-right, then
   below-left. Load each head after all preceding callbacks return. */
static void visit_contact_cell(uint32_t cell,uint32_t width,int left,int right,int below) {
    uint32_t index=fc_get_u8(cell);
    if (!index) return;
    uint32_t head=pc_grid_node(index);
    bucket_pairs(head,0);
    if (right) visit_neighbor(head,cell+1);
    if (!below) return;
    visit_neighbor(head,cell+width);
    if (right) visit_neighbor(head,cell+width+1);
    if (left) visit_neighbor(head,cell+width-1);
}

static void visit_contact_grid(void) {
    uint32_t rows=fc_get_u32(PC_GRID_HEIGHT)-1;
    uint32_t width=fc_get_u32(PC_GRID_WIDTH);
    uint32_t cell=fc_get_u32(PC_GRID_CELLS);
    for (uint32_t row=0;(int32_t)row<(int32_t)rows;++row) {
        visit_contact_cell(cell++,width,0,1,1);
        for (uint32_t i=0;(int32_t)i<(int32_t)(width-2);++i)
            visit_contact_cell(cell++,width,1,1,1);
        visit_contact_cell(cell++,width,1,0,1);
    }
    for (uint32_t i=0;(int32_t)i<(int32_t)(width-1);++i)
        visit_contact_cell(cell++,width,0,1,0);
    visit_contact_cell(cell,width,0,0,0);
}

typedef struct { uint32_t z,x,size; } LocalView;

static inline int camera_owns(uint32_t actor,uint32_t kind,unsigned view) {
    if (kind!=FC_CLASS_PLAYER_PROXY) return 0;
    uint32_t player=fc_get_u32(actor+PC_PROXY_OWNER);
    uint32_t config=fc_get_u32(player+PC_ACTOR_PLAYER);
    return fc_get_u8(config+PC_PLAYER_INDEX)==view;
}

/* Return the coarse tile mask, retaining the exact subcell test for
   physics. The second viewport draws an actor for any nonempty mask
   in that tile, even when the exact bit is clear. */
static inline uint32_t camera_mask(unsigned view,const LocalView *cam,
                                    uint32_t x,uint32_t z,uint32_t radius,int *exact) {
    z=fc_contact_edge(z,cam->z,radius);
    x=fc_contact_edge(x,cam->x,radius);
    uint32_t origin=view?0:fc_get_u32(PC_VIEW_ORIGINS);
    uint32_t ox=view?fc_get_u8(PC_VIEW_ORIGINS+3):((origin>>8)&255);
    uint32_t row=fc_view_tile(x,ox);
    if (row>=FC_VIEW_TILES) return 0;
    uint32_t oz=view?fc_get_u8(PC_VIEW_ORIGINS+2):(origin&255);
    uint32_t column=fc_view_tile(z,oz);
    if (column>=FC_VIEW_TILES) return 0;
    uint32_t mask=fc_get_u32(pc_view_record(view,row,column));
    *exact=(mask&fc_contact_bit(x,z))!=0;
    return mask;
}

static inline uint32_t insert_contact(FcContactArea area,uint32_t node,
                                      uint32_t actor,uint32_t x,uint32_t z,int visible) {
    uint32_t flags=fc_get_u32(actor+PC_ACTOR_FLAGS);
    if (!fc_contact_eligible(flags,visible)) return node;
    uint32_t column=fc_view_cell(z,area.z);
    if (!fc_view_contains(column,area.width)) return node;
    uint32_t row=fc_view_cell(x,area.x);
    if (!fc_view_contains(row,area.height)) return node;
    uint32_t cell=fc_get_u32(PC_GRID_CELLS)+row*area.width+column;
    uint32_t head=fc_get_u8(cell);
    /* Only the cell head is a byte. Keep the PC node address arithmetic
       even at index 256, where it reaches the cached camera coordinates.
       The full index is used for the node itself. */
    fc_set_u8(cell,node);
    fc_set_u32(pc_grid_node(node),actor);
    fc_set_u32(pc_grid_node(node)+4,head?pc_grid_node(head):0);
    return node+1;
}

static void collect_split_views(void) {
    LocalView cams[2];
    FcContactArea area;
    cams[0].z=fc_get_u32(PC_VIEW_CENTERS);
    cams[0].x=fc_get_u32(PC_VIEW_CENTERS+4);
    cams[1].z=fc_get_u32(PC_VIEW_CENTERS+8);
    area.width=fc_get_u32(PC_GRID_WIDTH);
    cams[1].x=fc_get_u32(PC_VIEW_CENTERS+12);
    area.z=fc_get_u32(PC_GRID_Z);
    area.height=fc_get_u32(PC_GRID_HEIGHT);
    cams[0].size=fc_get_u32(PC_VIEW_COUNTS);
    area.x=fc_get_u32(PC_GRID_X);
    uint32_t count=fc_get_u32(ACTIVE_COUNT);
    cams[1].size=fc_get_u32(PC_VIEW_COUNTS+4);
    uint32_t node=1;
    for (uint32_t slot=0;(int32_t)slot<(int32_t)count;++slot) {
        uint32_t actor=fc_get_u32(ACTIVE_SLOTS+4*slot);
        if ((int32_t)fc_get_u32(actor+PC_ACTOR_ID)<=0) continue;
        uint32_t x=fc_get_u32(actor+PC_ACTOR_BOUND_CENTER);
        uint32_t z=fc_get_u32(actor+PC_ACTOR_CENTER_Z);
        uint32_t radius=0;
        int visible=0,full=0;
        for (unsigned view=0;view<2;++view) {
            uint32_t kind=fc_get_u8(actor+PC_ACTOR_CLASS);
            if (!view) radius=fc_get_u32(actor+PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS);
            int exact=camera_owns(actor,kind,view);
            uint32_t mask=exact?1:camera_mask(view,cams+view,x,z,radius,&exact);
            visible|=exact;
            if (!(view?mask:(uint32_t)exact)) continue;
            if ((int32_t)cams[view].size>=FC_VIEW_LIST_LIMIT) { full=1; break; }
            uint32_t list=fc_get_u32(PC_VIEW_LISTS+4*view);
            fc_set_u32(list+4*cams[view].size,actor);
            ++cams[view].size;
        }
        if (!full) node=insert_contact(area,node,actor,x,z,visible);
    }
    fc_set_u32(PC_GRID_NEXT,node);
    fc_set_u32(PC_VIEW_COUNTS,cams[0].size);
    fc_set_u32(PC_VIEW_COUNTS+4,cams[1].size);
}

/* The first pass caches the camera, origin and list once. Split-screen
   draws read the live origin and list for each qualifying actor. */
static int view_candidate(LocalView camera,uint32_t origin,uint32_t x,uint32_t z,uint32_t radius) {
    z=fc_contact_edge(z,camera.z,radius);
    x=fc_contact_edge(x,camera.x,radius);
    uint32_t row=fc_view_tile(x,(origin>>8)&255);
    if (row>=FC_VIEW_TILES) return 0;
    uint32_t column=fc_view_tile(z,origin&255);
    if (column>=FC_VIEW_TILES) return 0;
    return (fc_get_u32(pc_view_record(0,row,column))&fc_contact_bit(x,z))!=0;
}

static void collect_single_view(void) {
    LocalView camera;
    FcContactArea area;
    camera.x=fc_get_u32(PC_VIEW_CENTERS+4);
    camera.z=fc_get_u32(PC_VIEW_CENTERS);
    uint32_t origin=fc_get_u32(PC_VIEW_ORIGINS);
    area.width=fc_get_u32(PC_GRID_WIDTH);
    area.height=fc_get_u32(PC_GRID_HEIGHT);
    area.x=fc_get_u32(PC_GRID_X);
    area.z=fc_get_u32(PC_GRID_Z);
    int32_t count=(int32_t)fc_get_u32(ACTIVE_COUNT);
    camera.size=fc_get_u32(PC_VIEW_COUNTS);
    uint32_t node=1;
    uint32_t list=count>0?fc_get_u32(PC_VIEW_LISTS):0;
    for (int32_t slot=0;slot<count;++slot) {
        uint32_t actor=fc_get_u32(ACTIVE_SLOTS+4u*slot);
        if ((int32_t)fc_get_u32(actor+PC_ACTOR_ID)<=0) continue;
        uint32_t x=fc_get_u32(actor+PC_ACTOR_BOUND_CENTER);
        uint32_t z=fc_get_u32(actor+PC_ACTOR_CENTER_Z);
        uint32_t kind=fc_get_u8(actor+PC_ACTOR_CLASS);
        uint32_t radius=fc_get_u32(actor+PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS);
        int visible=kind==FC_CLASS_PLAYER_PROXY || view_candidate(camera,origin,x,z,radius);
        if (visible) {
            if ((int32_t)camera.size>=FC_VIEW_LIST_LIMIT) continue;
            fc_set_u32(list+4*camera.size,actor);
            ++camera.size;
        }
        node=insert_contact(area,node,actor,x,z,visible);
    }
    fc_set_u32(PC_GRID_NEXT,node);
    fc_set_u32(PC_VIEW_COUNTS,camera.size);
}

void fc_prepare_contacts(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_world_update();
#endif
    uint32_t session=fc_get_u32(PC_SESSION);
    fc_set_u32(PC_VIEW_COUNTS+4,0);
    fc_set_u32(PC_VIEW_COUNTS,0);
    FcContactArea area;
    if (fc_get_u32(session+PC_SESSION_MODE)==FC_SESSION_ASSAULT) {
        uint32_t grid=fc_get_u32(PC_TERRAIN_GRID);
        uint32_t width=fc_get_u32(PC_GRID_FULL_WIDTH);
        uint32_t edge=fc_get_u32(grid+PC_TERRAIN_BORDER);
        uint32_t height=fc_get_u32(PC_GRID_FULL_HEIGHT);
        uint32_t border=4*edge-4;
        /* Only the width loses two variable borders. */
        area=(FcContactArea){border,border,width-2*border,height-16};
    } else {
        uint32_t single=fc_get_u32(PC_PLAYER_COUNT);
        uint32_t origin=fc_get_u32(PC_VIEW_ORIGINS),z=0,x=0;
        if (single!=1) {
            z=fc_get_u8(PC_VIEW_ORIGINS+2);
            x=fc_get_u8(PC_VIEW_ORIGINS+3);
        }
        area=fc_contact_area(origin,z,x,single==1);
    }
    fc_set_u32(PC_GRID_HEIGHT,area.height);
    fc_set_u32(PC_GRID_X,area.x);
    fc_set_u32(PC_GRID_Z,area.z);
    fc_set_u32(PC_GRID_WIDTH,area.width);
    uint32_t words=(area.height*area.width)>>2;
    if (words) {
        uint32_t cells=fc_get_u32(PC_GRID_CELLS);
        memset(fc_game_pointer(cells),0,(size_t)words*4);
    }
    if (fc_get_u32(PC_PLAYER_COUNT)==1) collect_single_view();
    else collect_split_views();
    for (uint32_t ring=PC_CONTACT_RINGS;ring<PC_CONTACT_RING_END;ring+=PC_CONTACT_RING_BYTES)
        fc_set_u8(ring,0);
    visit_contact_grid();
}

/* A Cact resource holds either a specialized record or a normal actor
   with a variable-length resource table. */
int fc_setup_actor(uint32_t record) {
    if (fc_get_u8(PC_FLIGHT_FIELD_PENDING)) {
        fc_set_u8(PC_FLIGHT_FIELD_PENDING,0);
        fc_build_flight_field();
    }
    FcActorResource actor;
    if (!fc_read_actor_resource(record,&actor))
        return fc_reject_actor_resource(record,"invalid actor chunks");
    uint32_t definition=actor.definition;
    uint32_t index=fc_cact_setup_index(fc_get_u8(definition+4));
    if (index<FC_CACT_SETUP_COUNT) return fc_load_actor_data(&actor,index);
    if (!actor.references) return fc_reject_actor_resource(record,"missing reference table");
    uint32_t references=fc_resolve_actor_references(&actor);
    FcActorSetup setup={fc_actor_handler(fc_get_u8(definition+4)),references,definition,record};
    fc_set_u32(record,references);
    fc_set_u32(record+8,0);
    uint32_t instance=fc_create_setup_actor(&setup);
    fc_set_u32(record+4,fc_get_u32(instance+PC_ACTOR_ID));
    fc_pool_free(record);
    return 1;
}

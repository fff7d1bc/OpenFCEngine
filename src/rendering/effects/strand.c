/* A strand joins two fixed positions or animated sockets. Rows share
   timing and endpoint references, but maintain independent colours and
   random walks. Endpoint contacts can deliver hits during construction. */
#include "strand.h"
#include "effect_callbacks.h"
#include "native_fragment.h"
#include "native_effectsvc.h"
#include "native_generation.h"
#include "native_genservice.h"
#include "native_strand.h"
#include "rewrite_effect_layout.h"
#include "rewrite_strand_layout.h"
#include "gameplay/actors/actor_callbacks.h"
#include "gameplay/actors/rewrite_actor_layout.h"
#include "gameplay/physics/floor.h"
#include "gameplay/rewrite_session_layout.h"
#include "rendering/models/sockets.h"
#include "platform/records.h"
#include "resources/game_pool.h"
#include "math/native_geometry.h"
#include "math/native_rng.h"
#include "math/rewrite_angles.h"

enum {
    AMPLITUDE=22, BASE_RGB=26, CONTACT_DAMAGE=36,
    END_MODEL=0, END_ACTOR=4, END_ID=8, END_POINT=12, END_FLAGS=24,
    END_WIDTH=26
};

static uint32_t endpoint(uint16_t width,uint16_t radius,uint16_t flags) {
    uint32_t end=fc_pool_alloc(32,1);
    if (end) {
        fc_set_u16(end+END_WIDTH,width);
        fc_set_u16(end+PC_STRAND_ENDPOINT_RADIUS,radius);
        fc_set_u16(end+END_FLAGS,flags);
    }
    return end;
}

uint32_t fc_fixed_endpoint(const volatile uint32_t point[3],uint16_t width,
                           uint16_t radius,uint16_t flags) {
    uint32_t end=endpoint(width,radius,flags);
    if (!end) return 0;
    fc_set_u32(end+END_MODEL,0);
    fc_set_u32(end+END_ACTOR,0);
    for (unsigned i=0;i<3;i++) fc_set_u32(end+END_POINT+4*i,point[i]);
    return end;
}

uint32_t fc_actor_endpoint(uint32_t actor,uint32_t model,uint8_t selector,
                           uint16_t width,uint16_t radius,uint16_t flags) {
    uint32_t end=endpoint(width,radius,flags);
    if (!end) return 0;
    if (actor && !model) model=actor+PC_ACTOR_MODEL;
    fc_set_u32(end+END_MODEL,model);
    fc_set_u32(end+END_ACTOR,actor);
    fc_set_u8(end+END_POINT,selector);
    if (actor) fc_set_u32(end+END_ID,fc_get_u32(actor+PC_ACTOR_ID));
    return end;
}

static void to_world(uint32_t model,uint32_t point[3]) {
    fc_transform_points(fc_game_pointer(model+4),point,point,1);
    for (unsigned i=0;i<3;i++) point[i]+=fc_get_u32(model+40+4*i);
}

static uint32_t head_model(uint32_t strand) {
    return fc_get_u32(fc_get_u32(strand+PC_STRAND_HEAD)+END_MODEL);
}

/* Resolve the tail first. Both ends still have access to the head's
   transform until the head itself becomes a fixed point. */
static void detach_endpoint(uint32_t strand,unsigned slot) {
    uint32_t end=fc_get_u32(strand+slot);
    if (!end) return;
    uint32_t actor=fc_get_u32(end+END_ACTOR),model=fc_get_u32(end+END_MODEL);
    if (!actor || !model || fc_get_u32(actor+PC_ACTOR_ID)==fc_get_u32(end+END_ID)) return;
    uint32_t *point=fc_game_pointer(end+END_POINT);
    fc_local_socket(model,fc_get_u8(end+END_POINT),fc_get_u8(end+END_FLAGS)&16,point);
    uint16_t flags=fc_get_u16(strand+PC_STRAND_FLAGS);
    if (flags&FC_STRAND_ATTACHED) to_world(head_model(strand),point);
    fc_set_u32(end+END_MODEL,0);
    fc_set_u32(end+END_ACTOR,0);
    if (slot==PC_STRAND_HEAD) fc_set_u16(strand+PC_STRAND_FLAGS,flags&~FC_STRAND_ATTACHED);
}

static void contact(uint32_t actor,uint16_t amount) {
    FcActorImpact hit={.amount=amount,.kind=8};
    fc_actor_dispatch(fc_get_u32(actor+PC_ACTOR_METHOD),fc_impact_message(actor,&hit,0));
}

static void end_contact(uint32_t strand,unsigned slot,uint16_t amount) {
    uint32_t end=fc_get_u32(strand+slot);
    if (!end || !(fc_get_u8(end+END_FLAGS)&4)) return;
    uint32_t actor=fc_get_u32(end+END_ACTOR);
    if (!actor) return;
    uint8_t type=fc_get_u8(actor+PC_ACTOR_CLASS);
    contact(actor,(type==2 || type==15 || type==7)?1000:amount);
}

/* Admission and player choice always consume two primary draws. */
static uint32_t nearby_player(uint32_t strand,const uint32_t point[3],int16_t width) {
    uint32_t draw=fc_random_primary();
    uint32_t count=fc_get_u32(PC_PLAYER_COUNT);
    uint32_t index=count?draw%count:0;
    if (!(fc_random_primary()&1)) return 0;
    uint32_t actor=fc_get_u32(PC_PLAYER_ACTORS+4*index);
    FcVector delta={point[0]-fc_get_u32(actor+PC_ACTOR_BOUND_CENTER),
                    point[1]-fc_get_u32(actor+PC_ACTOR_BOUND_CENTER+4),
                    point[2]-fc_get_u32(actor+PC_ACTOR_BOUND_CENTER+8)};
    unsigned shift=(fc_get_u8(strand+PC_STRAND_FLAGS)&32)?4:5;
    int32_t distance=(int32_t)fc_shift_signed(fc_distance_value(fc_distance3(delta)),shift);
    return distance<(int16_t)fc_get_u16(actor+110)+width?actor:0;
}

static void wave(uint32_t *sine,uint32_t *cosine) {
    fc_sincos(fc_random_secondary()&4095,pc_quarter_wave(),sine,cosine);
}

static void sphere(uint32_t point[3],int16_t width) {
    uint32_t sine,cosine,other_sine,other_cosine;
    wave(&sine,&cosine);
    wave(&other_sine,&other_cosine);
    uint32_t scale=fc_shift_signed(cosine,2);
    uint32_t dx=fc_shift_signed(fc_shift_signed(other_sine,2)*scale,16);
    uint32_t dy=fc_shift_signed(0u-sine,4);
    uint32_t dz=fc_shift_signed(fc_shift_signed(other_cosine,2)*scale,16);
    point[0]+=fc_piece_rate(dx,width);
    point[1]+=fc_piece_rate(dy,width);
    point[2]+=fc_piece_rate(dz,width);
}

static void floor_point(uint32_t strand,uint32_t point[3],int16_t width,
                        unsigned flags,int local,const uint32_t *previous) {
    /* Both random choices happen even if we reuse the previous end. */
    uint32_t product=(fc_random_secondary()&4095)*(uint32_t)width;
    int16_t radius=(int16_t)(product>>12);
    uint32_t sine,cosine;
    wave(&sine,&cosine);
    if ((flags&8) && previous) memcpy(point,previous,12);
    else {
        point[0]+=fc_piece_rate(fc_shift_signed(sine,4),radius);
        point[2]+=fc_piece_rate(fc_shift_signed(cosine,4),radius);
        if (local) {
            uint32_t model=head_model(strand);
            for (unsigned i=0;i<3;i++) point[i]+=fc_get_u32(model+40+4*i);
        }
    }
    int32_t rank=(int32_t)(fc_random_secondary()|0xfffffffeu);
    point[1]=fc_ranked_floor(point,rank);
    if (local) {
        uint32_t model=head_model(strand);
        for (unsigned i=0;i<3;i++) point[i]-=fc_get_u32(model+40+4*i);
    }
}

static void snap(uint32_t strand,uint32_t end,uint32_t point[3],const uint32_t *previous) {
    if (!end) {
        memset(point,0,12);
        return;
    }
    uint32_t model=fc_get_u32(end+END_MODEL);
    uint8_t flags=fc_get_u8(end+END_FLAGS);
    int local=model && (fc_get_u8(strand+PC_STRAND_FLAGS)&FC_STRAND_ATTACHED);
    int16_t width=(int16_t)fc_get_u16(end+END_WIDTH);
    if (model) {
        fc_local_socket(model,fc_get_u8(end+END_POINT),flags&16,point);
        if (!local) to_world(model,point);
        if (width<0) {
            uint32_t scale=(uint32_t)(int16_t)fc_get_u16(model+70);
            width=(int16_t)fc_shift_signed(0u-scale*(uint32_t)width,12);
        }
    } else {
        memcpy(point,fc_game_pointer(end+END_POINT),12);
        if (width<0) width=(int16_t)-width;
    }
    uint32_t player=(flags&2)?nearby_player(strand,point,width):0;
    if (player) {
        memcpy(point,fc_game_pointer(player+PC_ACTOR_BOUND_CENTER),12);
        contact(player,fc_get_u16(strand+CONTACT_DAMAGE));
    } else if (width) {
        if (flags&9) floor_point(strand,point,width,flags,local,previous);
        else sphere(point,width);
    }
}

/* Each interior point consumes two transverse choices, then a forward
   step. Taper both walks using the same envelope as the velocity field. */
static void generate(uint32_t strand,uint32_t row) {
    memcpy(fc_game_pointer(row+PC_STRAND_ROW_RGB),fc_game_pointer(strand+BASE_RGB),3);
    uint16_t damage=fc_get_u16(strand+CONTACT_DAMAGE);
    if ((int16_t)damage>0) {
        end_contact(strand,PC_STRAND_HEAD,damage);
        end_contact(strand,PC_STRAND_TAIL,fc_get_u16(strand+CONTACT_DAMAGE));
    }
    uint32_t points=fc_get_u32(row+PC_STRAND_ROW_POINTS);
    uint32_t *first=fc_game_pointer(points);
    snap(strand,fc_get_u32(strand+PC_STRAND_HEAD),first,NULL);
    int count=(int16_t)fc_get_u16(row+PC_STRAND_ROW_SEGMENTS);
    uint32_t *last=fc_game_pointer(points+12*count);
    snap(strand,fc_get_u32(strand+PC_STRAND_TAIL),last,first);

    uint32_t direction[3],position[3];
    for (unsigned j=0;j<3;j++) {
        position[j]=first[j];
        direction[j]=last[j]-first[j];
    }
    FcGeneratorTables table={0};
    uint32_t magnitude=fc_guidance(direction);
    fc_generator_tables(&table,direction,magnitude,count,(int16_t)fc_get_u16(strand+AMPLITUDE));
    uint32_t left[3]={0},right[3]={0};
    uint32_t envelope=4096,decrement=count?4096/count:0;
    int16_t motion=(int16_t)fc_get_u16(strand+PC_STRAND_MOTION);
    uint32_t velocity=fc_get_u32(row+PC_STRAND_ROW_VELOCITIES);
    for (int i=1;i<count;i++) {
        unsigned a=fc_random_secondary()%5;
        unsigned b=fc_random_secondary()%5;
        unsigned forward=fc_random_secondary()%3;
        for (unsigned j=0;j<3;j++) {
            left[j]+=table.walk[0][a][j];
            right[j]+=table.walk[1][b][j];
            uint32_t jitter=fc_generator_jitter(left[j],right[j],envelope);
            fc_set_u32(points+12*i+4*j,position[j]+table.along[forward][j]+jitter);
            position[j]+=table.along[1][j];
            if (motion) fc_set_u16(velocity+6*i+2*j,fc_generator_speed(jitter,motion));
        }
        envelope-=decrement;
    }
}

static void regenerate(uint32_t strand,uint32_t row,int contributes) {
    uint8_t veto=fc_strand_draw_veto(fc_random_primary());
    uint16_t flags=fc_get_u16(strand+PC_STRAND_FLAGS);
    if ((flags&veto) || !fc_strand_refresh_row(flags,contributes)) return;
    FcStrandRepeat repeat=fc_strand_repeat(flags,(int8_t)fc_get_u8(strand+PC_STRAND_REPEATS));
    if (repeat.consumed) fc_set_u8(strand+PC_STRAND_REPEATS,repeat.remaining);
    if (repeat.generate) generate(strand,row);
    else fc_set_u16(strand+PC_STRAND_FLAGS,repeat.flags);
}

static void advance(uint32_t row,uint32_t elapsed) {
    uint32_t point=fc_get_u32(row+PC_STRAND_ROW_POINTS);
    uint32_t velocity=fc_get_u32(row+PC_STRAND_ROW_VELOCITIES);
    int count=(int16_t)fc_get_u16(row+PC_STRAND_ROW_SEGMENTS);
    for (int i=1;i<count;i++) {
        for (unsigned j=0;j<3;j++) {
            int16_t speed=(int16_t)fc_get_u16(velocity+6*i+2*j);
            uint32_t field=point+12*i+4*j;
            fc_set_u32(field,fc_get_u32(field)+fc_strand_motion(speed,elapsed));
        }
    }
}

static void update(uint32_t strand,uint32_t elapsed) {
    detach_endpoint(strand,PC_STRAND_TAIL);
    detach_endpoint(strand,PC_STRAND_HEAD);
    uint16_t flags=fc_get_u16(strand+PC_STRAND_FLAGS);
    if (flags&FC_STRAND_HIDDEN) return;
    uint32_t fade[3];
    for (unsigned i=0;i<3;i++)
        fade[i]=fc_strand_decrement(fc_get_u16(strand+PC_STRAND_RED_RATE+2*i),elapsed);
    if (flags&FC_STRAND_PERIODIC) {
        uint16_t timer=fc_strand_countdown(fc_get_u16(strand+PC_STRAND_TIMER),elapsed);
        if (fc_strand_reload_due(timer)) {
            timer=fc_get_u16(strand+PC_STRAND_INTERVAL);
            fc_set_u16(strand+PC_STRAND_FLAGS,flags|FC_STRAND_REGENERATE);
        }
        fc_set_u16(strand+PC_STRAND_TIMER,timer);
    }
    int any=0;
    for (int i=0;i<(int16_t)fc_get_u16(strand+PC_STRAND_ROW_COUNT);i++) {
        uint32_t row=fc_get_u32(strand+PC_STRAND_ROWS)+PC_STRAND_ROW_BYTES*i;
        /* Test for surviving colour before a regeneration can restore it. */
        int contributes=0;
        for (unsigned j=0;j<3;j++) {
            uint32_t field=row+PC_STRAND_ROW_RGB+j;
            uint8_t color=fc_get_u8(field);
            if (color) {
                color=fc_strand_channel(color,fade[j]);
                fc_set_u8(field,color);
                contributes|=!!fade[j] && color;
            }
        }
        any|=contributes;
        if (fc_get_u16(strand+PC_STRAND_FLAGS)&FC_STRAND_REGENERATE)
            regenerate(strand,row,contributes);
        if (fc_get_u16(strand+PC_STRAND_MOTION)) advance(row,elapsed);
    }
    flags=fc_get_u16(strand+PC_STRAND_FLAGS);
    if (fc_strand_should_retire(flags,any)) flags|=FC_STRAND_MARKED;
    fc_set_u16(strand+PC_STRAND_FLAGS,flags&~FC_STRAND_REGENERATE);
}

static void release_ends(uint32_t head,uint32_t tail) {
    if (head) fc_pool_free(head);
    if (tail) fc_pool_free(tail);
}

static void release_rows(uint32_t rows,unsigned count) {
    for (unsigned i=0;i<count;i++) {
        uint32_t row=rows+i*PC_STRAND_ROW_BYTES;
        uint32_t velocity=fc_get_u32(row+PC_STRAND_ROW_VELOCITIES);
        uint32_t points=fc_get_u32(row+PC_STRAND_ROW_POINTS);
        if (velocity) fc_pool_free(velocity);
        if (points) fc_pool_free(points);
    }
    fc_pool_free(rows);
}

static void mark(uint32_t strand) {
    uint32_t field=strand+PC_STRAND_FLAGS;
    fc_set_u16(field,fc_get_u16(field)|FC_STRAND_MARKED);
}

void fc_update_strands(uint32_t elapsed) {
    uint32_t slot=PC_STRANDS,strand=fc_get_u32(slot);
    while (strand) {
        uint16_t flags=fc_get_u16(strand+PC_STRAND_FLAGS);
        uint32_t next=fc_get_u32(strand+PC_STRAND_NEXT);
        enum FcStrandService service=fc_strand_service(flags);
        if (service==FC_STRAND_FREE) {
            fc_set_u32(slot,next);
            fc_set_u32(strand+PC_STRAND_NEXT,0);
            release_ends(fc_get_u32(strand+PC_STRAND_HEAD),fc_get_u32(strand+PC_STRAND_TAIL));
            release_rows(fc_get_u32(strand+PC_STRAND_ROWS),fc_get_u16(strand+PC_STRAND_ROW_COUNT));
            fc_pool_free(strand);
        } else {
            if (service==FC_STRAND_STEP) update(strand,elapsed);
            else fc_set_u16(strand+PC_STRAND_FLAGS,flags|FC_STRAND_ARMED);
            slot=strand+PC_STRAND_NEXT;
        }
        strand=next;
    }
}

void fc_reset_strands(void) {
    fc_set_u32(PC_STRANDS,0);
}

void fc_drain_strands(void) {
    /* Mission teardown owns the pool. Leave final flags visible to any
       remaining effect owners before dropping the list. */
    for (uint32_t strand=fc_get_u32(PC_STRANDS);strand;strand=fc_get_u32(strand+PC_STRAND_NEXT))
        mark(strand);
    fc_reset_strands();
}

FcStrandStyle fc_strand_style(uint32_t definition) {
    return (FcStrandStyle){
        .segments=(int16_t)fc_get_u16(definition+54),
        .rows=(int16_t)fc_get_u16(definition+56),
        .red=fc_get_u8(definition+59),.green=fc_get_u8(definition+60),
        .blue=fc_get_u8(definition+61),
        .duration=(int16_t)fc_get_u16(definition+62),
        .amplitude=(int16_t)fc_get_u16(definition+64),
        .motion=(int16_t)fc_get_u16(definition+66),
        .interval=(int16_t)fc_get_u16(definition+68),
        .flags=FC_STRAND_RETIRE_WHEN_EMPTY
    };
}

static void style_strand(uint32_t strand,uint32_t head,uint32_t tail,FcStrandStyle style) {
    fc_set_u32(strand+PC_STRAND_NEXT,0);
    fc_set_u32(strand+PC_STRAND_HEAD,head);
    fc_set_u32(strand+PC_STRAND_TAIL,tail);
    fc_set_u16(strand+PC_STRAND_ROW_COUNT,style.rows);
    uint16_t flags=style.flags;
    if (flags&FC_STRAND_RETIRE_WHEN_EMPTY) flags|=FC_STRAND_KEEP_LIT;
    fc_set_u16(strand+PC_STRAND_FLAGS,flags);
    fc_set_u16(strand+PC_STRAND_MOTION,style.motion);
    fc_set_u16(strand+AMPLITUDE,style.amplitude);
    fc_set_u16(strand+PC_STRAND_INTERVAL,style.interval);
    fc_set_u16(strand+CONTACT_DAMAGE,style.damage);
    fc_set_u8(strand+PC_STRAND_REPEATS,style.repeats);
    const uint8_t rgb[3]={style.red,style.green,style.blue};
    for (unsigned i=0;i<3;i++) {
        fc_set_u8(strand+BASE_RGB+i,rgb[i]);
        uint32_t rate=style.duration>=16?(rgb[i]<<12)/style.duration:0;
        fc_set_u16(strand+PC_STRAND_RED_RATE+2*i,rate);
    }
}

static int allocate_rows(uint32_t strand,FcStrandStyle style) {
    unsigned count=(unsigned)style.rows;
    uint32_t rows=fc_pool_alloc(count*PC_STRAND_ROW_BYTES,1);
    fc_set_u32(strand+PC_STRAND_ROWS,rows);
    if (!rows) return 0;
    if (!head_model(strand)) {
        uint16_t flags=fc_get_u16(strand+PC_STRAND_FLAGS);
        fc_set_u16(strand+PC_STRAND_FLAGS,flags&~FC_STRAND_ATTACHED);
    }
    for (unsigned i=0;i<count;i++) {
        uint32_t row=rows+i*PC_STRAND_ROW_BYTES;
        fc_set_u32(row+PC_STRAND_ROW_VELOCITIES,0);
        fc_set_u32(row+PC_STRAND_ROW_POINTS,0);
    }
    uint32_t lanes=(style.segments+1)*3;
    for (unsigned i=0;i<count;i++) {
        uint32_t row=rows+i*PC_STRAND_ROW_BYTES;
        if (style.motion) {
            uint32_t velocity=fc_pool_alloc(2*lanes,1);
            fc_set_u32(row+PC_STRAND_ROW_VELOCITIES,velocity);
            if (!velocity) { release_rows(rows,i+1); return 0; }
        }
        uint32_t points=fc_pool_alloc(4*lanes,1);
        fc_set_u32(row+PC_STRAND_ROW_POINTS,points);
        if (!points) { release_rows(rows,i+1); return 0; }
        fc_set_u16(row+PC_STRAND_ROW_SEGMENTS,style.segments);
    }
    return 1;
}

uint32_t fc_build_strand(uint32_t head,uint32_t tail,FcStrandStyle style) {
    if (!head || !tail || style.rows<0 || style.segments<0) {
        release_ends(head,tail);
        return 0;
    }
    uint32_t strand=fc_pool_alloc(44,1);
    if (strand) {
        style_strand(strand,head,tail,style);
        if (allocate_rows(strand,style)) {
            fc_set_u16(strand+PC_STRAND_TIMER,style.interval);
            for (int i=0;i<style.rows;i++) {
                uint32_t row=fc_get_u32(strand+PC_STRAND_ROWS)+i*PC_STRAND_ROW_BYTES;
                generate(strand,row);
            }
            fc_set_u32(strand+PC_STRAND_NEXT,fc_get_u32(PC_STRANDS));
            fc_set_u32(PC_STRANDS,strand);
            return strand;
        }
        fc_pool_free(strand);
    }
    release_ends(head,tail);
    return 0;
}

static uint32_t start(uint32_t owner) {
    uint32_t link=fc_get_u32(owner+PC_FX_ATTACHMENT);
    uint32_t source=link?fc_get_u32(link+PC_FX_LINK_SOURCE):0;
    uint32_t definition=fc_get_u32(owner+PC_FX_DEFINITION);
    uint16_t width=fc_get_u16(owner+PC_FX_WIDTH);
    uint16_t settings=fc_get_u16(definition+74);
    FcStrandFlags flags=fc_strand_flags(settings,fc_get_u8(definition+50));
    uint16_t radius=fc_get_u16(definition+72);
    uint16_t first_radius=(settings&8)?0:radius;
    uint32_t first,second;
    if (source) {
        uint32_t actor=fc_get_u8(link+PC_FX_LINK_KIND)?0:fc_get_u32(link+PC_FX_LINK_OWNER);
        if (fc_get_u8(owner+PC_FX_POLICY_HIGH)&1) flags.style|=FC_STRAND_ATTACHED;
        uint8_t selector=fc_get_u8(owner+PC_FX_SELECTOR);
        first=fc_actor_endpoint(actor,source,selector,width,first_radius,flags.first);
        second=fc_actor_endpoint(actor,source,selector,0,radius,flags.second);
    } else {
        const uint32_t *position=fc_game_pointer(owner+88);
        second=fc_fixed_endpoint(position,0,radius,flags.second);
        first=fc_fixed_endpoint(position,width,first_radius,flags.first);
    }
    if (!first || !second) {
        release_ends(first,second);
        fc_set_u32(owner+100,0);
        return 0;
    }
    /* A replacement marks the previous strand only after acquiring
       both endpoints. The builder owns the new pair from this point. */
    uint32_t previous=fc_get_u32(owner+100);
    if (previous) mark(previous);
    FcStrandStyle style=fc_strand_style(definition);
    style.damage=fc_get_u16(definition+46);
    style.flags=flags.style;
    uint32_t strand=fc_build_strand(second,first,style);
    fc_set_u32(owner+100,strand);
    return strand!=0;
}

uint32_t fc_strand_effect(FcEffectMessage message) {
    uint32_t owner=message.owner;
    fc_prepare_effect(message);
    switch (message.method) {
    case FC_FX_METHOD_START:return start(owner);
    case 1: case 3: case 4: case 9:return 0;
    case 2: {
        uint32_t copy=fc_pool_alloc(104,1);
        if (copy) memcpy(fc_game_pointer(copy),fc_game_pointer(owner),104);
        return copy;
    }
    case 6:return (fc_get_u8(fc_get_u32(owner+PC_FX_DEFINITION)+74)>>4)&1;
    case FC_FX_METHOD_STOP:
        if (fc_get_u8(fc_get_u32(owner+PC_FX_DEFINITION)+74)&16)
            fc_set_u8(owner+PC_FX_FLAGS,fc_get_u8(owner+PC_FX_FLAGS)|FC_FX_REMOVE);
        return 1;
    case FC_FX_METHOD_RELEASE: {
        uint32_t strand=fc_get_u32(owner+100);
        if (strand) mark(strand);
        fc_pool_free(owner);
        return 0;
    }
    default:return fc_common_effect_method(message);
    }
}

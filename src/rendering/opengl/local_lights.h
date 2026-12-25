#ifndef FC_LOCAL_LIGHTS_H
#define FC_LOCAL_LIGHTS_H
#include <math.h>
#include <stdint.h>

/* Observations of accepted effects in one camera. Positions and radii
   are in terrain units. Colour uses the draw packet's R, G, B bytes. */
enum fc_light_kind { FC_LIGHT_FLASH, FC_LIGHT_BEACON, FC_LIGHT_GLOW,
                     FC_LIGHT_WIDE_GLOW, FC_LIGHT_TRAIL, FC_LIGHT_FLAME,
                     FC_LIGHT_BURN, FC_LIGHT_LASER, FC_LIGHT_ELECTRIC, FC_LIGHT_KINDS };
struct fc_light_position {int32_t x,y,z;};
#ifdef MEM32
static inline struct fc_light_position fc_light_position_at(uint32_t address){
    return (struct fc_light_position){(int32_t)MEM32(address),(int32_t)MEM32(address+4),
                                      (int32_t)MEM32(address+8)};
}
#endif
void fc_light_emit(enum fc_light_kind kind,struct fc_light_position position,
                   int radius,uint32_t color);
void fc_light_trail(uint32_t owner,struct fc_light_position tip,uint32_t color,uint32_t first);
void fc_light_sprite(uint32_t node,uint32_t row,uint32_t column);

/* Two vec4 uniforms per light and one bit per light on a receiver. The
   GL 3.3 minimum still accommodates the 96 existing shadow transforms. */
enum { FC_LIGHT_LIMIT=12, FC_TILE_UNITS=8192, FC_LIGHT_PLUME_LIMIT=FC_TILE_UNITS/8 };
struct fc_light_source {
    struct fc_light_position center;
    float reach,rgb[3],rise;
    enum fc_light_kind kind;
};
struct fc_light_pass {
    struct fc_light_position eye;
    unsigned count;
    struct fc_light_source sources[FC_LIGHT_LIMIT];
    float basis[3][3]; /* Camera axes in world space, stored by world component. */
};
const struct fc_light_pass *fc_lights_prepare(void);

/* A Plasma Flare has a black centre and a pulsing coloured rim. Keep
   the original centre for ordinary fans, including player hit effects. */
static inline uint32_t fc_light_fan_color(uint32_t center,uint32_t rim,int shell){
    return shell && !(center>>8)?rim:center;
}

/* The PC chooses an effect definition inside a bank. Texture numbers
   vary by mission. A wreck has one light at its trail tip while burning.
   When emission stops, the last visible leaves can light the road. Jets
   can bend, so both regular and boosted jets always follow their leaves. */
enum { FC_LIGHT_BURNING_DEBRIS=117 };
static inline int fc_light_flame_leaves(unsigned id,int second_bank,int stopped){
    enum { FLAMETHROWER=40, BOOSTED_FLAMETHROWER=45 };
    if(second_bank)return id==FLAMETHROWER || id==BOOSTED_FLAMETHROWER;
    return id==FC_LIGHT_BURNING_DEBRIS && stopped;
}

/* A settled tip can sit just below the pavement. Keep falloff centered
   on the tip and use only the upward span to test the receiving face. */
static inline int fc_light_plume_rise(int rise,int32_t tip_y,int32_t leaf_y){
    int64_t dy=(int64_t)leaf_y-tip_y;
    if(dy>=FC_LIGHT_PLUME_LIMIT)return FC_LIGHT_PLUME_LIMIT;
    return dy>rise?(int)dy:rise;
}

/* Signed plane distances share the same unnormalised normal. Keep the
   usual single height step of tolerance. A buried flame must actually
   reach the camera side of the plane with its short vertical plume. */
static inline int fc_light_faces_eye(float side,float distance,float normal2,
                                     float ny,float rise){
    if((distance<0)==(side<0) || distance*distance<=256.f*256.f*normal2)return 1;
    if(rise<=0)return 0;
    float top=distance+ny*rise;
    return top==0 || (top<0)==(side<0);
}

static inline float fc_light_distance2(struct fc_light_position p,struct fc_light_position q){
    float x=(float)p.x-q.x,y=(float)p.y-q.y,z=(float)p.z-q.z;
    return x*x+y*y+z*z;
}

static inline float fc_light_weight(const struct fc_light_source *light){
    const float *c=light->rgb;
    return light->reach*(c[0]+c[1]+c[2]);
}

/* Use the live colour of the effect. The gun flash is neutral and the
   orange in the burning damage effect comes from its indexed artwork.
   The signal lamps retain the PC animation's own colour and phase.
   Extent is a trail's upward span or the radius of a radial effect. */
static inline int fc_light_make(struct fc_light_source *out,enum fc_light_kind kind,
                                struct fc_light_position p,int extent,uint32_t color){
    unsigned peak=0;
    struct fc_light_source light={.center=p,.kind=kind};
    for(unsigned i=0;i<3;i++){
        unsigned value=(color>>(8+8*i))&255;
        if(value>peak)peak=value;
        light.rgb[i]=value/127.f;
    }
    if(peak<4)return 0;
    float gain;
    switch(kind){
    case FC_LIGHT_FLASH:
        light.reach=1.85f*FC_TILE_UNITS;
        gain=3.0f;
        light.rgb[1]*=0.62f;
        light.rgb[2]*=0.22f;
        break;
    case FC_LIGHT_BEACON:
        /* High on the hull. Let the beam reach past the contact shadow,
           keeping both pulsing sockets below the brightness of gunfire. */
        light.reach=1.7f*FC_TILE_UNITS;
        gain=2.4f;
        break;
    case FC_LIGHT_TRAIL:
        light.reach=1.65f*FC_TILE_UNITS;
        light.rise=extent;
        gain=2.3f;
        break;
    case FC_LIGHT_FLAME:
        /* Samples overlap along the moving jet. Leave the bright tip
           to the original trail source. */
        light.reach=2.25f*FC_TILE_UNITS;
        gain=1.65f;
        break;
    case FC_LIGHT_BURN:
        /* A burning mount may sit well above the road. */
        if(extent<=0)return 0;
        light.reach=2.1f*FC_TILE_UNITS+fminf(extent*2.f,1.2f*FC_TILE_UNITS);
        gain=4.4f;
        light.rgb[1]*=0.46f;
        light.rgb[2]*=0.10f;
        break;
    case FC_LIGHT_GLOW:
    case FC_LIGHT_WIDE_GLOW:
        if(extent<=0)return 0;
        light.reach=fminf(3.75f*FC_TILE_UNITS,0.75f*FC_TILE_UNITS+1.35f*extent);
        gain=2.6f;
        break;
    case FC_LIGHT_LASER:
        /* A pulse already has a bright primary channel. Nearby pulses
           can overlap, so keep its spill tighter than a muzzle flash. */
        light.reach=1.5f*FC_TILE_UNITS;
        gain=1.35f;
        break;
    case FC_LIGHT_ELECTRIC:
        light.reach=1.85f*FC_TILE_UNITS;
        gain=1.4f;
        break;
    default:return 0;
    }
    for(unsigned i=0;i<3;i++)light.rgb[i]*=gain;
    *out=light;
    return 1;
}

static inline void fc_light_record(struct fc_light_pass *pass,enum fc_light_kind kind,
                                   struct fc_light_position p,int extent,uint32_t color){
    struct fc_light_source light;
    if(!fc_light_make(&light,kind,p,extent,color))return;
    /* A trail tip and an attached glow can occupy the same space.
       Keep the stronger source there. A busy view has a fixed budget. */
    unsigned weakest=FC_LIGHT_LIMIT;
    float weight=fc_light_weight(&light);
    int fire=kind==FC_LIGHT_FLAME || kind==FC_LIGHT_BURN;
    for(unsigned i=0;i<pass->count;i++){
        struct fc_light_source *a=pass->sources+i;
        float distance2=fc_light_distance2(p,a->center);
        /* Flame samples fill spare slots at the end of the camera pass.
           Never displace a crossing shot or double the nozzle light. */
        if(fire && a->kind!=FC_LIGHT_FLAME && a->kind!=FC_LIGHT_BURN){
            if(kind==FC_LIGHT_FLAME && a->kind==FC_LIGHT_TRAIL &&
               distance2<0.25f*FC_TILE_UNITS*FC_TILE_UNITS)return;
            continue;
        }
        float spacing=1024.f;
        if(kind==FC_LIGHT_FLAME && a->kind==FC_LIGHT_FLAME)
            spacing=0.9f*FC_TILE_UNITS;
        if(kind==FC_LIGHT_BURN && a->kind==FC_LIGHT_BURN)
            spacing=0.75f*FC_TILE_UNITS;
        if(distance2<spacing*spacing){
            if(fc_light_weight(a)<weight)*a=light;
            return;
        }
        if(weakest==FC_LIGHT_LIMIT || fc_light_weight(a)<fc_light_weight(pass->sources+weakest))weakest=i;
    }
    if(pass->count<FC_LIGHT_LIMIT)pass->sources[pass->count++]=light;
    else if(weakest<FC_LIGHT_LIMIT && weight>fc_light_weight(pass->sources+weakest))
        pass->sources[weakest]=light;
}

/* Collect independently of the order in which the camera visits effects.
   The two halves of a strand segment share one world-space midpoint.
   Fading rows often overlap the leading arc. Keep the brighter sample. */
struct fc_light_queue {
    struct fc_light_pass shots;
    unsigned count;
    struct fc_light_source arcs[FC_LIGHT_LIMIT*4];
};

static inline void fc_light_collect(struct fc_light_queue *queue,enum fc_light_kind kind,
                                    struct fc_light_position p,uint32_t color){
    if(kind!=FC_LIGHT_ELECTRIC){
        fc_light_record(&queue->shots,kind,p,0,color);
        return;
    }
    struct fc_light_source light;
    if(!fc_light_make(&light,kind,p,0,color))return;
    for(unsigned i=0;i<queue->count;i++){
        struct fc_light_source *a=queue->arcs+i;
        if(fc_light_distance2(p,a->center)<0.25f*FC_TILE_UNITS*FC_TILE_UNITS){
            if(fc_light_weight(&light)>fc_light_weight(a))*a=light;
            return;
        }
    }
    if(queue->count<sizeof queue->arcs/sizeof *queue->arcs)queue->arcs[queue->count++]=light;
}

/* The original shots and impacts get first choice. Add travelling
   pulses before the flame samples, even if they arrived last. */
static inline void fc_light_pulses(struct fc_light_pass *pass,struct fc_light_queue *queue){
    for(unsigned i=0;i<queue->shots.count && pass->count<FC_LIGHT_LIMIT;i++){
        const struct fc_light_source *p=queue->shots.sources+i;
        unsigned j=0;
        while(j<pass->count && fc_light_distance2(p->center,pass->sources[j].center)>=1024.f*1024.f)j++;
        if(j==pass->count)pass->sources[pass->count++]=*p;
    }
    queue->shots.count=0;
}

/* Spread spare slots across bends and chain strikes. Start at the
   brightest segment, then favour bright points far from earlier picks. */
static inline void fc_light_arcs(struct fc_light_pass *pass,struct fc_light_queue *queue){
    unsigned first=pass->count;
    while(queue->count && pass->count<FC_LIGHT_LIMIT){
        unsigned best=0;
        float score=0;
        for(unsigned i=0;i<queue->count;i++){
            const struct fc_light_source *a=queue->arcs+i;
            float span=256.f*FC_TILE_UNITS*FC_TILE_UNITS;
            for(unsigned j=first;j<pass->count;j++)
                span=fminf(span,fc_light_distance2(a->center,pass->sources[j].center));
            if(span<FC_TILE_UNITS*FC_TILE_UNITS)continue;
            float value=span*fc_light_weight(a);
            if(value>score){best=i;score=value;}
        }
        if(!score)break;
        pass->sources[pass->count++]=queue->arcs[best];
        queue->arcs[best]=queue->arcs[--queue->count];
    }
    queue->count=0;
}
#endif

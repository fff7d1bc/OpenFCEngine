#ifndef FC_LOCAL_LIGHTS_H
#define FC_LOCAL_LIGHTS_H
#include <math.h>
#include <stdint.h>

/* Observations of accepted effects in one camera. Positions and radii
   are in terrain units. Colour uses the draw packet's R, G, B bytes. */
enum fc_light_kind { FC_LIGHT_FLASH, FC_LIGHT_BEACON, FC_LIGHT_GLOW,
                     FC_LIGHT_WIDE_GLOW, FC_LIGHT_TRAIL, FC_LIGHT_FLAME,
                     FC_LIGHT_BURN, FC_LIGHT_KINDS };
struct fc_light_position {int32_t x,y,z;};
#ifdef MEM32
static inline struct fc_light_position fc_light_position_at(uint32_t address){
    return (struct fc_light_position){(int32_t)MEM32(address),(int32_t)MEM32(address+4),
                                      (int32_t)MEM32(address+8)};
}
#endif
void fc_light_emit(enum fc_light_kind kind,struct fc_light_position position,
                   int radius,uint32_t color);
void fc_light_trail(uint32_t owner,struct fc_light_position tip,uint32_t color);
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
};
const struct fc_light_pass *fc_lights_prepare(void);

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

static inline float fc_light_weight(const struct fc_light_source *light){
    const float *c=light->rgb;
    return light->reach*(c[0]+c[1]+c[2]);
}

/* Use the live colour of the effect. The gun flash is neutral and the
   orange in the burning damage effect comes from its indexed artwork.
   The signal lamps retain the PC animation's own colour and phase.
   Extent is a trail's upward span or the radius of a radial effect. */
static inline void fc_light_record(struct fc_light_pass *pass,enum fc_light_kind kind,
                                   struct fc_light_position p,int extent,uint32_t color){
    unsigned peak=0;
    struct fc_light_source light={.center=p,.kind=kind};
    for(unsigned i=0;i<3;i++){
        unsigned value=(color>>(8+8*i))&255;
        if(value>peak)peak=value;
        light.rgb[i]=value/127.f;
    }
    if(peak<4)return;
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
        if(extent<=0)return;
        light.reach=2.1f*FC_TILE_UNITS+fminf(extent*2.f,1.2f*FC_TILE_UNITS);
        gain=4.4f;
        light.rgb[1]*=0.46f;
        light.rgb[2]*=0.10f;
        break;
    case FC_LIGHT_GLOW:
    case FC_LIGHT_WIDE_GLOW:
        if(extent<=0)return;
        light.reach=fminf(3.75f*FC_TILE_UNITS,0.75f*FC_TILE_UNITS+1.35f*extent);
        gain=2.6f;
        break;
    default:return;
    }
    for(unsigned i=0;i<3;i++)light.rgb[i]*=gain;
    /* A trail tip and an attached glow can occupy the same space.
       Keep the stronger source there. A busy view has a fixed budget. */
    unsigned weakest=FC_LIGHT_LIMIT;
    float weight=fc_light_weight(&light);
    int fire=kind==FC_LIGHT_FLAME || kind==FC_LIGHT_BURN;
    for(unsigned i=0;i<pass->count;i++){
        struct fc_light_source *a=pass->sources+i;
        float x=(float)p.x-a->center.x,y=(float)p.y-a->center.y,z=(float)p.z-a->center.z;
        float distance2=x*x+y*y+z*z;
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
#endif

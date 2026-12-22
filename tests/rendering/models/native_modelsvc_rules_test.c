/* Model materials and geometry without the guest stack, calls or packet arena. */
#include "rendering/models/native_modelsvc.h"
#include "rendering/view/native_projection.h"
#include "rendering/models/rewrite_modelsvc_material.h"
#include "rendering/models/rewrite_modelsvc_pose.h"
#include <assert.h>

static void materials(void) {
    /* Packet formats observed after selecting an intact surface. The
       special RGB style also sets bit 3. Fragment styles keep the byte. */
    static const unsigned plain[]={2,3,2,3,4,5,3,7};
    static const unsigned tinted[]={3,3,3,3,5,5,3,7};
    static const unsigned fragment[]={0,1,2,3,2,3,6,7};
    for (unsigned byte=0;byte<256;byte++) {
        uint32_t word=0xdeadbe00u|byte;
        FcModelShade shade=fc_model_shade(word);
        unsigned mode=byte/16%8;
        assert((unsigned)shade==mode && (unsigned)fc_model_fragment_shade(shade)==fragment[mode]);
        unsigned flags=byte%16+(byte>=128?128:0);
        if (mode==6) flags|=8;
        assert(fc_model_surface_command(byte,shade,0)==flags+16*plain[mode]);
        assert(fc_model_surface_command(byte,shade,1)==flags+16*tinted[mode]);
        assert(fc_model_surface_palette_offset(word)==(mode==3 || mode==5 || mode==6?16384u:0));
        assert(fc_model_tint_channel(word)==byte/2);
    }
    /* Interior entry points already chose the shading path. A stale
       selector in the live command must not override that choice. */
    assert(fc_model_surface_command(0xf4,FC_MODEL_FLAT_MONO,0)==0xa4);
    assert(fc_model_surface_command(0x0b,FC_MODEL_VERTEX_MONO,1)==0x5b);
    assert(fc_model_surface_command(0xf3,FC_MODEL_SPECIAL_RGB,1)==0xbb);
    assert(fc_model_surface_command(0x63,FC_MODEL_KEEP_COLOUR,1)==0x63);
}

/* A positive width is a read. Use different displacements on successive
   reads to detect caching the first value, even across a packet write. */
typedef struct { int width; uint32_t address,value; } Transfer;
static Transfer script[32];
static unsigned used,cursor;

static void expect(int width,uint32_t address,uint32_t value) {
    assert(used<sizeof script/sizeof *script);
    script[used++]=(Transfer){width,address,value};
}
static uint32_t take(uint32_t address,int width) {
    assert(cursor<used);
    Transfer t=script[cursor++];
    assert(t.address==address && t.width==width);
    return t.value;
}
static uint32_t fetch(uint32_t address,unsigned width) {
    return take(address,(int)width);
}
static void store(uint32_t address,uint32_t value,unsigned width) {
    assert(take(address,-(int)width)==value);
}

static void textures(void) {
    const FcModelFields io={fetch,store};
    for (unsigned fragment=0;fragment<2;fragment++) {
        FcModelMaterialKind kind=fragment?FC_MODEL_FRAGMENT:FC_MODEL_SURFACE;
        expect(-1,104,0x33);
        fc_model_texture(&io,kind,100,200,0x33);
        assert(cursor==used);
        used=cursor=0;
        for (unsigned shifted=0;shifted<2;shifted++) for (unsigned rgb=0;rgb<2;rgb++) {
            unsigned cmd=rgb?0xb3:0xc4;
            if (!fragment) expect(-1,104,cmd);
            expect(4,212,300);
            if (fragment) {
                expect(4,348,0xffffc123);
                expect(-4,116,0xffffc123);
            }
            expect(4,336,0xabcd1234);
            expect(-1,105,13);
            expect(4,340,0xfedcba98);
            expect(-4,120,0xfedcba98);
            expect(1,336,0x34);
            expect(-1,107,0x34);
            if (!fragment) {
                expect(4,348,0xffffc123);
                expect(-4,116,0xffffc123);
                if (rgb) expect(-4,116,0x123);
            }
            expect(2,0x4a0750,shifted);
            if (shifted) {
                expect(2,204,0xffff);
                expect(-2,108,0);
                expect(2,206,0x1ff);
                expect(2,0x4a0750,1);
                expect(-2,110,0x200);
                expect(2,208,0xfffe);
                expect(2,0x4a0750,0x8002);
                expect(-2,112,0x8000);
                expect(2,210,0x8888);
                expect(2,0x4a0750,0);
                if (fragment) expect(-1,104,cmd);
                expect(-2,114,0x8888);
            } else {
                expect(4,204,0x01ffffff);
                expect(-4,108,0x01ffffff);
                expect(4,208,0x8888fffe);
                expect(-4,112,0x8888fffe);
                if (fragment) expect(-1,104,cmd);
            }
            FcModelTexture t=fc_model_texture(&io,kind,100,200,cmd);
            assert(cursor==used);
            used=cursor=0;
            assert(t.image==300 && t.pixels==0xfedcba98 && t.shifted==(int)shifted);
            assert(t.palette==(rgb && !fragment?0x123u:0xffffc123u));
            assert(t.uv[0]==(shifted?0x02000000u:0x01ffffffu));
            assert(t.uv[1]==(shifted?0x88888000u:0x8888fffeu));
            if (shifted) assert(t.last_pair==0x8888 && t.last_shift==0);
        }
    }
}

static void commands(void) {
    for (unsigned word=0;word<65536;word++) {
        FcModelCommand c=fc_model_command(word|0xdead0000u);
        assert(c.shape==word/256%16);
        assert(c.group_mask==1u<<(word/4096%8));
        assert(c.reflected==(word>=32768));
    }
    for (unsigned remaining=1;remaining<=257;remaining++) {
        FcModelPiece p=fc_model_piece(remaining);
        assert(p.word==remaining/32 && p.bit==remaining%32);
        assert(p.mask==(1u<<(remaining%32)));
    }
    for (unsigned flags=0;flags<256;flags++) {
        assert(fc_model_depth_bias(flags)==(flags&8?0u:256u));
        assert(fc_model_fixed_frame((flags<<24)|0x00ffffff)==!!(flags&2));
    }
}

static void clipping(void) {
    for (unsigned shape=0;shape<16;shape++) {
        assert(fc_model_known_primitive(shape)==(shape>=3 && shape<=8));
        for (unsigned code=0;code<256;code++) {
            int visible=shape==3 || shape==4 ? code==192 :
                        shape>=5 && shape<=8 && code%2==0;
            assert(fc_model_visible(shape,code)==visible);
        }
    }
    /* No vertex inside both axes. The two vertices still admit the face. */
    for (unsigned split=0;split<=1;split++) {
        unsigned center=fc_projection_center(split);
        unsigned x=fc_projection_code(0,1920,center,0);
        unsigned y=fc_projection_code(center*2,0,center,0);
        assert(x==64 && y==128);
        assert(fc_model_visible(3,x|y) && fc_model_visible(4,x|y));
        assert(!fc_model_visible(3,x|y|1) && !fc_model_visible(4,x|y|2));
    }
}

static void check_cross(uint32_t a,uint32_t b,uint32_t c) {
    int64_t x=(int16_t)a,y=(int16_t)(a>>16);
    int64_t p=((int16_t)b-x)*((int16_t)(c>>16)-y);
    int64_t q=((int16_t)c-x)*((int16_t)(b>>16)-y);
    FcModelCross cross=fc_model_cross(a,b,c);
    assert(cross.first==(uint32_t)p && cross.second==(uint32_t)q);
    assert(cross.determinant==(uint32_t)(p-q));
    assert(cross.backface==((uint32_t)(p-q)>INT32_MAX));
}

static void winding(void) {
    check_cross(0,0x10001,0x20002);
    check_cross(0x80008000,0x80007fff,0x7fff8000);
    check_cross(0x80008000,0x7fff8000,0x80007fff);
    uint32_t v=1;
    for (unsigned i=0;i<65536;i++) {
        uint32_t a=v;
        uint32_t b=a*1664525u+1013904223u;
        v=b*1664525u+1013904223u;
        check_cross(a,b,v);
    }
}

/* Reference shifts use division and an explicit correction for negatives. */
static uint32_t floor_quotient(int64_t value,int divisor) {
    return (uint32_t)(value/divisor-(value%divisor<0));
}

static void pose_selection(void) {
    for (unsigned byte=0;byte<256;byte++) {
        assert(fc_model_bounds_visible(0xdeadbe00u|byte)==(byte==2));
        assert(fc_model_last_part(byte)==(byte>=128));
        uint32_t features=(byte<<24)|0x00ffffff;
        assert(fc_model_geometry_path(features)==(byte&2?FC_MODEL_PARTS:FC_MODEL_RIGID));
    }
    /* The fixed box and an active pose channel can coexist. A new
       resource feature read can select rigid geometry after clipping. */
    uint32_t features=PC_MODEL_ARTICULATED|PC_MODEL_HAS_CHANNELS;
    assert(fc_model_fixed_frame(features));
    assert(fc_model_sample(FC_MODEL_MOVE_X,0,10,7).index==17);
    assert(fc_model_geometry_path(features^PC_MODEL_ARTICULATED)==FC_MODEL_RIGID);
    assert(pc_contact_boxes(0x1000,-2)==0xfe8);
    assert(pc_model_frame_offset(-2)==0xfffffffcu);
    assert(pc_model_frame_offset(2)==12);

    static const FcModelComponent components[]={
        FC_MODEL_MOVE_X,FC_MODEL_MOVE_Y,FC_MODEL_MOVE_Z,
        FC_MODEL_TURN_X,FC_MODEL_TURN_Y,FC_MODEL_TURN_Z
    };
    static const unsigned masks[]={32,16,8,4,2,1};
    static const uint16_t fields[]={0,1,32767,32768,65535};
    for (unsigned flags=0;flags<256;flags++)
    for (unsigned i=0;i<6;i++)
    for (unsigned j=0;j<sizeof fields/sizeof *fields;j++) {
        int raw=fields[j],signed_value=raw>=32768?raw-65536:raw;
        assert(pc_model_component_offset(components[i])==8+2*i);
        FcModelSample sample=fc_model_sample(components[i],flags,raw,-2);
        assert(sample.selector==masks[i]);
        if (flags&masks[i]) {
            assert(!sample.indexed && sample.constant==(uint32_t)signed_value);
            assert(fc_model_displacement(sample.constant)==(uint32_t)(signed_value*16));
        } else {
            assert(sample.indexed && sample.index==(uint32_t)(raw-2));
        }
    }
}

static void pose_ranges(void) {
    assert(PC_MODEL_DESCRIPTOR_BYTES==20 && PC_PIECE_MOTION_BYTES==20);
    PcModelSlot part=pc_model_slot(0x1000,3);
    assert(part.matrix==0x1090 && part.parent==0x1060 && part.offset==144);
    assert(pc_model_slot(0,0).parent==0xffffffd0u);
    PcModelRange normals=pc_model_range(0x1000,255,0);
    PcModelRange points=pc_model_range(0x2000,2,255);
    assert(normals.count==0 && normals.destination==0x17f8);
    assert(pc_model_source(0x3000,normals)==0x37fc);
    assert(points.count==255 && points.destination==0x2010);
    assert(pc_model_source(0xfffffff0,points)==4);
    /* A replacement start after projecting point 2 clips point 3.
       Each mask occupies a single byte. */
    PcModelClip clip=pc_model_clip(0x2000,0x5000,3);
    assert(clip.points==0x2018 && clip.masks==0x5003);
}

static int64_t light_quarter(uint32_t value) {
    return (int32_t)floor_quotient((int32_t)value,4);
}

static void pose_lighting(void) {
    static const FcModelVector vectors[]={
        {0,0,0},{1,-5,15},{-1,4,1025},{8192,0,0},
        {0x80000001,0x7fffffff,0x80000000},{0xffff0000,0x7ffe0001,0x73339999}
    };
    unsigned n=sizeof vectors/sizeof *vectors;
    for (unsigned i=0;i<n;i++) for (unsigned j=0;j<n;j++) {
        FcModelVector axis=vectors[i],light=vectors[j];
        int64_t x=light_quarter(axis.x)*light_quarter(light.x);
        int64_t y=light_quarter(axis.y)*light_quarter(light.y);
        int64_t z=light_quarter(axis.z)*light_quarter(light.z);
        uint32_t sum=(uint32_t)(x+y+z);
        FcModelLightRow row=fc_model_light_row(axis,light);
        assert(row.value==floor_quotient((int32_t)sum,4096));
        assert(row.y_product==(uint32_t)y && row.carry==sum/2048%2);
    }
}

/* Put the translation at the camera pointer. Shifting X changes which
   camera supplies Y and Z. The composition output then aliases all
   three words. Use the same ordered access script as the material tests. */
static uint32_t translation[3];
static uint32_t camera_read(uint32_t address,unsigned width) {
    uint32_t value=fetch(address,width);
    if (address>=PC_VIEW && address<=PC_VIEW+8)
        assert(value==translation[(address-PC_VIEW)/4]);
    return value;
}
static void camera_write(uint32_t address,uint32_t value,unsigned width) {
    store(address,value,width);
    translation[(address-PC_VIEW)/4]=value;
}
static void pose_camera(void) {
    const FcModelFields io={camera_read,camera_write};
    translation[0]=0x1000;
    translation[1]=0xfffffff0;
    translation[2]=0x7fffffff;
    expect(4,PC_VIEW,0x1000);
    expect(4,PC_VIEW+4,0xfffffff0);
    expect(4,PC_VIEW+8,0x7fffffff);
    expect(4,0x107c,0x800);
    expect(4,PC_VIEW,0x1000);
    expect(-4,PC_VIEW,0x800);
    expect(4,PC_VIEW,0x800);
    expect(4,0x880,0x11);
    expect(4,PC_VIEW+4,0xfffffff0);
    expect(-4,PC_VIEW+4,0xffffffdf);
    expect(4,PC_VIEW,0x800);
    expect(4,0x884,0x80000000);
    expect(4,PC_VIEW+8,0x7fffffff);
    expect(-4,PC_VIEW+8,0xffffffff);
    PcModelView view=pc_model_relative(&io,PC_VIEW,translation[0]);
    assert(cursor==used && view.last_shift==0x80000000);
    translation[0]=translation[1]=translation[2]=0;
    expect(-4,PC_VIEW,0x1000);
    expect(-4,PC_VIEW+4,0xfffffff0);
    expect(-4,PC_VIEW+8,0x7fffffff);
    pc_model_restore(&io,PC_VIEW,view.saved);
    assert(cursor==used && translation[0]==0x1000);
    assert(translation[1]==0xfffffff0 && translation[2]==0x7fffffff);
    used=cursor=0;
}

static void depths_and_billboards(void) {
    const int z[]={-32768,-1029,-17,-3,-1,0,1,7,16,1029,4095,32767};
    unsigned n=sizeof z/sizeof *z;
    for (unsigned i=0;i<n;i++) for (unsigned j=0;j<n;j++) {
        int a=z[i],b=z[j];
        assert(fc_ray_midpoint(a,b)==(uint32_t)((a+b)/2));
        assert(fc_model_radius(a,b)==(uint32_t)(b?(4096*a)/b:0));
        for (unsigned k=0;k<n;k++) for (unsigned l=0;l<n;l++) {
            int c=z[k],d=z[l];
            assert(fc_model_triangle_depth(a,b,c)==floor_quotient(5*(a+b+c)+a,16));
            assert(fc_model_quad_depth(a,b,c,d)==floor_quotient(a+b+c+d,4));
            FcModelBillboard board=fc_model_billboard((FcModelXY){a,b},c,d);
            for (unsigned corner=0;corner<4;corner++) {
                assert(board.corner[corner].x==(uint32_t)(a+(corner==1 || corner==2?c:-c)));
                assert(board.corner[corner].y==(uint32_t)(b+(corner<2?-d:d)));
            }
        }
    }
}

static void strips(void) {
    /* Fixed PC metric samples include the change of formula just beyond
       the 2:1 slope and a full signed halfword span. */
    static const int samples[][3]={
        {0,0,0},{8,0,8},{8,4,9},{8,5,8},{8,8,11},{640,480,810},
        {65535,65535,92670},{65535,32767,73215}
    };
    static const int radii[]={0,7,-11,32767,-32768,2097151,-2097152,134213632};
    for (unsigned i=0;i<sizeof samples/sizeof *samples;i++)
    for (unsigned direction=0;direction<8;direction++) {
        int x=samples[i][direction&1],y=samples[i][1-(direction&1)],length=samples[i][2];
        if (direction&2) x=-x;
        if (direction&4) y=-y;
        FcModelXY a={x<0?32767:-32768,y<0?32767:-32768};
        FcModelXY b={a.x+x,a.y+y};
        for (unsigned j=0;j<sizeof radii/sizeof *radii;j++) {
            int r[]={radii[j],radii[(j+1)%8]};
            FcModelStrip strip=fc_model_strip_offsets(a,b,r[0],r[1]);
            for (unsigned end=0;end<2;end++) {
                int64_t numerator=(int32_t)(1024LL*r[end]);
                int64_t scale=length?numerator/length:0;
                FcModelXY offset=end?strip.end:strip.start;
                assert(offset.x==floor_quotient((int32_t)(y*scale),1024));
                assert(offset.y==floor_quotient((int32_t)(-x*scale),1024));
            }
        }
    }
}

int main(void) {
    materials();
    textures();
    commands();
    pose_selection();
    pose_ranges();
    pose_lighting();
    pose_camera();
    clipping();
    winding();
    depths_and_billboards();
    strips();
    return 0;
}

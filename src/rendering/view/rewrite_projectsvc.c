/* PC projection bindings. Keep the camera coordinates and caller
   scratch in the guest frame while clipping and drawing the projected list. */
#include "native_projectsvc.h"
#include "rendering/rewrite_draw_layout.h"
#include "rewrite_view_layout.h"
#include "rendering/effects/native_cloud.h"
#include "rendering/effects/rewrite_cloud_layout.h"
#include "native_viewsvc.h"
#include "rewrite_projectsvc_frame.h"
#ifdef FC_DESKTOP_PLAYER
#include "rendering/opengl/wide.h"
#include "rendering/opengl/shadow.h"
#include "rendering/effects/muzzle_policy.h"
#endif

void fc_guest_viewlamp(void) {
    uint32_t sp=g_esp,basis=projectsvc_word(PC_VIEW);
    g_eax=basis+40;
    player_add(basis,40);
    PROJECTSVC_INVOKE(sp,0x426ec3,FC_ENTRY(fc_guest_transform_one),g_eax,0x48b7a8,0x4a0740);
    g_esp=sp+4;
}

/* Center and the two size components share one reciprocal. The working
   x, y and size slots are overwritten in order before the next read. */
void fc_guest_projectquad(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    MEM32(sp-8)=g_ecx;
    g_ecx=projectsvc_word(sp+4);
    MEM32(sp-12)=g_esi;
    uint32_t depth=projectsvc_i16(g_ecx+PC_POINT_Z);
    if ((int32_t)depth<=FC_PROJECT_QUAD_NEAR) {
        g_eax=fc_frame_low8(g_eax,1);
        player_sub(depth,FC_PROJECT_QUAD_NEAR);
    } else {
        static const uint8_t offsets[]={PC_POINT_X,PC_POINT_Y,PC_QUAD_WIDTH,PC_QUAD_HEIGHT};
        projectsvc_store(sp-8,projectsvc_i16(g_ecx));
        projectsvc_store(sp+4,fc_view_project_scale(depth));
        uint32_t center=fc_projection_center(projectsvc_byte(PC_SPLIT));
        for (unsigned i=0;i<4;i++) {
            uint32_t value=projectsvc_word(sp-8);
            uint32_t scale=projectsvc_word(sp+4);
            enum FcProjectAxis axis=i==0?FC_PROJECT_X:i==1?FC_PROJECT_Y:FC_PROJECT_EXTENT;
            uint32_t output=fc_project_component(axis,center,value,scale);
            if (i<3) projectsvc_store(sp-8,projectsvc_i16(g_ecx+offsets[i+1]));
            else {
                g_edx=output&0xffff0000u;
                g_eax=output&0xffffff00u;
            }
            projectsvc_store16(g_ecx+offsets[i],output);
        }
        fc_frame_test_value8(0);
    }
    g_esi=MEM32(sp-12);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

/* The radius-inclusive test uses a nearer plane and supplies the
   widescreen model pass. The other test uses the fixed PC frustum. */
static void project_bounds(enum FcFrustum kind) {
    int inclusive=kind==FC_PACKED_VOLUME;
    uint32_t sp=g_esp,point=MEM32(sp+4);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    uint32_t radius=MEM32(sp+8);
    FcDepthTest z=fc_test_depth(kind,projectsvc_i16(point+PC_POINT_Z),radius);
    uint32_t depth=z.depth;
    if (inclusive) { g_edx=depth; g_ecx=z.distance; g_eax=radius; }
    if (!z.visible) {
        g_eax=fc_frame_low8(g_eax,1);
        player_sub(z.distance,z.near_plane);
    } else {
        unsigned split=projectsvc_byte(PC_SPLIT);
        uint32_t x=fc_frustum_side(kind,split,projectsvc_i16(point));
#ifdef FC_DESKTOP_PLAYER
        if (inclusive) x=fc_wide_horizontal(x);
#endif
        g_ecx=fc_view_side_limit(depth,radius,split);
        if (!inclusive) g_edx=x;
        if (!fc_inside_plane(x,g_ecx)) {
            g_eax=radius&0xffffff00u;
            fc_frame_test_value8(0);
        } else {
            uint32_t y=fc_frustum_height(kind,projectsvc_i16(point+PC_POINT_Y));
            g_ecx=fc_view_height_limit(depth,radius);
            g_edx=inclusive?15*depth:y;
            uint32_t packed=(inclusive?3:15)*depth;
            uint32_t inside=fc_inside_plane(y,g_ecx);
            uint32_t result=(fc_frame_low8(packed,inside)-1)&~1u;
            g_eax=result+2;
            player_add(result,2);
        }
    }
    g_esp=sp+4;
}
void fc_guest_clipradius(void) { project_bounds(FC_PACKED_CENTER); }
void fc_guest_clipcenter(void) { project_bounds(FC_PACKED_VOLUME); }

void fc_guest_projectpoints(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    MEM32(sp-16)=g_edi;
    unsigned split=projectsvc_byte(PC_SPLIT);
    uint32_t center=fc_projection_center(split);
    uint32_t count=projectsvc_word(sp+12);
    g_eax=count;
    player_test(count);
    if ((int32_t)count>0) {
#ifdef FC_DESKTOP_PLAYER
        unsigned vertices=count,display_margin=0;
        uint8_t *columns=NULL;
#endif
        g_ecx=projectsvc_word(sp+4);
        MEM32(sp-20)=g_esi;
        MEM32(sp-24)=g_ebx;
        projectsvc_store(sp-8,count);
        do {
            uint32_t depth=projectsvc_i16(g_ecx+PC_POINT_Z),code=1,column=0;
            if ((int32_t)depth>FC_PROJECT_LIST_NEAR) {
                projectsvc_store(sp+4,projectsvc_i16(g_ecx));
                projectsvc_store(sp+12,fc_view_project_scale(depth));
                projectsvc_store(sp-12,projectsvc_i16(g_ecx+PC_POINT_Y));
                uint32_t x=projectsvc_word(sp+4);
                uint32_t sx=projectsvc_word(sp+12);
                uint32_t y=projectsvc_word(sp-12);
                uint32_t sy=projectsvc_word(sp+12);
                uint32_t margin=0;
                column=fc_project_component(FC_PROJECT_X,center,x,sx);
                g_edx=fc_project_component(FC_PROJECT_Y,center,y,sy);
#ifdef FC_DESKTOP_PLAYER
                margin=fc_wide_margin();
#endif
                code=fc_projection_code(column,g_edx,center,margin);
                projectsvc_store16(g_ecx,column);
                projectsvc_store16(g_ecx+PC_POINT_Y,g_edx);
            }
            uint32_t out=projectsvc_word(sp+8);
#ifdef FC_DESKTOP_PLAYER
            /* Keep exactly the game's original reads and writes. The
               display also sees the full column before 16-bit packing. */
            if(count==vertices)columns=fc_wide_model_columns(out,count,&display_margin);
            if(columns)*columns++=(uint8_t)(code==1?code:
                fc_projection_code(column,g_edx,center,display_margin));
#endif
            player_flags(FK_DEC,1,1,g_ecx+PC_POINT_BYTES<g_ecx);
            g_ecx+=PC_POINT_BYTES;
            projectsvc_store8(out,code);
            projectsvc_store(sp+8,out+1);
            count=projectsvc_word(sp-8)-1;
            projectsvc_store(sp-8,count);
        } while (count);
        g_eax=0;
        g_ebx=MEM32(sp-24);
        g_esi=MEM32(sp-20);
    }
    g_edi=MEM32(sp-16);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

/* The desktop wrapper also runs this gate for the extra columns. */
void fc_guest_admitmodel(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-12)=g_edi;
    uint32_t model=projectsvc_word(g_esi);
    g_edi=MEM32(sp+8);
    uint32_t mode=model?projectsvc_byte(g_edi):0;
    if (!model || (mode&32)) {
        g_eax&=0xffffff00u;
        fc_frame_test_value8(0);
    } else {
        player_flags(FK_NARROW(FK_TEST,24),mode<<24,32u<<24,0);
        PROJECTSVC_INVOKE(sp-12,0x4280c2,FC_ENTRY(fc_guest_modelprepare),g_esi);
        g_ebx=fc_frame_low8(g_ebx,g_eax);
        fc_frame_test_value8(g_ebx);
        if ((uint8_t)g_ebx) {
            uint32_t flags=projectsvc_word(g_edi)>>25;
            g_eax=MEM32(sp+12);
            g_ecx=flags&1;
            player_flags(FK_TEST,flags,1,0);
            PROJECTSVC_INVOKE(sp-12,0x4280df,FC_ENTRY(fc_guest_modelpackets),g_esi,g_ecx,g_eax);
            g_eax=fc_frame_low8(g_eax,g_ebx);
        }
    }
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* In the second particle integrator the emitter adds acceleration along
   the local radius. Keep the saved list link until after retirement. */
static void radial_advance(uint32_t s,uint32_t owner,int16_t strength) {
    uint32_t point=g_esi;
    uint32_t next=projectsvc_word(point+PC_CELL_NEXT);
    int16_t px=(int16_t)projectsvc_half(point+PC_CELL_X);
    MEM32(s+48)=next;
    int16_t py=(int16_t)projectsvc_half(point+PC_CELL_Y);
    int16_t ty=(int16_t)projectsvc_half(owner+PC_CLOUD_TARGET_Y);
    int16_t pz=(int16_t)projectsvc_half(point+PC_CELL_Z);
    int16_t vy=(int16_t)projectsvc_half(point+PC_CELL_VY);
    int16_t ay=(int16_t)projectsvc_half(point+PC_CELL_WEIGHT);
    int16_t tz=(int16_t)projectsvc_half(owner+PC_CLOUD_TARGET_Z);
    int16_t vz=(int16_t)projectsvc_half(point+PC_CELL_VZ);
    int16_t az=(int16_t)projectsvc_half(point+PC_CELL_WEIGHT);
    int16_t tx=(int16_t)projectsvc_half(owner+PC_CLOUD_TARGET_X);
    int16_t vx=(int16_t)projectsvc_half(point+PC_CELL_VX);
    int16_t ax=(int16_t)projectsvc_half(point+PC_CELL_WEIGHT);
    FcCloudMotion x=fc_cloud_motion(vx,tx,ax,fc_projection_pull(px,strength),g_ebp);
    FcCloudMotion y=fc_cloud_motion(vy,ty,ay,fc_projection_pull(py,strength),g_ebp);
    FcCloudMotion z=fc_cloud_motion(vz,tz,az,fc_projection_pull(pz,strength),g_ebp);
    uint32_t sx=projectsvc_half(point+PC_CELL_VX)+(x.velocity-(uint32_t)vx);
    uint32_t sy=projectsvc_half(point+PC_CELL_VY)+(y.velocity-(uint32_t)vy);
    uint32_t sz=projectsvc_half(point+PC_CELL_VZ)+(z.velocity-(uint32_t)vz);
    projectsvc_store16(point+PC_CELL_VX,sx);
    projectsvc_store16(point+PC_CELL_VY,sy);
    uint32_t xpos=projectsvc_word(point+PC_CELL_X)+x.delta;
    projectsvc_store16(point+PC_CELL_VZ,sz);
    uint32_t ypos=projectsvc_yz(point+PC_CELL_Y)+y.delta;
    projectsvc_store16(point+PC_CELL_Y,ypos);
    g_edx=projectsvc_word(point+PC_CELL_Z);
    projectsvc_store16(point+PC_CELL_X,xpos);
    projectsvc_store16(point+PC_CELL_Z,g_edx+z.delta);
    g_eax=(uint32_t)(int16_t)sz;
    g_ecx=MEM32(s+32);
    g_ebx=MEM32(s+40)^g_ecx;
    g_edi=MEM32(s+68);
}

/* Spread colour updates over four frames. Some emitters use a single
   intensity budget. Others reverse or suppress individual RGB rates. */
static void radial_colour(uint32_t s) {
    if (!fc_cloud_tint_due(g_ebx)) return;
    uint32_t mode=projectsvc_byte(g_edi+PC_CLOUD_TINT);
    uint32_t mask=projectsvc_byte(g_esi+PC_CELL_TINT_MASK);
    FcCloudTint tint=fc_cloud_tint(mode,mask);
    g_eax=fc_frame_low8(g_eax,mode);
    if (tint.mode==FC_CLOUD_BUDGET) {
        uint32_t allow=tint.red?~0u:0;
        g_ecx=MEM32(s+16);
        g_edx=allow&g_ecx;
        player_flags(FK_TEST,allow,g_ecx,0);
        PROJECTSVC_INVOKE(s,0x42a90a,FC_ENTRY(fc_guest_particle_budget),g_esi,g_edx);
    } else if (tint.mode==FC_CLOUD_REVERSIBLE) {
        g_edi=MEM32(s+20);
        if (tint.blue<0) g_edi=0-g_edi;
        g_ecx=MEM32(s+24);
        if (tint.green<0) g_ecx=0-g_ecx;
        g_eax=MEM32(s+16);
        if (tint.red<0) {
            player_sub(0,g_eax);
            g_eax=0-g_eax;
        } else player_flags(FK_NARROW(FK_TEST,24),mask<<24,8u<<24,0);
        MEM32(s-4)=g_edi;
        MEM32(s-8)=g_ecx;
        MEM32(s-12)=g_eax;
        g_eax=MEM32(s+68);
        MEM32(s-16)=g_esi;
        MEM32(s-20)=g_eax;
        projectsvc_call(0x42a942,FC_ENTRY(fc_guest_particle_rgb),s-24,5);
        g_edi=MEM32(s+68);
    } else {
        MEM32(s-4)=tint.blue?MEM32(s+20):0;
        g_ecx=MEM32(s+24);
        MEM32(s-8)=g_edx=tint.green?g_ecx:0;
        g_edx=MEM32(s+16);
        uint32_t allow=tint.red?~0u:0;
        player_flags(FK_TEST,allow,g_edx,0);
        MEM32(s-12)=g_eax=allow&g_edx;
        MEM32(s-16)=g_esi;
        MEM32(s-20)=g_edi;
        projectsvc_call(0x42a985,FC_ENTRY(fc_guest_particle_rgb),s-24,5);
    }
}

static int radial_below_ground(uint32_t s) {
    if (!fc_cloud_floor_due(g_ebx) || (projectsvc_byte(g_edi+PC_FX_POLICY)&FC_CLOUD_SKIP_FLOOR) ||
        (int16_t)projectsvc_half(g_esi+PC_CELL_VY)>=0) return 0;
    uint32_t basis=MEM32(s+44);
    for (unsigned i=0;i<3;i++) {
        g_ecx=projectsvc_i16(g_esi+PC_CELL_X+2*i)<<4;
        if (!i) MEM32(s-4)=MEM32(s-8)=MEM32(s-12)=0;
        g_edx=projectsvc_word(basis+36+4*i);
        player_add(g_edx,g_ecx);
        MEM32(s+52+4*i)=g_edx+=g_ecx;
    }
    MEM32(s-16)=g_eax=s+52;
    projectsvc_call(0x42a9de,FC_ENTRY(fc_guest_floorquery),s-20,4);
    g_ecx=MEM32(s+56);
    player_sub(g_ecx,g_eax);
    return (int32_t)g_ecx<(int32_t)g_eax;
}

static void radial_retire(uint32_t s) {
    if (radial_below_ground(s)) {
        g_ecx=MEM32(s+28);
        PROJECTSVC_INVOKE(s,0x42a9f5,FC_ENTRY(fc_guest_cloudfade),g_edi,g_ecx,g_esi);
    } else {
        g_ecx=fc_frame_low16(g_ecx,projectsvc_half(g_esi+PC_CELL_AGE_SIZE));
        uint32_t elapsed=(g_ecx&FC_CLOUD_TIME_MASK)?MEM32(s+72):0;
        FcCloudAge age=fc_cloud_age(g_ecx,elapsed);
        g_eax=age.remaining;
        if (!age.expired) {
            MEM32(s+28)=g_esi;
            projectsvc_store16(g_esi+PC_CELL_AGE_SIZE,age.packed);
            return;
        }
        player_flags(FK_NARROW(FK_TEST,16),g_eax<<16,g_eax<<16,0);
        g_edx=MEM32(s+28);
        PROJECTSVC_INVOKE(s,0x42aa2a,FC_ENTRY(fc_guest_cloudfade),g_edi,g_edx,g_esi);
    }
    projectsvc_store(PC_CLOUD_TOTAL,g_eax=projectsvc_word(PC_CLOUD_TOTAL)-1);
}

void fc_guest_cloudmotion(void) {
    uint32_t sp=g_esp,s=sp-64;
    fc_frame_save(s+16);
    uint32_t owner=g_ebx=MEM32(sp+4);
    g_eax=projectsvc_word(owner+PC_FX_ATTACHMENT);
    player_test(g_eax);
    g_ecx=g_eax?projectsvc_word(g_eax+PC_FX_LINK_SOURCE):0;
    MEM32(s-4)=owner+PC_FX_POSE;
    g_edx=fc_frame_low16(owner+PC_FX_POSE,projectsvc_half(owner+PC_FX_POLICY));
    MEM32(s-8)=g_eax;
    g_eax=fc_frame_low8(g_eax,projectsvc_byte(owner+PC_FX_SELECTOR));
    MEM32(s-12)=0;
    MEM32(s-16)=g_eax;
    MEM32(s-20)=g_edx;
    MEM32(s-24)=g_ecx;
    projectsvc_call(0x42a6fa,FC_ENTRY(fc_guest_effectanchor),s-28,6);
    g_esi=projectsvc_word(owner+PC_CLOUD_ACTIVE);
    MEM32(s+44)=g_eax;
    if (!g_esi && projectsvc_byte(owner+PC_FX_REPEATS)==FC_FX_NO_REPEAT) {
        projectsvc_store8(owner+PC_FX_FLAGS,projectsvc_byte(owner+PC_FX_FLAGS)|FC_FX_REMOVE);
    } else {
        uint32_t delta=MEM32(sp+8);
        MEM32(s+28)=0;
        g_ebp=fc_cloud_ticks(delta<<12);
        FcGlowStep red=fc_cloud_tint_step(projectsvc_half(owner+PC_CLOUD_RED_RATE),delta);
        unsigned flags=projectsvc_byte(owner+PC_CLOUD_TINT);
        MEM32(s+16)=red.amount;
        g_ecx=red.negative_product;
        if (fc_cloud_tint_mode(flags)!=FC_CLOUD_BUDGET) {
            FcGlowStep green=fc_cloud_tint_step(projectsvc_half(owner+PC_CLOUD_GREEN_RATE),delta);
            FcGlowStep blue=fc_cloud_tint_step(projectsvc_half(owner+PC_CLOUD_BLUE_RATE),delta);
            MEM32(s+24)=green.amount;
            MEM32(s+20)=blue.amount;
            g_ecx=blue.negative_product;
        }
        MEM32(s+36)=projectsvc_i16(owner+PC_CLOUD_ACCELERATION);
        MEM32(s+40)=g_edx=projectsvc_word(PC_CLOUD_FRAME);
        MEM32(s+32)=0;
        while (g_esi) {
            radial_advance(s,owner,(int16_t)MEM32(s+36));
            radial_colour(s);
            radial_retire(s);
            g_esi=MEM32(s+48);
            g_ecx=++MEM32(s+32);
        }
    }
    g_eax=0;
    fc_frame_return(s+16);
    player_add(s+16,48);
    g_esp=sp+4;
}

/* A strand can be visible even when its first endpoint is out of range.
   The second distance test is skipped if the first already passed. */
static int stroke_in_range(uint32_t s) {
    uint32_t row=projectsvc_word(g_ebp+16)+g_edi;
    g_ebx=projectsvc_word(g_esi);
    uint32_t x=projectsvc_word(projectsvc_word(row));
    MEM32(s+32)=x-g_ebx;
    uint32_t y=projectsvc_word(projectsvc_word(row)+4);
    MEM32(s+36)=y-projectsvc_word(g_esi+4);
    uint32_t z=projectsvc_word(projectsvc_word(row)+8);
    g_eax=projectsvc_word(g_esi+8);
    g_edx=s+32;
    player_sub(z,g_eax);
    MEM32(s+40)=g_ecx=z-g_eax;
    PROJECTSVC_INVOKE(s,0x43ec04,FC_ENTRY(fc_guest_length),s+32);
    if ((int32_t)g_eax<0x20000) return 1;
    row=projectsvc_word(g_ebp+16)+g_edi;
    g_ebx=projectsvc_word(g_esi+4);
    unsigned last=projectsvc_i16(row+8);
    x=projectsvc_word(projectsvc_word(row)+12*last);
    MEM32(s+32)=x-projectsvc_word(g_esi);
    last=projectsvc_i16(row+8);
    y=projectsvc_word(projectsvc_word(row)+12*last+4);
    MEM32(s+36)=y-g_ebx;
    g_edx=projectsvc_word(row);
    last=projectsvc_i16(row+8);
    z=projectsvc_word(g_edx+12*last+8);
    uint32_t origin=projectsvc_word(g_esi+8);
    player_sub(z,origin);
    MEM32(s+40)=g_eax=z-origin;
    g_ecx=s+32;
    PROJECTSVC_INVOKE(s,0x43ec5d,FC_ENTRY(fc_guest_length),s+32);
    return (int32_t)g_eax<0x20000;
}

static uint32_t stroke_segments(uint32_t at) {
    return projectsvc_i16(projectsvc_word(g_ebp+16)+g_edi+at);
}

/* Transform the world row into the caller's in-place point array, with
   one clip byte per point. Both counts include the last endpoint. */
static void stroke_project(uint32_t s) {
    uint32_t points=s+144,row=projectsvc_word(g_ebp+16)+g_edi;
    g_esi=projectsvc_word(PC_VIEW);
    MEM32(s+16)=0;
    uint32_t count=projectsvc_i16(row+8)+1;
    for (uint32_t i=0;(int32_t)i<(int32_t)count;i++) {
        for (unsigned j=0;j<3;j++) {
            uint32_t p=projectsvc_word(row)+12*i+4*j;
            uint32_t coord=projectsvc_word(p);
            uint32_t origin=projectsvc_word(g_esi+124+4*j);
            projectsvc_store16(points+i*8+2*j,fc_shift_signed(coord-origin,4));
        }
        count=g_ebx=projectsvc_i16(row+8)+1;
        MEM32(s+16)=i+1;
        g_esi=projectsvc_word(PC_VIEW);
    }
    g_eax=projectsvc_i16(row+8)+1;
    g_ecx=g_edx=points;
    player_add(g_esi,40);
    g_esi+=40;
    PROJECTSVC_INVOKE(s,0x43ed00,FC_ENTRY(fc_guest_model_vector),g_esi,points,points,g_eax);
    uint32_t segments=stroke_segments(8);
    g_eax=points;
    g_edx=s+44;
    g_ecx=segments+1;
    player_flags(FK_INC,segments,1,g_flag_cf);
    PROJECTSVC_INVOKE(s,0x43ed1f,FC_ENTRY(fc_guest_projectpoints),points,g_edx,g_ecx);
}

/* Software drawing nudges the first endpoint one unit toward the
   second along the longer axis. Ties advance Y, even at zero length. */
static void stroke_nudge(uint32_t p) {
    g_edx=fc_frame_low16(g_edx,projectsvc_half(p));
    uint32_t x=projectsvc_half(p+8);
    g_ebx=fc_frame_low16(g_ebx,projectsvc_half(p+2));
    uint32_t y=projectsvc_half(p+10);
    int dx=(int16_t)(x-g_edx),dy=(int16_t)(y-g_ebx);
    uint32_t ax=dx<0?-dx:dx,ay=dy<0?-dy:dy;
    if ((dx<0)!=(dy<0)) g_eax=ax;
    else g_eax=fc_frame_low16(g_eax,(uint32_t)dx);
    uint32_t carry=dx<0 && dy<0?ax>ay:ax<ay;
    if (ax>ay) {
        player_flags(dx<0?FK_DEC:FK_INC,g_edx,1,carry);
        g_edx+=dx<0?~0u:1;
        projectsvc_store16(p,g_edx);
    } else {
        player_flags(dy<0?FK_DEC:FK_INC,g_ebx,1,carry);
        g_ebx+=dy<0?~0u:1;
        projectsvc_store16(p+2,g_ebx);
    }
}

static uint32_t stroke_colour(unsigned channel) {
    g_ecx=projectsvc_word(g_ebp+16);
    g_edx=fc_frame_low8(g_edx,projectsvc_byte(g_edi+g_ecx+12+channel));
    return g_edx;
}

static void stroke_packet(uint32_t s) {
    g_eax=projectsvc_word(FC_DRAW_CURSOR);
    g_edx=projectsvc_i16(g_esi+4);
    projectsvc_store(FC_DRAW_CURSOR,g_eax+FC_DRAW_PACKET_BYTES);
    projectsvc_store(g_eax,g_edx);
    projectsvc_store8(g_eax+4,0x32);
    projectsvc_store8(g_eax+6,2);
    projectsvc_store16(g_eax+40,projectsvc_half(g_esi));
    projectsvc_store16(g_eax+42,projectsvc_half(g_esi+2));
    projectsvc_store16(g_eax+44,MEM16(s+20));
    g_edx=fc_frame_low16(g_edx,MEM16(s+22));
    projectsvc_store16(g_eax+46,g_edx);
    projectsvc_store8(g_eax+25,stroke_colour(0));
    projectsvc_store8(g_eax+26,stroke_colour(1));
    uint32_t blue=stroke_colour(2);
    projectsvc_store8(g_eax+24,0);
    projectsvc_store8(g_eax+27,blue);
}

static void stroke_render(uint32_t s) {
    g_ecx=projectsvc_word(g_ebp+16);
    g_eax=MEM32(s+16)=0;
    if ((int16_t)projectsvc_half(g_edi+g_ecx+8)<=0) return;
    g_esi=s+144;
    do {
        uint32_t index=MEM32(s+16),near=s+44+index;
        g_edx=fc_frame_low8(g_edx,MEM8(near)|MEM8(near+1));
        g_ecx=fc_frame_low8(g_ecx,MEM8(near+1));
        if (!(g_edx&1)) {
            g_eax=projectsvc_word(0x511f90);
            player_test(g_eax);
            if ((int32_t)g_eax<=0) stroke_nudge(g_esi);
            uint32_t x=projectsvc_half(g_esi+8);
            g_edx=fc_frame_low16(g_edx,projectsvc_half(g_esi+10));
            g_eax=fc_frame_low16(g_eax,projectsvc_half(g_esi+12));
            MEM16(s+20)=x;
            g_ecx=s+20;
            MEM16(s+22)=g_edx;
            MEM32(s-4)=g_ecx;
            MEM32(s-8)=g_esi;
            MEM16(s+24)=g_eax;
            projectsvc_call(0x43ede9,FC_ENTRY(fc_guest_clipviewline),s-12,2);
            if ((uint8_t)g_eax) stroke_packet(s);
        }
        g_ecx=projectsvc_word(g_ebp+16);
        g_eax=MEM32(s+16)+1;
        g_esi+=8;
        g_edx=projectsvc_i16(g_edi+g_ecx+8);
        MEM32(s+16)=g_eax;
    } while ((int32_t)g_eax<(int32_t)g_edx);
}

void fc_guest_thinstrokes(void) {
    uint32_t sp=g_esp,s=sp-944;
    MEM32(s+12)=g_ebp;
    g_ebp=MEM32(sp+4);
    MEM32(s+8)=g_edi;
    if (!(projectsvc_byte(g_ebp+15)&64)) {
        g_edi=MEM32(s+28)=0;
        if ((int16_t)projectsvc_half(g_ebp+12)>0) {
            MEM32(s+4)=g_esi;
            g_esi=MEM32(sp+8);
            MEM32(s)=g_ebx;
            do {
                if (stroke_in_range(s)) {
                    stroke_project(s);
                    stroke_render(s);
                    g_esi=MEM32(s+952);
                }
                g_eax=MEM32(s+28)+1;
                g_edi+=16;
                g_ecx=projectsvc_i16(g_ebp+12);
                MEM32(s+28)=g_eax;
            } while ((int32_t)g_eax<(int32_t)g_ecx);
            g_ebx=MEM32(s);
            g_esi=MEM32(s+4);
        }
    }
    g_edi=MEM32(s+8);
    g_ebp=MEM32(s+12);
    player_add(sp-928,928);
    g_esp=sp+4;
}

static void shade_points(uint32_t s) {
    uint32_t points=s+20,world=s+124,caster=g_edi;
    uint32_t offset=projectsvc_i16(caster+72)<<4;
    uint32_t box=projectsvc_word(projectsvc_word(caster)+52)+offset;
    int xspan=(int16_t)projectsvc_half(box+14);
    int z=(int16_t)projectsvc_half(box+12);
    int zspan=(int16_t)projectsvc_half(box+18);
    int x=(int16_t)projectsvc_half(box+8);
    xspan+=xspan/4;
    zspan+=zspan/4;
    int xs[]={x-xspan,x,x+xspan,x,x};
    int zs[]={z,z-zspan,z,z+zspan,z};
    for (unsigned i=0;i<5;i++) {
        MEM16(points+8*i)=xs[i];
        MEM16(points+8*i+2)=0;
        MEM16(points+8*i+4)=zs[i];
    }
    g_ebx=xspan;
    g_ebp=zspan;
    g_edi=z;
    g_ecx=points;
    g_eax=world;
    g_edx=MEM32(s+188);
    player_add(g_edx,4);
    g_edx+=4;
    PROJECTSVC_INVOKE(s,0x427a95,FC_ENTRY(fc_guest_model_world),g_edx,points,world,5);
    g_edx=projectsvc_word(PC_VIEW);
    for (unsigned i=0;i<5;i++) {
        uint32_t point=points+8*i,p=world+12*i;
        uint32_t wx=projectsvc_word(p);
        uint32_t ox=projectsvc_word(g_edx+124);
        projectsvc_store16(point,fc_shift_signed(wx-ox,4));
        g_ebp=projectsvc_word(g_edx+128);
        projectsvc_store16(point+2,fc_shift_signed(MEM32(s+60)-g_ebp,4));
        uint32_t wz=projectsvc_word(p+8);
        g_ebx=fc_shift_signed(wz-projectsvc_word(g_edx+132),4);
        projectsvc_store16(point+4,g_ebx);
    }
    g_eax=g_ecx=points;
    g_edi=0;
    player_add(g_edx,40);
    g_edx+=40;
    PROJECTSVC_INVOKE(s,0x427afe,FC_ENTRY(fc_guest_model_vector),g_edx,points,points,5);
    g_eax=points;
    g_edx=s+68;
    PROJECTSVC_INVOKE(s,0x427b12,FC_ENTRY(fc_guest_projectpoints),points,g_edx,5);
    g_ecx=MEM8(s+71);
    g_edx=MEM8(s+70);
    g_eax=MEM8(s+68)|MEM8(s+69)|g_ecx|g_edx;
}

/* Each edge pair uses the same expanded midpoint, with the original
   center and rim kept in the frame for the enhanced renderer. */
static void shade_packets(uint32_t s) {
    uint32_t shade=g_esi*0x01010100u|255,center=s+52;
    g_edx=255;
    for (unsigned i=0;i<4;i++) {
        uint32_t a=s+20+8*i,b=s+20+8*((i+1)&3),mid=s+80+8*i;
        for (unsigned j=0;j<4;j+=2)
            MEM16(mid+j)=fc_projection_arc((int16_t)MEM16(center+j),(int16_t)MEM16(a+j),
                                          (int16_t)MEM16(b+j));
        int sum=(int16_t)MEM16(a+4)+(int16_t)MEM16(b+4);
        MEM16(mid+4)=fc_shift_signed((uint32_t)sum,1);
    }
    MEM32(s+76)=60;
    MEM32(s+64)=3;
    for (unsigned i=0;i<4;i++) {
        uint32_t a=s+20+8*i,b=s+20+8*((i+1)&3),mid=s+80+8*i;
        uint32_t first=projectsvc_word(FC_DRAW_CURSOR);
        MEM32(s+60)=b;
        projectsvc_store(FC_DRAW_CURSOR,first+FC_DRAW_PACKET_BYTES);
        uint32_t joint=projectsvc_word(mid);
        int16_t depth=(int16_t)projectsvc_half(mid+4);
        MEM32(s+16)=(uint32_t)depth;
        for (unsigned second=0;second<2;second++) {
            uint32_t slot=first;
            if (second) {
                slot=projectsvc_word(FC_DRAW_CURSOR);
                projectsvc_store(FC_DRAW_CURSOR,slot+FC_DRAW_PACKET_BYTES);
            }
            projectsvc_store8(slot+4,0x5b);
            projectsvc_store8(slot+6,3);
            projectsvc_store(slot+24,shade);
            projectsvc_store(slot+32,255);
            projectsvc_store(slot+28,255);
            projectsvc_store8(slot+5,7);
            uint32_t rim=second?b:a;
            if (second) projectsvc_store(slot+44,joint);
            projectsvc_store(slot+40,MEM32(center));
            if (second) projectsvc_store(slot+48,projectsvc_word(rim));
            else {
                projectsvc_store(slot+44,projectsvc_word(rim));
                projectsvc_store(slot+48,joint);
            }
            int16_t edge=(int16_t)projectsvc_half(rim+4);
            g_ecx=fc_projection_shadow_key((int16_t)MEM16(center+4),edge,depth);
            projectsvc_store(slot,g_ecx);
        }
        g_eax=--MEM32(s+64);
    }
}

void fc_guest_castshade(void) {
    uint32_t sp=g_esp,s=sp-184;
    fc_frame_save(s+16);
    g_edi=MEM32(sp+4);
    uint32_t flags=projectsvc_byte(g_edi+74);
    player_flags(FK_NARROW(FK_TEST,24),flags<<24,32u<<24,0);
    uint32_t query=flags&32?s+120:0;
    g_eax=g_edi+40;
    PROJECTSVC_INVOKE(s,0x427986,FC_ENTRY(fc_guest_floorquery),g_eax,0,0,query);
    uint32_t y=projectsvc_word(g_edi+44);
    MEM32(s+60)=g_eax;
    MEM32(s+16)=g_ecx=fc_shift_signed(y-g_eax,4);
    g_eax=fc_frame_low16(g_eax,g_ecx);
    if ((int16_t)g_eax>=-16) {
        g_ecx=projectsvc_word(0x511f90);
        uint32_t half=fc_shift_signed((uint32_t)(int16_t)g_eax,1);
        unsigned high=(int32_t)g_ecx>0;
        uint32_t intensity=high?96:64;
        uint32_t fade=fc_shift_signed(half*intensity,11);
        g_eax=high?half:fade;
        if (high) g_edx=fade;
        g_esi=intensity-fade;
        if ((int32_t)g_esi>=0) {
            shade_points(s);
            if (g_eax==192) {
#ifdef FC_DESKTOP_PLAYER
                fc_shadow_cast(s,g_esi);
#endif
                shade_packets(s);
            }
        }
    }
    fc_frame_return(s+16);
    player_add(sp-168,168);
    g_esp=sp+4;
}

static int beam_project(uint32_t s) {
    uint32_t points=s+28,desc=g_edi=MEM32(s+56);
    MEM8(s+19)=(projectsvc_word(desc+24)&5)==4;
    uint32_t camera=projectsvc_word(PC_VIEW);
    uint32_t start=MEM32(s+48);
    uint32_t x=projectsvc_word(start);
    uint32_t ox=projectsvc_word(camera+124);
    MEM16(points)=fc_shift_signed(x-ox,4);
    uint32_t y=projectsvc_word(start+4);
    uint32_t oy=projectsvc_word(camera+128);
    uint32_t z=projectsvc_word(start+8);
    MEM16(points+2)=fc_shift_signed(y-oy,4);
    MEM16(points+4)=fc_shift_signed(z-projectsvc_word(camera+132),4);
    uint32_t end=MEM32(s+52);
    g_ebx=projectsvc_word(camera+124);
    MEM16(points+8)=fc_shift_signed(projectsvc_word(end)-g_ebx,4);
    y=projectsvc_word(end+4);
    g_ebp=projectsvc_word(camera+128);
    z=projectsvc_word(end+8);
    MEM16(points+10)=fc_shift_signed(y-g_ebp,4);
    g_esi=projectsvc_word(camera+132);
    z-=g_esi;
    uint32_t shifted=fc_shift_signed(z,4);
    MEM16(points+12)=shifted;
    player_shift(shifted,(z>>3)&1);
    g_eax=camera+40;
    g_ecx=g_edx=points;
    PROJECTSVC_INVOKE(s,0x42754b,FC_ENTRY(fc_guest_model_vector),g_eax,points,points,2);
    g_edx=s+48;
    g_eax=points;
    PROJECTSVC_INVOKE(s,0x42755f,FC_ENTRY(fc_guest_projectpoints),points,g_edx,2);
    g_eax=fc_frame_low16(g_eax,MEM16(s+48));
    g_ecx=fc_frame_low8(g_ecx,g_eax|(g_eax>>8));
    return !(g_ecx&1);
}

static void beam_widths(uint32_t s) {
    uint32_t first=projectsvc_word(g_edi+8);
    int16_t near=(int16_t)MEM16(s+32),far=(int16_t)MEM16(s+40);
    MEM32(s+24)=fc_shift_signed((uint32_t)(near+far),1)-200;
    MEM32(s+52)=fc_projection_radius(first,near);
    MEM32(s+20)=fc_projection_radius(projectsvc_word(g_edi+12),far);
    uint32_t x=(int16_t)MEM16(s+38)-(int16_t)MEM16(s+30);
    uint32_t y=(int16_t)MEM16(s+28)-(int16_t)MEM16(s+36);
    FcApproximation distance=fc_distance2(x,y);
    uint32_t length=distance.major+distance.correction;
    FcBeamOffset left=fc_projection_beam(MEM32(s+52),x,y,length);
    FcBeamOffset right=fc_projection_beam(MEM32(s+20),x,y,length);
    g_esi=left.x;
    g_ebx=left.y;
    g_edx=right.x;
    g_edi=right.y;
    uint32_t desc=MEM32(s+56);
    MEM32(s+20)=projectsvc_word(desc+4);
    MEM32(s+52)=projectsvc_word(desc)&0xffffff00u;
}

static int beam_visible(uint32_t packet) {
    for (unsigned i=0;i<4;i++) {
        uint32_t corner=packet+FC_DRAW_XY+4*i;
        if ((int16_t)projectsvc_half(corner)<640 &&
            (int16_t)projectsvc_half(corner+2)<480) return 1;
    }
    return 0;
}

static void beam_left_side(uint32_t s) {
    g_eax=projectsvc_word(FC_DRAW_CURSOR);
    projectsvc_store(FC_DRAW_CURSOR,g_eax+FC_DRAW_PACKET_BYTES);
    uint32_t x=MEM16(s+28),y=MEM16(s+30),u=MEM16(s+36),v=MEM16(s+38);
    unsigned split=MEM8(s+19);
    projectsvc_store16(g_eax+40,split?x:x+g_esi);
    projectsvc_store16(g_eax+42,split?y:y+g_ebx);
    projectsvc_store16(g_eax+44,x-g_esi);
    projectsvc_store16(g_eax+46,y-g_ebx);
    projectsvc_store16(g_eax+48,u-g_edx);
    projectsvc_store16(g_eax+50,v-g_edi);
    projectsvc_store16(g_eax+52,split?u:u+g_edx);
    g_ecx=split?v:v+g_edi;
}

/* The second strip shares the two endpoints. The PC evaluates the
   first X before publishing the last Y and uses the latter in place. */
static int beam_right_side(uint32_t s) {
    g_eax=g_ecx;
    projectsvc_store(FC_DRAW_CURSOR,g_eax+FC_DRAW_PACKET_BYTES);
    uint32_t x=MEM16(s+28),y=MEM16(s+30),u=MEM16(s+36),v=MEM16(s+38);
    projectsvc_store16(g_eax+40,x);
    projectsvc_store16(g_eax+42,y);
    projectsvc_store16(g_eax+44,u);
    projectsvc_store16(g_eax+46,v);
    projectsvc_store16(g_eax+48,u+g_edx);
    projectsvc_store16(g_eax+50,v+g_edi);
    projectsvc_store16(g_eax+52,x+g_esi);
    uint32_t first=projectsvc_half(g_eax+40);
    projectsvc_store16(g_eax+54,y+g_ebx);
    for (unsigned i=0;i<4;i++) {
        uint32_t corner=g_eax+40+4*i;
        uint32_t column=i?projectsvc_half(corner):first;
        if ((int16_t)column>=(int16_t)g_ebp) continue;
        uint32_t row=i==3?y+g_ebx:projectsvc_half(corner+2);
        if ((int16_t)row<480) return 1;
    }
    return 0;
}

static uint32_t beam_image(uint32_t desc) {
    return projectsvc_word(fc_draw_sheet_slot(projectsvc_byte(desc+20)));
}

static void beam_texture(uint32_t packet,uint32_t desc) {
    if (!(projectsvc_byte(desc+24)&1)) {
        projectsvc_store8(packet+FC_DRAW_FORMAT,7);
        return;
    }
    projectsvc_store(packet+FC_DRAW_PALETTE,projectsvc_word(beam_image(desc)+48)+0x4000);
    projectsvc_store8(packet+FC_DRAW_FORMAT,(projectsvc_word(beam_image(desc)+36)>>16)&15);
    projectsvc_store(packet+FC_DRAW_PIXELS,projectsvc_word(beam_image(desc)+40));
    projectsvc_store8(packet+FC_DRAW_SLOT,projectsvc_byte(desc+20));
    static const unsigned offsets[][3]={{16,14,8},{18,12,10},{19,11,9},{17,15,13}};
    for (unsigned i=0;i<4;i++) {
        uint32_t value=projectsvc_byte(desc+offsets[i][0]);
        projectsvc_store8(packet+offsets[i][1],value);
        projectsvc_store8(packet+offsets[i][2],value);
    }
}

enum beam_stage { BEAM_START, BEAM_CORNER, BEAM_COLOURS, BEAM_SURFACE,
                  BEAM_DEPTH, BEAM_TEST, BEAM_OTHER };

static void beam_strip(uint32_t s,enum beam_stage step) {
#if defined(FC_DESKTOP_PLAYER) && FC_MUZZLE_DIAGNOSTICS
    uint32_t before=MEM32(FC_DRAW_CURSOR);
    unsigned serial=step==BEAM_START?fc_muzzle_begin(MEM32(s+48),MEM32(s+52),MEM32(s+56)):0;
#endif
    switch (step) {
    case BEAM_CORNER: goto corner;
    case BEAM_COLOURS: goto colours;
    case BEAM_SURFACE: goto surface;
    case BEAM_DEPTH: goto depth;
    case BEAM_TEST: goto test;
    case BEAM_OTHER: goto other;
    case BEAM_START: break;
    }
    fc_frame_save(s+16);
    if (!beam_project(s)) goto done;
    beam_widths(s);
    beam_left_side(s);
corner:
    g_ebp=640;
    projectsvc_store16(g_eax+54,g_ecx);
#ifdef FC_DESKTOP_PLAYER
#if FC_MUZZLE_DIAGNOSTICS
    fc_muzzle_corners(serial,g_eax);
#endif
#if FC_MUZZLE_POLICY != 0
    if (fc_muzzle_target(MEM32(s+56))) {
        if (!fc_muzzle_viewport(g_eax)) goto reject;
    } else
#endif
#endif
    if (!beam_visible(g_eax)) goto reject;
    g_ebp=MEM32(s+56);
    {
        uint32_t flags=projectsvc_word(g_ebp+24);
        projectsvc_store8(g_eax+4,(flags&1)?((flags&2)?0xdc:0x8c):0x5c);
    }
colours:
    projectsvc_store(g_eax+24,MEM32(s+52));
    projectsvc_store(g_eax+36,MEM32(s+20));
    projectsvc_store8(g_eax+6,(projectsvc_word(g_ebp+24)&2)?2:1);
    if (MEM8(s+19)) {
        projectsvc_store(g_eax+32,0);
        projectsvc_store(g_eax+28,0);
    } else {
        projectsvc_store(g_eax+28,MEM32(s+52));
        projectsvc_store(g_eax+32,MEM32(s+20));
    }
surface:
    beam_texture(g_eax,MEM32(s+56));
depth:
    projectsvc_store(g_eax,(uint32_t)(int16_t)MEM16(s+24));
#ifdef FC_DESKTOP_PLAYER
    fc_muzzle_gain(g_eax,MEM32(s+56));
#endif
    g_ecx=projectsvc_word(FC_DRAW_CURSOR);
    g_ebp=640;
    goto test;
reject:
    g_ecx=projectsvc_word(FC_DRAW_CURSOR)-FC_DRAW_PACKET_BYTES;
    projectsvc_store(FC_DRAW_CURSOR,g_ecx);
test:
    g_eax=fc_frame_low8(g_eax,MEM8(s+19));
    if (!(uint8_t)g_eax) goto done;
other:
    /* The original retries this half with the exact same corners on
       rejection. Bounded synthetic tests cover the non-returning branch. */
    while (!beam_right_side(s)) g_ecx=projectsvc_word(FC_DRAW_CURSOR)-FC_DRAW_PACKET_BYTES;
    projectsvc_store8(g_eax+4,0x5c);
    g_ecx=projectsvc_word(MEM32(s+56)+24);
    projectsvc_store(g_eax+24,MEM32(s+52));
    projectsvc_store8(g_eax+5,7);
    g_edx=(uint32_t)(int16_t)MEM16(s+24);
    projectsvc_store(g_eax,g_edx);
    projectsvc_store8(g_eax+6,(g_ecx&2)?2:1);
    projectsvc_store(g_eax+28,MEM32(s+20));
    g_ecx=0;
    projectsvc_store(g_eax+36,0);
    projectsvc_store(g_eax+32,0);
done:
#if defined(FC_DESKTOP_PLAYER) && FC_MUZZLE_DIAGNOSTICS
    fc_muzzle_end(serial,before);
#endif
    fc_frame_return(s+16);
    player_add(s+16,28);
    g_esp=s+48;
}

void fc_guest_beamstrip(void) { beam_strip(g_esp-44,BEAM_START); }
void fc_guest_resume_beamstrip_0(void) { beam_strip(g_esp,BEAM_CORNER); }
void fc_guest_resume_beamstrip_1(void) { beam_strip(g_esp,BEAM_COLOURS); }
void fc_guest_resume_beamstrip_2(void) { beam_strip(g_esp,BEAM_SURFACE); }
void fc_guest_resume_beamstrip_3(void) { beam_strip(g_esp,BEAM_DEPTH); }
void fc_guest_resume_beamstrip_4(void) { beam_strip(g_esp,BEAM_TEST); }
void fc_guest_resume_beamstrip_5(void) { beam_strip(g_esp,BEAM_OTHER); }

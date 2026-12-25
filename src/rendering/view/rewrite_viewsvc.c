/* PC camera and terrain bindings. Guest stack slots and child handoffs
   are visible to other actors, the renderer and the private diagnostics. */
#include "core/play_session.h"
#include "native_viewsvc.h"
#include "native_projection.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "rewrite_terrain_packet.h"
#include "rewrite_view_layout.h"
#include "rewrite_viewsvc_frame.h"
#ifdef FC_DESKTOP_PLAYER
#include "rendering/opengl/wide.h"
#include "rendering/opengl/shadow.h"
#endif

static inline uint32_t view_step(uint32_t v,uint32_t amount) {
    return fc_shift_signed(v*amount,8);
}

void fc_guest_frustumsphere(void) {
    uint32_t sp=g_esp,point=MEM32(sp+4),radius=MEM32(sp+8);
    MEM32(sp-4)=g_esi;
    MEM32(sp-8)=g_edi;
    FcDepthTest z=fc_test_depth(FC_WORLD_VOLUME,viewsvc_word(point+8),radius);
    g_edx=z.depth;
    g_ecx=z.distance;
    if (z.visible) {
        unsigned split=viewsvc_byte(PC_SPLIT);
        g_ecx=fc_view_side_limit(g_edx,radius,split);
        uint32_t side=fc_frustum_side(FC_WORLD_VOLUME,split,viewsvc_word(point));
#ifdef FC_DESKTOP_PLAYER
        side=fc_wide_horizontal(side);
#endif
        if (fc_inside_plane(side,g_ecx)) {
            uint32_t height=fc_frustum_height(FC_WORLD_VOLUME,viewsvc_word(point+4));
            g_ecx=fc_view_height_limit(g_edx,radius);
            g_edx*=15;
            player_sub(height,g_ecx);
            g_eax=fc_inside_plane(height,g_ecx);
            g_esp=sp+4;
            return;
        }
    }
    player_test(0);
    g_eax=0;
    g_esp=sp+4;
}

void fc_guest_quartermask(void) {
    uint32_t sp=g_esp,local=sp-12;
    fc_frame_save(local);
    uint32_t origin=MEM32(sp+4),basis=MEM32(sp+8),scaled=MEM32(sp+12),bounds=MEM32(sp+16);
    g_esi=basis;
    uint32_t ax=viewsvc_word(basis);
    uint32_t zx=viewsvc_word(basis+24);
    uint32_t zy=viewsvc_word(basis+28);
    g_edi=viewsvc_word(origin)+fc_shift_signed(ax+zx,1);
    uint32_t oy=viewsvc_word(origin+4);
    g_ebx=oy+fc_shift_signed(viewsvc_word(basis+4)+zy,1);
    uint32_t az=viewsvc_word(basis+8);
    uint32_t zz=viewsvc_word(basis+32);
    g_ebp=viewsvc_word(origin+8)+fc_shift_signed(az+zz,1);
    /* Clockwise sampling order differs from storage order. The fourth
       sample steps back by one column while applying the height. */
    static const uint32_t sites[]={0x4530f7,0x453161,0x4531d1,0x453242};
    static const unsigned quarter[]={1,2,4,3};
    for (unsigned i=0;i<4;i++) {
        unsigned q=quarter[i];
        if (q==2) {
            g_ebp+=viewsvc_word(basis+32);
            g_edi+=viewsvc_word(basis+24);
            g_ebx+=viewsvc_word(basis+28);
        } else if (q==4) {
            g_edi+=viewsvc_word(basis);
            g_ebx+=viewsvc_word(basis+4);
            g_ebp+=viewsvc_word(basis+8);
        }
        uint32_t entry=bounds+4*q;
        uint32_t h=fc_shift_signed(viewsvc_i16(entry+2),4);
        uint32_t x=g_edi+view_step(viewsvc_word(scaled+12),h);
        if (q==3) {
            g_edi=viewsvc_word(basis+24);
            x-=g_edi;
            g_edi=viewsvc_word(basis+28);
        }
        MEM32(local)=x;
        uint32_t y=g_ebx+view_step(viewsvc_word(scaled+16),h);
        uint32_t z=g_ebp+view_step(viewsvc_word(scaled+20),h);
        MEM32(local+4)=q==3?y-g_edi:y;
        if (q==3) z-=viewsvc_word(basis+32);
        g_edx=bounds;
        MEM32(local+8)=z;
        g_ecx=local;
        uint32_t radius=viewsvc_i16(entry);
        g_eax=radius<<4;
        player_shift(g_eax,(radius>>28)&1);
        VIEWSVC_INVOKE(local-16,sites[i],FC_ENTRY(fc_guest_frustumsphere),g_ecx,g_eax);
        if (i==0) MEM32(sp+8)=g_eax<<q;
        else if (i<3) MEM32(sp+8)|=g_eax<<q;
        else g_edx=g_eax<<q;
    }
    g_eax=MEM32(sp+8)|g_edx;
    fc_frame_return(local);
    player_add(local,12);
    g_esp=sp+4;
}

/* The two restart points share the same 60-byte frame. A section is
   rejected by its bounding sphere, then by a two-level visibility mask. */
static void view_section_mask(unsigned resume) {
    uint32_t f=resume?g_esp:g_esp-60;
    uint32_t source=f+24,row=f+36,center=f+48;
    if (resume==1) goto next_row;
    if (resume==2) goto next_column;
    fc_frame_save(f+16);
    uint32_t origin=MEM32(f+68);
    g_ebp=MEM32(f+72);
    uint32_t x=viewsvc_word(origin);
    uint32_t zx=viewsvc_word(g_ebp+24);
    uint32_t ax=viewsvc_word(g_ebp);
    uint32_t y=viewsvc_word(origin+4);
    uint32_t z=viewsvc_word(origin+8);
    MEM32(source)=x;
    MEM32(source+4)=y;
    MEM32(source+8)=z;
    y+=viewsvc_word(g_ebp+4);
    y+=viewsvc_word(g_ebp+28);
    z+=viewsvc_word(g_ebp+8);
    z+=viewsvc_word(g_ebp+32);
    g_edi=MEM32(f+76);
    g_esi=MEM32(f+64)+0x374;
    MEM32(f+20)=g_esi;
    uint32_t axis=viewsvc_word(g_edi+12);
    uint32_t height=fc_shift_signed(viewsvc_i16(g_esi+2),4);
    g_ebx=view_step(axis,height);
    MEM32(center)=x+ax+zx+g_ebx;
    MEM32(center+4)=y+view_step(viewsvc_word(g_edi+16),height);
    g_ecx=view_step(viewsvc_word(g_edi+20),height);
    MEM32(center+8)=z+g_ecx;
    uint32_t radius=viewsvc_i16(g_esi);
    g_edx=radius<<4;
    g_eax=center;
    player_shift(g_edx,(radius>>28)&1);
    VIEWSVC_INVOKE(f,0x452e7b,FC_ENTRY(fc_guest_frustumsphere),g_eax,g_edx);
    g_ebx=g_eax;
    if (!g_ebx) goto finish;
    g_ecx=source;
    player_test(g_ebx);
    VIEWSVC_INVOKE(f,0x452e95,FC_ENTRY(fc_guest_quartermask),source,g_ebp,g_edi,g_esi);
    g_ebx|=g_eax;
    MEM32(f+72)=0;
    MEM32(f+16)=g_ecx=g_eax=1;
next_row:
    for (unsigned i=0;i<12;i+=4) MEM32(row+i)=MEM32(source+i);
    g_edi=g_esi+(g_ecx<<4);
    MEM32(f+64)=0;
    MEM32(f+68)=4*g_ecx;
next_column:
    g_esi=g_eax<<(g_ecx&31);
    if (g_esi&g_ebx) {
        g_eax=MEM32(f+76);
        g_ecx=MEM32(f+80);
        g_edx=row;
        player_flags(FK_TEST,g_esi,g_ebx,0);
        VIEWSVC_INVOKE(f,0x452efc,FC_ENTRY(fc_guest_quartermask),row,g_ecx,g_eax,g_edi);
        g_ebx=fc_view_quarter_result(g_ebx,MEM32(f+68)/4,g_eax);
    }
    g_ecx=++MEM32(f+16);
    g_edi+=16;
    g_esi=MEM32(f+68)+4;
    MEM32(f+68)=g_esi;
    g_edx=MEM32(f+64);
    g_eax=1;
    if (g_edx!=1) {
        for (unsigned i=0;i<12;i+=4) MEM32(row+i)+=viewsvc_word(g_ebp+24+i);
        ++MEM32(f+64);
        goto next_column;
    }
    if (MEM32(f+72)!=1) {
        for (unsigned i=0;i<12;i+=4) MEM32(source+i)+=viewsvc_word(g_ebp+i);
        ++MEM32(f+72);
        g_esi=MEM32(f+20);
        goto next_row;
    }
    if (!(g_ebx&30)) g_ebx=0;
finish:
    g_eax=g_ebx;
    fc_frame_return(f+16);
    player_add(f+16,44);
    g_esp=f+64;
}
void fc_guest_viewmasks(void) { view_section_mask(0); }
void fc_guest_resume_viewmasks_0(void) { view_section_mask(1); }
void fc_guest_resume_viewmasks_1(void) { view_section_mask(2); }

void fc_guest_viewscene(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_session_map(0);
#endif
    uint32_t sp=g_esp,f=sp-16;
    fc_frame_save(sp);
    g_eax=MEM32(sp+8);
    g_ecx=viewsvc_word(g_eax+0xac);
    g_edx=viewsvc_i8(g_ecx+0xac);
    VIEWSVC_INVOKE(f,0x453276,FC_ENTRY(fc_guest_viewselect),g_edx);
    g_esi=MEM32(sp+4);
    g_ecx=MEM32(sp+12);
    g_edi=viewsvc_byte(PC_VIEW_ORIGINS+2*g_esi);
    g_ebx=viewsvc_byte(PC_VIEW_ORIGINS+2*g_esi+1);
    player_test(0);
    g_eax=125*g_esi;
    g_ebp=PC_VIEW_FIELDS+PC_VIEW_STRIDE*g_esi;
    VIEWSVC_INVOKE(f,0x4532ae,FC_ENTRY(fc_guest_terrainview),g_edi,g_ebx,g_ebp,g_ecx);
    VIEWSVC_INVOKE(f,0x4532b9,FC_ENTRY(fc_guest_spritegrid),g_edi,g_ebx,g_ebp);
    VIEWSVC_INVOKE(f,0x4532c4,FC_ENTRY(fc_guest_propupdate),g_edi,g_ebx,g_ebp);
    VIEWSVC_INVOKE(f,0x4532cd,FC_ENTRY(fc_guest_viewactors),g_esi);
    VIEWSVC_INVOKE(f,0x4532d6,FC_ENTRY(fc_guest_effectrender),g_esi);
    fc_frame_return(sp);
}

static inline void view_next_actor(void) {
    player_flags(FK_DEC,g_edi,1,g_esi+4<g_esi);
    g_esi+=4;
    --g_edi;
}

void fc_guest_viewactors(void) {
    uint32_t sp=g_esp,f=sp-12;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    g_ebx=MEM32(sp+4);
    uint32_t offset=4*g_ebx;
    g_edi=viewsvc_word(PC_VIEW_COUNTS+offset);
    g_esi=viewsvc_word(PC_VIEW_LISTS+offset);
    player_test(g_edi);
    while ((int32_t)g_edi>0) {
        g_eax=viewsvc_word(g_esi);
        MEM32(f-4)=0;
        MEM32(f-8)=0;
        MEM32(f-12)=g_eax;
        MEM32(f-16)=3;
        viewsvc_callback(0x453312,g_eax+4,f-20,4);
        view_next_actor();
    }
    /* A draw method can change the list. Read both fields again
       before the shadow pass, even when the first list was empty. */
    g_eax=viewsvc_word(PC_VIEW_COUNTS+offset);
    g_esi=viewsvc_word(PC_VIEW_LISTS+offset);
    player_test(g_eax);
    if ((int32_t)g_eax>0) {
        g_edi=g_eax;
        g_ebx=fc_frame_low8(g_ebx,32);
        do {
            g_eax=viewsvc_word(g_esi);
            if (!(viewsvc_byte(g_eax+36)&32) && (viewsvc_byte(g_eax+114)&16)) {
                player_add(g_eax,40);
                g_eax+=40;
                VIEWSVC_INVOKE(f,0x453345,FC_ENTRY(fc_guest_castshade),g_eax);
            }
            view_next_actor();
        } while (g_edi);
    }
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_prepareview(void) {
    uint32_t sp=g_esp,f=sp-20;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    MEM32(sp-8)=g_ecx;
    MEM32(sp-12)=g_ebx;
    MEM32(sp-16)=g_esi;
    g_esi=viewsvc_word(sp+8);
    MEM32(sp-20)=g_edi;
    g_eax=viewsvc_word(g_esi+172);
    g_ecx=viewsvc_i8(g_eax+172);
    VIEWSVC_INVOKE(f,0x452898,FC_ENTRY(fc_guest_viewselect),g_ecx);
    uint32_t actor_y=viewsvc_word(g_esi+84);
    uint32_t camera=viewsvc_word(PC_VIEW);
    uint32_t camera_y=viewsvc_word(camera+128);
    uint32_t pitch=viewsvc_word(camera+116);
    FcViewRay ray=fc_view_ray(camera_y,actor_y,pitch);
    viewsvc_store(sp-8,ray.distance);
    viewsvc_store(sp+8,ray.reciprocal);
    uint32_t distance=viewsvc_word(sp-8);
    distance=fc_fixed_product(distance,viewsvc_word(sp+8));
    camera=viewsvc_word(PC_VIEW);
    viewsvc_store(sp+8,ray.negative?0u-distance:distance);
    viewsvc_store(sp-8,viewsvc_word(camera+120));
    distance=viewsvc_word(sp+8);
    uint32_t offset=fc_fixed_product(viewsvc_word(sp-8),distance);
    camera=viewsvc_word(PC_VIEW);
    g_esi=viewsvc_word(sp+4);
    uint32_t center=PC_VIEW_CENTERS+8*g_esi;
    viewsvc_store(center,viewsvc_word(camera+132)-offset);
    viewsvc_store(sp+4,viewsvc_word(camera+112));
    distance=viewsvc_word(sp+8);
    offset=fc_fixed_product(viewsvc_word(sp+4),distance);
    camera=viewsvc_word(PC_VIEW);
    uint32_t basis=viewsvc_word(sp+12);
    uint32_t x=viewsvc_word(camera+124)-offset;
    viewsvc_store(center+4,x);
    uint32_t z=viewsvc_word(center);
    g_ecx=fc_shift_signed(x,17)-2;
    g_eax=125*g_esi;
    g_edx=PC_VIEW_FIELDS+PC_VIEW_STRIDE*g_esi;
    player_sub(fc_shift_signed(z,17),2);
    g_ebx=fc_shift_signed(z,17)-2;
    viewsvc_store(sp+8,g_ecx);
    g_edi=actor_y;
    VIEWSVC_INVOKE(f,0x4529f7,FC_ENTRY(fc_guest_viewtable),g_ebx,g_ecx,g_edx,basis);
    g_eax=fc_frame_low8(g_eax,viewsvc_byte(sp+8));
    viewsvc_store8(PC_VIEW_ORIGINS+2*g_esi,g_ebx);
    viewsvc_store8(PC_VIEW_ORIGINS+2*g_esi+1,g_eax);
    g_edi=MEM32(sp-20);
    g_esi=MEM32(sp-16);
    g_ebx=MEM32(sp-12);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

/* The visible grid contains five rows of five 20-byte records in each
   view. Publish both basis scales before looking up section visibility. */
static void view_table_axes(uint32_t f,uint32_t matrix) {
    uint32_t basis=f+72;
    for (unsigned i=0;i<36;i+=4) viewsvc_store(basis+i,viewsvc_word(matrix+i));
    g_esi=matrix+36;
    g_edi=basis+36;
    g_eax=f+48;
    g_ecx=basis;
    g_edx=f+60;
    VIEWSVC_INVOKE(f,0x452a81,FC_ENTRY(fc_guest_transform_one),basis,f+48,f+60);
    uint32_t out=MEM32(f+160);
    for (unsigned i=0;i<36;i+=4) viewsvc_store(out+i,viewsvc_word(basis+i));
    const unsigned order[6]={8,28,0,4,24,32};
    uint32_t scaled[6];
    for (unsigned i=0;i<6;i++) scaled[i]=fc_shift_signed(viewsvc_word(out+order[i]),3);
    for (unsigned i=0;i<6;i++) {
        viewsvc_store(out+order[i],scaled[i]);
        MEM32(basis+order[i])&=~7u;
    }
    for (unsigned i=0;i<36;i+=4) viewsvc_store(f+108+i,viewsvc_word(basis+i));
    for (unsigned i=0;i<36;i+=4) MEM32(f+108+i)=fc_shift_signed(MEM32(f+108+i),1);
}

static uint32_t view_table_section(uint32_t row,uint32_t col) {
    uint32_t grid=viewsvc_word(PC_TERRAIN_GRID);
    uint32_t width=viewsvc_word(grid+PC_TERRAIN_WIDTH);
    uint32_t offset=pc_terrain_cell_offset(row,col,width);
    grid=viewsvc_word(PC_TERRAIN_GRID);
    uint32_t descriptor=viewsvc_word(grid+offset);
    uint32_t sections=viewsvc_word(PC_TERRAIN_SECTIONS);
    return viewsvc_word(sections+pc_terrain_section_offset(descriptor));
}

void fc_guest_viewtable(void) {
    uint32_t sp=g_esp,f=sp-144;
    uint32_t camera=viewsvc_word(PC_VIEW);
    uint32_t x=MEM32(sp+8)<<17;
    uint32_t cx=viewsvc_word(camera+124);
    fc_frame_save(sp-128);
    MEM32(f+48)=x-cx;
    MEM32(f+52)=0u-viewsvc_word(camera+128);
    uint32_t cz=viewsvc_word(camera+132);
    uint32_t z=MEM32(sp+4)<<17;
    player_sub(z,cz);
    MEM32(f+56)=z-cz;
    view_table_axes(f,camera+40);
    for (uint32_t row=0;row<FC_VIEW_TILES;row++) {
        MEM32(f+16)=row;
        uint32_t cell=MEM32(f+156)+8;
        MEM32(f+20)=cell;
        MEM32(f+32)=MEM32(f+152)+row;
        for (uint32_t col=0;col<FC_VIEW_TILES;col++) {
            MEM32(f+24)=col;
            uint32_t section=view_table_section(MEM32(f+32),MEM32(f+148)+col);
            MEM32(f+28)=section;
            g_esi=2*col;
            g_ebp=MEM32(f+104)*g_esi;
            g_edi=MEM32(f+64)+MEM32(f+100)*g_esi;
            uint32_t rise=MEM32(f+76)*(2*row);
            player_add(rise,g_edi);
            g_ebx=rise+g_edi;
            MEM32(f+36)=MEM32(f+60)+MEM32(f+96)*g_esi+MEM32(f+72)*(2*row);
            MEM32(f+40)=g_ebx;
            MEM32(f+44)=MEM32(f+68)+g_ebp+MEM32(f+80)*(2*row);
            g_eax=f+72;
            g_ecx=f+36;
            g_edx=section;
            VIEWSVC_INVOKE(f,0x452c96,FC_ENTRY(fc_guest_viewmasks),section,f+36,f+72,MEM32(f+160),f+108);
            uint32_t out=MEM32(f+156);
            viewsvc_store(out,0);
            if (g_eax&1) {
                uint32_t mask=fc_view_tile_mask(g_eax);
                viewsvc_store(out,mask);
                g_eax=cell;
                viewsvc_store(cell-4,MEM32(f+28));
                for (unsigned i=0;i<12;i+=4) viewsvc_store(cell+i,MEM32(f+36+i));
            }
            cell+=PC_VIEW_TILE_BYTES;
            MEM32(f+156)=out+PC_VIEW_TILE_BYTES;
            MEM32(f+20)=cell;
            MEM32(f+24)=col+1;
        }
    }
    MEM32(f+16)=5;
    g_ecx=g_edx=5;
    fc_frame_return(f+16);
    player_add(f+16,128);
    g_esp=sp+4;
}

void fc_guest_projectpoint(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    MEM32(sp-8)=g_ebx;
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_edi;
    uint32_t depth=viewsvc_word(sp+16);
    uint32_t dest=viewsvc_word(sp+4);
    uint32_t scale=fc_view_project_scale(depth);
    viewsvc_store16(dest+PC_POINT_Z,fc_shift_signed(depth,4));
    viewsvc_store(sp+16,scale);
    unsigned split=viewsvc_byte(PC_SPLIT);
    uint32_t center=fc_projection_center(split);
    uint32_t x=viewsvc_word(sp+8);
    g_ecx=fc_project_component(FC_PROJECT_X,center,x,viewsvc_word(sp+16));
    uint32_t y=viewsvc_word(sp+12);
    g_edx=fc_project_component(FC_PROJECT_Y,center,y,viewsvc_word(sp+16));
    viewsvc_store16(dest,g_ecx);
    viewsvc_store16(dest+PC_POINT_Y,g_edx);
    uint32_t margin=0;
#ifdef FC_DESKTOP_PLAYER
    margin=fc_wide_margin();
#endif
    uint32_t column=fc_view_column_mask(g_ecx,center,margin);
    uint32_t row=fc_view_row_mask(g_edx);
    player_flags(FK_NARROW(FK_TEST,24),row<<24,column<<24,0);
    g_eax=column&row;
    viewsvc_store8(dest+PC_POINT_MASK,g_eax);
    g_esp=sp+4;
}

/* The tile has 17 x 17 corners with three signed heights per corner.
   The caller sees the two stream cursors and scratch words. In particular,
   the output and origin arguments become the left edge and columns left. */
enum {
    TR_RUN=16, TR_ROW=20, TR_HEIGHTS_LEFT=24, TR_RUN_LEFT=28, TR_MASK=32,
    TR_STEP_X=36, TR_STEP_Y=40, TR_STEP_Z=44, TR_ROW_BITS=48,
    TR_VERTICAL_Z=52, TR_VERTICAL_Y=56, TR_VERTICAL_X=60,
    TR_ROW_X=64, TR_ROW_Y=68, TR_ROW_Z=72,
    TR_SAMPLES=80, TR_OUTPUT=84, TR_ORIGIN=88, TR_VISIBLE=92, TR_BASIS=96,
    TR_LEFT_EDGE=TR_OUTPUT, TR_COLUMNS_LEFT=TR_ORIGIN,
    TR_CORNER_BYTES=FC_TERRAIN_HEIGHTS*PC_POINT_BYTES
};
enum TerrainEntry {
    TR_FIRST_ROW, TR_NEXT_ROW, TR_NEXT_GROUP, TR_SELECT_RUN, TR_READ_RUN,
    TR_FIRST_HEIGHT, TR_READ_HEIGHT, TR_SEND_POINT, TR_AFTER_HEIGHT, TR_ADVANCE_ROW
};

static void start_terrain_tile(uint32_t f) {
    fc_frame_save(f+16);
    uint32_t origin=MEM32(f+TR_ORIGIN),basis=MEM32(f+TR_BASIS);
    g_esi=MEM32(f+TR_OUTPUT);
    MEM32(f+TR_ROW_X)=viewsvc_word(origin);
    MEM32(f+TR_ROW_Y)=viewsvc_word(origin+4);
    MEM32(f+TR_SAMPLES)+=12;
    MEM32(f+TR_ROW_Z)=viewsvc_word(origin+8);
    MEM32(f+TR_VERTICAL_X)=viewsvc_word(basis+12);
    MEM32(f+TR_VERTICAL_Y)=viewsvc_word(basis+16);
    MEM32(f+TR_VERTICAL_Z)=viewsvc_word(basis+20);
    MEM32(f+TR_STEP_Y)=viewsvc_word(basis+28);
    MEM32(f+TR_STEP_X)=viewsvc_word(basis+24);
    MEM32(f+TR_STEP_Z)=viewsvc_word(basis+32);
    g_edx=MEM32(f+TR_ROW)=0;
}

/* Consume one height and mark its point invalid first. Only a successful
   projection can replace that mask. A missing sample or a point behind
   the near plane leaves the previous coordinates untouched. */
static inline int terrain_sample(uint32_t f) {
    g_eax=MEM32(f+TR_SAMPLES);
    viewsvc_store8(g_esi+PC_POINT_MASK,1);
    g_ecx=viewsvc_i8(g_eax);
    MEM32(f+TR_SAMPLES)=++g_eax;
    if ((int32_t)g_ecx==INT8_MIN) return 0;
    if (g_ecx) {
        uint32_t depth=view_step(MEM32(f+TR_VERTICAL_Z),g_ecx)+g_ebx;
        if ((int32_t)depth<FC_TERRAIN_NEAR) return 0;
        MEM32(f-4)=depth;
        g_eax=view_step(MEM32(f+TR_VERTICAL_Y),g_ecx)+g_ebp;
        MEM32(f-8)=g_eax;
        g_edx=view_step(MEM32(f+TR_VERTICAL_X),g_ecx);
        player_add(g_edx,g_edi);
        g_edx+=g_edi;
        MEM32(f-12)=g_edx;
    } else {
        /* A flat corner passes EDX through unchanged. */
        if ((int32_t)g_ebx<FC_TERRAIN_NEAR) return 0;
        player_sub(g_ebx,FC_TERRAIN_NEAR);
        MEM32(f-4)=g_ebx;
        MEM32(f-8)=g_ebp;
        MEM32(f-12)=g_edi;
    }
    return 1;
}

/* The three jump targets are saved calls within a single corner.
   TR_SEND_POINT already has all three coordinates below the frame. */
static int terrain_run(uint32_t f,enum TerrainEntry entry) {
    if (entry==TR_READ_HEIGHT) goto sample;
    if (entry==TR_SEND_POINT) goto send;
    if (entry==TR_AFTER_HEIGHT) goto advance;
    do {
        MEM32(f+TR_HEIGHTS_LEFT)=FC_TERRAIN_HEIGHTS;
        do {
sample:
            if (terrain_sample(f)) {
send:
                MEM32(f-16)=g_esi;
                viewsvc_call(0x453645,FC_ENTRY(fc_guest_projectpoint),f-20,4);
            }
advance:
            g_esi+=PC_POINT_BYTES;
        } while (--MEM32(f+TR_HEIGHTS_LEFT));
        if (!--MEM32(f+TR_COLUMNS_LEFT)) return 0;
        g_ebx+=MEM32(f+TR_STEP_Z);
        g_edx=MEM32(f+TR_STEP_X);
        g_edi+=g_edx;
        g_ebp+=MEM32(f+TR_STEP_Y);
    } while ((int32_t)--MEM32(f+TR_RUN_LEFT)>0);
    return 1;
}

static void terrain_row(uint32_t f,enum TerrainEntry entry) {
    switch (entry) {
    case TR_NEXT_GROUP: g_ecx=MEM32(f+TR_MASK); break;
    case TR_SELECT_RUN: break;
    case TR_READ_RUN: goto count;
    case TR_FIRST_HEIGHT: case TR_READ_HEIGHT: case TR_SEND_POINT: case TR_AFTER_HEIGHT: goto project;
    default:
        /* A shared horizontal edge belongs to either visible row.
           Skip both streams in full when both rows are hidden. */
        g_edi=MEM32(f+TR_ROW_X);
        g_ebp=MEM32(f+TR_ROW_Y);
        g_ebx=MEM32(f+TR_ROW_Z);
        g_eax=MEM32(f+TR_ROW_BITS)=fc_terrain_row_bits(MEM32(f+TR_VISIBLE),MEM32(f+TR_ROW));
        g_ecx=g_eax|g_edx;
        if (!g_ecx) {
            MEM32(f+TR_SAMPLES)+=FC_TERRAIN_HEIGHTS*FC_TERRAIN_CORNERS;
            g_esi+=TR_CORNER_BYTES*FC_TERRAIN_CORNERS;
            return;
        }
        MEM32(f+TR_LEFT_EDGE)=0;
        MEM32(f+TR_COLUMNS_LEFT)=FC_TERRAIN_CORNERS;
        break;
    }
    FcTerrainRun run;
    for (;;) {
        /* A full block replaces the previous edge without reading it. */
        run=fc_terrain_corner_run(g_ecx,(g_ecx>>31)?0:MEM32(f+TR_LEFT_EDGE));
        MEM32(f+TR_RUN)=run.count;
        MEM32(f+TR_LEFT_EDGE)=run.right_edge;
count:
        g_edx=MEM32(f+TR_RUN);
        MEM32(f+TR_MASK)=g_ecx<<=1;
        MEM32(f+TR_RUN_LEFT)=g_edx;
        if ((int32_t)g_edx>0) {
project:
            if (!terrain_run(f,entry)) return;
            entry=TR_FIRST_HEIGHT;
            g_ecx=MEM32(f+TR_MASK);
            g_edx=MEM32(f+TR_RUN);
        }

        /* Advance past the hidden part of this block. With no more
           visible blocks the entire rest of the row can be skipped. */
        g_eax=FC_TERRAIN_GROUP-g_edx;
        if (!g_eax) continue;
        if (!g_ecx || (int32_t)g_eax>(int32_t)MEM32(f+TR_COLUMNS_LEFT))
            g_eax=MEM32(f+TR_COLUMNS_LEFT);
        MEM32(f+TR_SAMPLES)+=FC_TERRAIN_HEIGHTS*g_eax;
        MEM32(f+TR_COLUMNS_LEFT)-=g_eax;
        g_esi+=TR_CORNER_BYTES*g_eax;
        g_edx=g_eax*MEM32(f+TR_STEP_X);
        g_ecx=g_eax*MEM32(f+TR_STEP_Y);
        g_ebx+=g_eax*MEM32(f+TR_STEP_Z);
        g_edi+=g_edx;
        g_ebp+=g_ecx;
        if ((int32_t)MEM32(f+TR_COLUMNS_LEFT)<=0) return;
        g_ecx=MEM32(f+TR_MASK);
    }
}

static void view_terrain_points(enum TerrainEntry entry) {
    uint32_t f=entry==TR_FIRST_ROW?g_esp-76:g_esp+(entry==TR_SEND_POINT?12:0);
    if (entry==TR_FIRST_ROW) start_terrain_tile(f);
    for (;;) {
        if (entry==TR_NEXT_ROW) g_edx=MEM32(f+TR_ROW_BITS);
        if (entry!=TR_ADVANCE_ROW) terrain_row(f,entry);
        /* The row step is read live after all projection callbacks. */
        g_eax=MEM32(f+TR_BASIS);
        MEM32(f+TR_ROW_X)+=viewsvc_word(g_eax);
        g_ecx=viewsvc_word(g_eax+4);
        MEM32(f+TR_ROW_Y)+=g_ecx;
        g_edx=viewsvc_word(g_eax+8);
        MEM32(f+TR_ROW_Z)+=g_edx;
        g_eax=++MEM32(f+TR_ROW);
        if ((int32_t)g_eax>=FC_TERRAIN_CORNERS) break;
        entry=TR_NEXT_ROW;
    }
    fc_frame_return(f+16);
    player_add(f+16,60);
    g_esp=f+80;
}
void fc_guest_terrainpoints(void) {
#ifdef FC_DESKTOP_PLAYER
    fc_shadow_section(g_esp);
#endif
    view_terrain_points(TR_FIRST_ROW);
}
void fc_guest_resume_terrainpoints_0(void) { view_terrain_points(TR_NEXT_ROW); }
void fc_guest_resume_terrainpoints_1(void) { view_terrain_points(TR_NEXT_GROUP); }
void fc_guest_resume_terrainpoints_2(void) { view_terrain_points(TR_SELECT_RUN); }
void fc_guest_resume_terrainpoints_3(void) { view_terrain_points(TR_READ_RUN); }
void fc_guest_resume_terrainpoints_4(void) { view_terrain_points(TR_READ_RUN); }
void fc_guest_resume_terrainpoints_5(void) { view_terrain_points(TR_FIRST_HEIGHT); }
void fc_guest_resume_terrainpoints_6(void) { view_terrain_points(TR_READ_HEIGHT); }
void fc_guest_resume_terrainpoints_7(void) { view_terrain_points(TR_SEND_POINT); }
void fc_guest_resume_terrainpoints_8(void) { view_terrain_points(TR_AFTER_HEIGHT); }
void fc_guest_resume_terrainpoints_9(void) { view_terrain_points(TR_ADVANCE_ROW); }

static void view_terrain_block(uint32_t f) {
    g_esi=viewsvc_word(g_edi-4);
    g_eax=viewsvc_i8(g_esi+PC_SECTION_LIGHT_GRID);
    player_sub(g_eax,0xffffffffu);
    if (g_eax!=0xffffffffu) {
        g_ecx=viewsvc_i8(PC_LIGHT_GRID_CURRENT);
        player_sub(g_eax,g_ecx);
        if (g_eax!=g_ecx) {
            g_edx=g_eax;
            viewsvc_store8(PC_LIGHT_GRID_CURRENT,g_eax);
            g_eax=viewsvc_word(PC_LIGHT_GRIDS+4*g_edx);
            VIEWSVC_INVOKE(f,0x4533f4,FC_ENTRY(fc_guest_terrainlight),g_eax);
        }
    }
    g_ecx=viewsvc_i8(g_esi+PC_SECTION_SCROLL_U);
    VIEWSVC_INVOKE(f,0x453404,FC_ENTRY(fc_guest_uvoffset),g_ecx);
    g_edx=viewsvc_i8(g_esi+PC_SECTION_SCROLL_V);
    g_ebp=g_eax;
    VIEWSVC_INVOKE(f,0x453416,FC_ENTRY(fc_guest_uvoffset),g_edx);
    g_edx=MEM32(f+48);
    g_ebp|=(g_eax&255)<<8;
    g_eax=g_ebx<<16;
    player_shift(g_eax,(g_ebx>>16)&1);
    g_ecx=MEM32(f+16);
    viewsvc_store16(FC_TERRAIN_SCROLL,g_ebp);
    VIEWSVC_INVOKE(f,0x45343d,FC_ENTRY(fc_guest_terrainpoints),g_esi,g_ecx,g_edi,g_eax,g_edx);
    /* Scan from the far corner of each block in 4 by 4 groups. */
    for (g_ebp=192;(int32_t)g_ebp>=0;g_ebp-=64) {
        for (g_edi=12;(int32_t)g_edi>=0;g_edi-=4) {
            if (g_ebx&1) {
                player_flags(FK_NARROW(FK_TEST,24),g_ebx<<24,1u<<24,0);
                g_eax=MEM32(f+40);
                g_ecx=MEM32(f+36);
                g_edx=MEM32(f+16);
                VIEWSVC_INVOKE(f,0x453469,FC_ENTRY(fc_guest_viewtiles),g_esi,g_edx,g_ecx,g_eax,g_ebp+g_edi);
            }
            g_ebx=fc_shift_signed(g_ebx,1);
        }
    }
    g_edi=MEM32(f+20);
}

void fc_guest_terrainview(void) {
    uint32_t sp=g_esp,f=sp-32;
    MEM32(f+16)=viewsvc_word(PC_TERRAIN_POINTS);
    uint32_t camera=viewsvc_word(PC_VIEW);
    uint32_t z=viewsvc_word(camera+8);
    uint32_t x=viewsvc_word(camera);
    fc_frame_save(f+16);
    MEM32(f+36)=fc_shift_signed(z,9)-(MEM32(sp+4)<<8);
    MEM32(f+40)=fc_shift_signed(x,9)-(MEM32(sp+8)<<8);
    viewsvc_store8(PC_LIGHT_GRID_CURRENT,255);
    MEM32(f+28)=5;
    do {
        g_edx=MEM32(f+44);
        MEM32(f+24)=5;
        g_edi=MEM32(f+20)=g_edx+8;
        do {
            g_eax=MEM32(f+44);
            g_ebx=viewsvc_word(g_eax);
            if (g_ebx) view_terrain_block(f);
            g_esi=MEM32(f+36)-256;
            g_edx=MEM32(f+44)+20;
            g_edi+=20;
            MEM32(f+36)=g_esi;
            MEM32(f+44)=g_edx;
            MEM32(f+20)=g_edi;
            g_eax=--MEM32(f+24);
        } while (g_eax);
        g_ecx=MEM32(f+40)-256;
        g_edx=g_esi+1280;
        MEM32(f+36)=g_edx;
        MEM32(f+40)=g_ecx;
        g_eax=--MEM32(f+28);
    } while (g_eax);
    fc_frame_return(f+16);
    player_add(f+16,16);
    g_esp=sp+4;
}

static void view_tile_commands(unsigned resume) {
    uint32_t f=resume?g_esp:g_esp-20;
    switch (resume) {
    case 1:goto next;
    case 2:goto along_z;
    case 3:goto along_x;
    case 4:goto positive;
    case 5:goto negative;
    case 6:goto side;
    case 7:goto draw;
    }
    MEM32(f+16)=g_ecx;
    fc_frame_save(f+16);
    g_eax=MEM32(f+24);
    g_edx=MEM32(f+40);
    g_ecx=viewsvc_half(g_eax+2*g_edx+972)>>4;
    g_ebx=MEM32(f+32);
    g_ebp=MEM32(f+36);
    g_esi=MEM32(f+40);
    g_eax+=1488+g_ecx;
    MEM32(f+16)=0;
    goto read_tile;
next:
    g_eax=MEM32(f+36);
read_tile:
    g_ecx=viewsvc_word(g_eax);
    MEM32(f+36)=g_eax+4;
    g_edi=viewsvc_byte(0x48c7c8+((g_ecx>>15)&127))&7;
    g_eax=MEM32(f+40);
    if (g_ecx&1) {
        ++MEM32(f+16);
        g_ecx&=~1u;
        ++MEM32(f+40);
        if (!(MEM32(f+16)&3)) MEM32(f+40)+=12;
    }
    /* Direction zero copies bit 11 and draws directly. Other faces
       use the signed distance from the camera to the selected edge. */
    if (g_edi) {
        g_edx=g_edi-1;
        if (g_edx<=3) FC_SWITCH(0x453920+4*g_edx);
    }
    switch (g_edi) {
    case 0:g_ecx|=(g_ecx>>11)&1; goto draw;
    case 1:along_z:g_esi=(g_eax&240)-g_ebp;break;
    case 2:along_x:g_edx=(g_eax&15)<<4;g_esi=g_edx-g_ebx;break;
    case 3:positive:g_edx=((g_eax&15)+1)<<4;g_esi=(g_eax&240)+g_edx-g_ebx-g_ebp;break;
    case 4:negative:g_edx=(g_eax&15)<<4;g_esi=(g_eax&240)-g_edx-g_ebp+g_ebx;break;
    default:break;
    }
side:
    if (!fc_view_face_visible(g_ecx,(int32_t)g_esi)) goto done;
draw:
    MEM32(f-4)=g_eax;
    MEM32(f-8)=MEM32(f+24);
    MEM32(f-12)=g_ecx;
    g_ecx=g_eax>>4;
    player_add(g_ecx,g_eax);
    g_eax=3*(g_ecx+g_eax);
    g_ecx=MEM32(f+28);
    g_edx=g_ecx+8*g_eax;
    MEM32(f-16)=g_edx;
    viewsvc_call(0x453904,FC_ENTRY(fc_guest_terrainface),f-20,4);
done:
    player_sub(MEM32(f+16),16);
    if ((int32_t)MEM32(f+16)<16) goto next;
    fc_frame_return(f+16);
    g_ecx=MEM32(f+16);
    g_esp=f+24;
}
void fc_guest_viewtiles(void) { view_tile_commands(0); }
void fc_guest_resume_viewtiles_0(void) { view_tile_commands(1); }
void fc_guest_resume_viewtiles_1(void) { view_tile_commands(2); }
void fc_guest_resume_viewtiles_2(void) { view_tile_commands(3); }
void fc_guest_resume_viewtiles_3(void) { view_tile_commands(4); }
void fc_guest_resume_viewtiles_4(void) { view_tile_commands(5); }
void fc_guest_resume_viewtiles_5(void) { view_tile_commands(6); }
void fc_guest_resume_viewtiles_6(void) { view_tile_commands(7); }

static uint32_t view_coordinate(uint32_t packed) {
    return (uint32_t)(int16_t)packed;
}
void fc_guest_facewinding(void) {
    uint32_t sp=g_esp;
    uint32_t a=MEM32(sp+4),b=MEM32(sp+8),c=MEM32(sp+12);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    uint32_t x=view_coordinate(a),y=view_coordinate(a>>16);
    uint32_t lhs=(view_coordinate(b)-x)*(view_coordinate(c>>16)-y);
    g_edx=view_coordinate(c)-x;
    uint32_t rhs=(view_coordinate(b>>16)-y)*g_edx;
    player_sub(lhs,rhs);
    g_ecx=lhs-rhs;
    g_eax=g_ecx>>31;
    g_esp=sp+4;
}

static const FcTerrainFields view_fields={viewsvc_read,viewsvc_write};

/* Reject a missing corner or a common outside plane before any packet
   is allocated. Triangles repeat the first corner in the last slot. */
static int view_face_visible(uint32_t f) {
    g_ebx=MEM32(f+28);
    uint32_t shape=FC_TERRAIN_SHAPES+4*((g_ebx>>15)&127);
    uint32_t base=MEM32(f+24);
    g_esi=base+8*viewsvc_byte(shape);
    g_ebp=base+8*viewsvc_byte(shape+1);
    uint32_t third=MEM32(f+28)=base+8*viewsvc_byte(shape+2);
    g_edi=base+8*viewsvc_byte(shape+3);
    uint32_t b=viewsvc_byte(g_ebp+7);
    uint32_t a=viewsvc_byte(g_esi+7);
    uint32_t c=viewsvc_byte(third+7);
    uint32_t d=viewsvc_byte(g_edi+7);
    g_eax=fc_frame_low8(shape,a|b|c|d);
    g_ecx=a&b&c&d;
    g_edx=fc_frame_low8(third,d);
    if (g_eax&1) {
        player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,1u<<24,0);
        return 0;
    }
    if (!(g_eax&2) && g_ecx) {
        player_flags(FK_NARROW(FK_TEST,24),g_ecx<<24,g_ecx<<24,0);
        return 0;
    }
    if (g_ebx&1) {
        player_flags(FK_NARROW(FK_TEST,24),g_ebx<<24,1u<<24,0);
        g_edx=viewsvc_word(g_ebp);
        g_ecx=viewsvc_word(third);
        g_eax=viewsvc_word(g_esi);
        VIEWSVC_INVOKE(f,0x4539b9,FC_ENTRY(fc_guest_facewinding),g_eax,g_edx,g_ecx);
        player_test(g_eax);
        if (g_eax) return 0;
    }
    return 1;
}

static uint32_t view_face_depth(uint32_t third) {
    if (g_esi==g_edi) {
        uint32_t sum=viewsvc_i16(g_esi+4);
        sum+=viewsvc_i16(third+4);
        sum+=viewsvc_i16(g_ebp+4);
        return fc_shift_signed(5*sum+viewsvc_i16(g_esi+4),4);
    }
    uint32_t sum=viewsvc_i16(g_edi+4);
    sum+=viewsvc_i16(third+4);
    sum+=viewsvc_i16(g_ebp+4);
    return fc_shift_signed(sum+viewsvc_i16(g_esi+4),2);
}

static unsigned view_face_packet(uint32_t f,uint32_t packet,uint32_t depth) {
    uint32_t third=MEM32(f+28);
    viewsvc_store(FC_DRAW_CURSOR,packet+FC_DRAW_PACKET_BYTES);
    viewsvc_store(packet,depth);
    viewsvc_store(packet+40,viewsvc_word(g_esi));
    viewsvc_store(packet+44,viewsvc_word(g_ebp));
    viewsvc_store(packet+48,viewsvc_word(third));
    viewsvc_store(packet+52,viewsvc_word(g_edi));
    viewsvc_store8(packet+6,1);
    uint32_t section=MEM32(f+32);
    FcTerrainFace face=fc_terrain_face(&view_fields,section,g_ebx);
    MEM32(f+28)=face.material;
    g_esi=viewsvc_half(face.material);
    uint32_t uv=fc_terrain_uv(&view_fields,face.uv,g_esi);
    g_edi=g_esi;
    g_ebp=fc_terrain_sheet(&view_fields,g_esi);
    fc_terrain_texture(&view_fields,packet,g_ebp,uv,3);
    g_eax=packet;
    g_ecx=g_esi>>13;
    g_ebx=MEM32(f+16)=g_ecx&1;
    if (g_ebx) viewsvc_store16(packet+14,viewsvc_half(uv+6));
    return g_ecx;
}

static void view_face_type(unsigned style) {
    fc_terrain_bind(&view_fields,g_eax,g_ebp,fc_terrain_style(g_esi,style,g_ecx));
}

static uint32_t view_face_light(uint32_t word) {
    player_shift(word<<26,(word>>6)&1);
    return fc_frame_low8(word,word<<2);
}

static void view_face_indexed(uint32_t f) {
    uint32_t face=MEM32(f+28);
    uint32_t combined=(g_esi<<16)|viewsvc_half(face+2);
    g_edx=fc_terrain_levels(&view_fields,g_eax,combined);
    player_test(g_ebx);
    if (g_ebx) viewsvc_store8(g_eax+36,view_face_light(combined));
}

static void view_face_color(uint32_t f,uint32_t palette,unsigned vertex,uint32_t index) {
    uint32_t raw=viewsvc_half(palette+2*index);
    FcTerrainColor color=fc_terrain_color(raw);
    uint32_t address=g_eax+25+4*vertex;
    MEM32(f+32)=color.mask;
    if (vertex!=3) MEM32(f+36)=color.shift;
    viewsvc_store8(address,color.r);
    MEM32(f+(vertex==3?36:24))=color.green;
    viewsvc_store8(address+1,color.g);
    g_edx=fc_frame_low8(raw,color.b);
    player_flags(FK_NARROW(FK_TEST,24),raw<<(24+color.shift),color.mask<<24,0);
    viewsvc_store8(address+2,color.b);
}

static void view_face_palette(uint32_t f) {
    uint32_t palette=viewsvc_word(MEM32(f+32)),face=MEM32(f+28);
    view_face_color(f,palette,0,g_esi&255);
    uint32_t pair=viewsvc_half(face+2);
    view_face_color(f,palette,1,pair>>8);
    view_face_color(f,palette,2,pair&255);
    player_test(MEM32(f+16));
    if (MEM32(f+16)) view_face_color(f,palette,3,viewsvc_half(face+4)>>8);
}

static uint32_t view_tile_light(uint32_t index) {
    return viewsvc_byte(FC_TERRAIN_LIGHTS+index);
}

static void view_face_triangle(uint32_t f,unsigned resume) {
    if (!resume) {
        g_ebx=MEM32(f+32)=g_edi&7;
        view_face_type(FC_TERRAIN_LIGHT_TRIANGLE);
        g_edx=MEM32(f+36);
        FcTerrainCell cell=fc_terrain_cell(g_edx);
        g_ecx=cell.column;
        g_esi=cell.row;
        g_ebp=cell.right;
        g_edi=cell.below;
        g_edx=fc_terrain_first(g_ebx,g_edx,cell);
        viewsvc_store8(g_eax+24,view_tile_light(g_edx));
    }
    if (resume<2) g_edx=fc_terrain_third(g_ebx,g_edi,g_ecx,g_ebp);
    viewsvc_store8(g_eax+32,view_tile_light(g_edx));
    int lower=fc_terrain_lower_middle(g_ebx);
    uint32_t index=g_ebp|(lower?g_edi:g_esi);
    player_test(index);
    uint32_t light=view_tile_light(index);
    if (lower) g_edx=fc_frame_low8(g_edx,light);
    viewsvc_store8(g_eax+28,light);
}

static void view_face_quad(uint32_t f) {
    FcTerrainStyle style=fc_terrain_style(g_esi,FC_TERRAIN_LIGHT_QUAD,g_ecx);
    viewsvc_store8(g_eax+4,style.command);
    uint32_t index=MEM32(f+36);
    FcTerrainCell cell=fc_terrain_cell(index);
    viewsvc_store(g_eax+16,viewsvc_word(g_ebp+48));
    fc_terrain_top(&view_fields,g_eax,index,cell);
    player_test(cell.below|cell.column);
    g_edx=fc_terrain_bottom(&view_fields,g_eax,cell);
}

static void view_face_end(uint32_t f) {
    fc_frame_return(f+16);
    g_ecx=MEM32(f+16);
    g_esp=f+24;
}

static void view_face_material(uint32_t f,unsigned style,unsigned step) {
    if (style<FC_TERRAIN_LIGHT_TRIANGLE) view_face_type(style);
    switch (style) {
    case 0:case 1:
        g_edx=view_face_light(g_esi>>2);
        viewsvc_store8(g_eax+24,g_edx);
        break;
    case 2:case 3:
        view_face_indexed(f);
        break;
    case 4:case 5:
        view_face_palette(f);
        break;
    case 6:view_face_triangle(f,step);break;
    case 7:view_face_quad(f);break;
    }
    view_face_end(f);
}

void fc_guest_terrainface(void) {
#ifdef FC_DESKTOP_PLAYER
    if (!fc_wide_packet_room()) {
        player_flags(FK_NONE,0,0,0);
        g_esp+=4;
        return;
    }
#endif
    uint32_t f=g_esp-20;
    MEM32(f+16)=g_ecx;
    fc_frame_save(f+16);
    if (!view_face_visible(f)) {
        view_face_end(f);
        return;
    }
    uint32_t third=MEM32(f+28);
    uint32_t depth=view_face_depth(third);
    uint32_t packet=viewsvc_word(FC_DRAW_CURSOR);
#ifdef FC_DESKTOP_PLAYER
    fc_shadow_face(packet,g_esi,g_ebp,third,g_edi);
#endif
    unsigned style=view_face_packet(f,packet,depth);
    FC_SWITCH(0x453e6c+4*style);
    view_face_material(f,style,0);
}
void fc_guest_resume_terrainface_0(void) { view_face_material(g_esp,0,0); }
void fc_guest_resume_terrainface_1(void) { view_face_material(g_esp,2,0); }
void fc_guest_resume_terrainface_2(void) { view_face_material(g_esp,4,0); }
void fc_guest_resume_terrainface_3(void) { view_face_material(g_esp,6,0); }
void fc_guest_resume_terrainface_4(void) { view_face_material(g_esp,6,1); }
void fc_guest_resume_terrainface_5(void) { view_face_material(g_esp,6,2); }
void fc_guest_resume_terrainface_6(void) { view_face_material(g_esp,7,0); }

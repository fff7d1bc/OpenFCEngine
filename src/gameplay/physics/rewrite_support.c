/* PC terrain and platform calls. */
#include "native_support.h"
#include "gameplay/actors/rewrite_moving_platform_layout.h"
#include "math/native_vector.h"
#include "rewrite_terrain_frame.h"
#include "rewrite_terrain_layout.h"

static inline uint32_t sample_byte(uint32_t p) {
    return (uint32_t)(int8_t)terrain_read(p,1);
}

static void height_leave(uint32_t sp) {
    g_edi=MEM32(sp-16);
    g_esi=MEM32(sp-12);
    g_ebp=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

static void height_publish(uint32_t sp,FcSurfaceEdges edges) {
    g_ecx=MEM32(sp+20);
    uint32_t delta=fc_height_delta(edges,g_ebx);
    uint32_t rise=fc_shift_signed(delta,15);
    g_edx=edges.left;
    player_shift(rise,(delta>>14)&1);
    terrain_write(g_ecx,rise+2*edges.left,4);
    g_eax=1;
    height_leave(sp);
}

static void height_triangle(uint32_t sp,unsigned plane) {
    uint32_t u=MEM32(sp+12);
    FcSurfaceEdges edges;
    if (fc_triangle_edges(plane,g_esi,g_eax,g_ecx,u,g_ebx,&edges)) height_publish(sp,edges);
    else {
        g_edx=plane<2?g_ebx+u:plane;
        g_eax=0;
        player_test(0);
        height_leave(sp);
    }
}

void fc_guest_tileheight(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_edi;
    uint32_t corners=MEM32(sp+4),shape=MEM32(sp+8),info=0x48c608+shape*4;
    g_ebx=MEM32(sp+16);
    uint32_t i=terrain_read(info,1);
    uint32_t j=terrain_read(info+1,1);
    uint32_t k=terrain_read(info+2,1);
    g_esi=sample_byte(corners+i);
    g_eax=sample_byte(corners+j);
    g_ecx=sample_byte(corners+k);
    if (shape<=59) {
        uint32_t plane=terrain_read(0x48c7c8+shape,1)>>3;
        if (plane<4) FC_SWITCH(0x4545b8+4*plane);
        height_triangle(sp,plane);
    } else {
        uint32_t d=sample_byte(corners+terrain_read(info+3,1)),u=MEM32(sp+12);
        FcSurfaceEdges edges={fc_surface_edge(g_esi,g_eax,u),fc_surface_edge(d,g_ecx,u)};
        height_publish(sp,edges);
    }
}
void fc_guest_resume_tileheight_0(void) { height_triangle(g_esp+16,0); }
void fc_guest_resume_tileheight_1(void) { height_triangle(g_esp+16,1); }
void fc_guest_resume_tileheight_2(void) { height_triangle(g_esp+16,2); }
void fc_guest_resume_tileheight_3(void) { height_triangle(g_esp+16,3); }
void fc_guest_resume_tileheight_4(void) {
    FcSurfaceEdges edges={g_edx,g_eax};
    height_publish(g_esp+16,edges);
}

/* Read all input coordinates before publishing. The third row is
 * evaluated before the first two partial products are reloaded. */
void fc_guest_localpoint(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    MEM32(sp-16)=g_ebx;
    MEM32(sp-20)=g_esi;
    MEM32(sp-24)=g_edi;
    uint32_t input=MEM32(sp+8),matrix=MEM32(sp+4),out=MEM32(sp+12);
    uint32_t coord[3],partial[3];
    for (unsigned i=0;i<3;i++) coord[i]=terrain_read(input+4*i,4);
    MEM32(sp+8)=coord[0];
    MEM32(sp-8)=coord[1];
    MEM32(sp-12)=coord[2];
    for (unsigned row=0;row<3;row++) {
        uint32_t sum=0;
        for (unsigned col=0;col<3;col++) {
            uint32_t m=terrain_read(matrix+4*row+12*col,4);
            MEM32(sp+(row==2 && col?8:4))=m;
            sum+=fc_fixed_product(m,coord[col]);
        }
        if (row==2) {
            partial[0]=terrain_read(out,4);
            partial[1]=terrain_read(out+4,4);
            partial[2]=sum;
        }
        terrain_write(out+4*row,sum,4);
    }
    g_eax=partial[2];
    for (unsigned i=0;i<3;i++) {
        uint32_t d=terrain_read(matrix+36+4*i,4);
        if (i==1) g_edx=d;
        if (i==2) {
            player_add(d,g_eax);
            g_ecx=d+g_eax;
        }
        terrain_write(out+4*i,partial[i]+d,4);
    }
    g_edi=MEM32(sp-24);
    g_esi=MEM32(sp-20);
    g_ebx=MEM32(sp-16);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

static uint32_t support_half(uint32_t p) {
    return (uint32_t)(int16_t)terrain_read(p,2);
}

/* The actor list is ordered. Publish the first box satisfying the
 * horizontal extents and lower face test, even when a later one is higher. */
static int platform_box(uint32_t sp) {
    uint32_t local=sp-72,inverse=sp-48;
    g_esi=MEM32(sp+4);
    g_ecx=g_ebx+PC_ACTOR_BOUND_CENTER;
    MEM32(sp-100)=g_esi;
    MEM32(sp-104)=g_ecx;
    terrain_call(0x4542f0,FC_ENTRY(fc_guest_ground_separation),sp-108,2);
    g_edx=support_half(g_ebx+PC_PLATFORM_DISTANCE_LIMIT)<<4;
    player_sub(g_eax,g_edx);
    if ((int32_t)g_eax>=(int32_t)g_edx) return 0;
    g_eax=inverse;
    g_ecx=g_ebx+PC_ACTOR_BASIS;
    MEM32(sp-100)=inverse;
    MEM32(sp-104)=g_ecx;
    terrain_call(0x454310,FC_ENTRY(fc_guest_invert_pose),sp-108,2);
    g_edx=local;
    g_eax=inverse;
    MEM32(sp-100)=local;
    MEM32(sp-104)=g_esi;
    MEM32(sp-108)=inverse;
    terrain_call(0x454323,FC_ENTRY(fc_guest_localpoint),sp-112,3);
    uint32_t model=terrain_read(g_ebx+PC_ACTOR_MODEL,4);
    uint32_t frame=support_half(g_ebx+PC_PLATFORM_FRAME);
    g_edi=terrain_read(model+PC_PLATFORM_MODEL_BOUNDS,4);
    g_esi=terrain_read(g_edi,4);
    g_eax=g_edi+PC_PLATFORM_BOUNDS_DATA+(frame<<4);
    if ((int32_t)g_esi>1) {
        g_eax+=terrain_read(g_edi+4,4);
        --g_esi;
    }
    g_ebp=MEM32(local+8);
    do {
        uint32_t x=support_half(g_eax);
        uint32_t radius=support_half(g_eax+6);
        if (fc_inside_support_extent(MEM32(local),x,radius)) {
            uint32_t z=support_half(g_eax+4);
            radius=support_half(g_eax+10);
            if (fc_inside_support_extent(g_ebp,z,radius)) {
                uint32_t y=support_half(g_eax+2);
                radius=support_half(g_eax+8);
                if ((int32_t)(MEM32(local+4)+512)>=(int32_t)((y-radius)<<4)) return 1;
            }
        }
        g_eax+=terrain_read(g_edi+4,4);
    } while ((int32_t)--g_esi>0);
    return 0;
}

static void platform_publish(uint32_t sp) {
    uint32_t y=support_half(g_eax+2);
    uint32_t height=y+support_half(g_eax+8);
    player_shift(height<<4,(height>>28)&1);
    MEM32(sp-68)=height<<4;
    g_eax=sp-60;
    g_ecx=sp-72;
    g_edx=g_ebx+PC_ACTOR_BASIS;
    MEM32(sp-100)=g_eax;
    MEM32(sp-104)=g_ecx;
    MEM32(sp-108)=g_edx;
    terrain_call(0x4543fe,FC_ENTRY(fc_guest_localpoint),sp-112,3);
    g_ecx=MEM32(sp+12);
    terrain_write(g_ecx,(MEM32(sp-56)+128)&~255u,4);
    uint32_t normal=MEM32(sp+8);
    if (normal) {
        g_ecx=terrain_read(g_ebx+PC_PLATFORM_SECOND,4);
        terrain_write(normal,g_ecx,4);
        g_ecx=terrain_read(g_ebx+PC_PLATFORM_SECOND+4,4);
        terrain_write(normal+4,g_ecx,4);
        terrain_write(normal+8,terrain_read(g_ebx+PC_PLATFORM_SECOND+8,4),4);
    }
    g_edx=MEM32(sp+16);
    g_ecx=(g_ecx&~255u)|terrain_read(PC_PLATFORM_SUPPORT_LIST+
        PC_PLATFORM_SUPPORT_BYTES*MEM32(sp-76)+PC_PLATFORM_SUPPORT_MATERIAL,1);
    terrain_write(g_edx,g_ecx,1);
    g_eax=g_ebx;
}

void fc_guest_platformtop(void) {
    uint32_t sp=g_esp;
    g_eax=terrain_read(PC_PLATFORM_SUPPORT_COUNT,4);
    MEM32(sp-84)=g_ebx;
    MEM32(sp-88)=g_ebp;
    MEM32(sp-92)=g_esi;
    MEM32(sp-96)=g_edi;
    MEM32(sp-76)=0;
    if ((int32_t)g_eax>0) {
        MEM32(sp-80)=PC_PLATFORM_SUPPORT_LIST;
        do {
            g_eax=MEM32(sp-80);
            g_ebx=terrain_read(g_eax,4);
            uint32_t flags=terrain_read(g_ebx+PC_ACTOR_FLAGS,4);
            player_flags(FK_TEST,flags,0x20000000,0);
            if ((flags&0x20000000) && platform_box(sp)) {
                platform_publish(sp);
                goto finish;
            }
            g_eax=MEM32(sp-76)+1;
            g_edx=MEM32(sp-80)+PC_PLATFORM_SUPPORT_BYTES;
            g_ecx=terrain_read(PC_PLATFORM_SUPPORT_COUNT,4);
            MEM32(sp-76)=g_eax;
            MEM32(sp-80)=g_edx;
        } while ((int32_t)g_eax<(int32_t)g_ecx);
    }
    g_eax=0;
finish:
    g_edi=MEM32(sp-96);
    g_esi=MEM32(sp-92);
    g_ebp=MEM32(sp-88);
    g_ebx=MEM32(sp-84);
    player_add(sp-80,80);
    g_esp=sp+4;
}

/* Both samplers use the mission's row-major 16x16 tile section grid.
 * Their scratch buffers, failure results and filtering are different. */
static void terrain_save(uint32_t frame) {
    MEM32(frame+12)=g_ebx;
    MEM32(frame+8)=g_ebp;
    MEM32(frame+4)=g_esi;
    MEM32(frame)=g_edi;
}

static void terrain_leave(uint32_t frame,unsigned size,uint32_t y) {
    g_eax=y;
    g_edi=MEM32(frame);
    g_esi=MEM32(frame+4);
    g_ebp=MEM32(frame+8);
    g_ebx=MEM32(frame+12);
    player_add(frame+16,size);
    g_esp=frame+size+20;
}

static int terrain_column(uint32_t sp,int ordered) {
    uint32_t query=MEM32(sp+4);
    uint32_t z=g_edx=terrain_read(query+8,4);
    uint32_t x=g_esi=terrain_read(query,4);
    if (!ordered) MEM32(sp-36)=terrain_read(query+4,4);
    if (z>>31) return 0;
    uint32_t grid=terrain_read(PC_TERRAIN_GRID,4);
    uint32_t row=x>>17,col=g_ecx=z>>17;
    uint32_t width=terrain_read(grid+PC_TERRAIN_WIDTH,4);
    if ((int32_t)col>=(int32_t)(width-1) || x>>31) return 0;
    if ((int32_t)row>=(int32_t)(terrain_read(grid+PC_TERRAIN_HEIGHT,4)-1)) return 0;
    uint32_t descriptor=terrain_read(grid+pc_terrain_cell_offset(row,col,width),4);
    uint32_t table=terrain_read(PC_TERRAIN_SECTIONS,4);
    if (!ordered) MEM32(sp-36)+=512;
    uint32_t block=terrain_read(table+pc_terrain_section_offset(descriptor),4);
    FcFloorTile tile=fc_floor_tile(block,x,z);
    MEM32(sp-(ordered?36:24))=tile.corners;
    uint32_t list=terrain_read(tile.column,2);
    uint32_t count=list&15;
    uint32_t first=block+0x5d0+(list>>4);
    if (ordered) {
        g_ecx=list>>4;
        if (!count) return 0;
        g_edi=first;
        g_esi=0;
        g_ebp=g_edx=tile.u;
        g_ebx=sp-32;
        MEM32(sp-40)=tile.v;
        MEM32(sp+4)=0;
        MEM32(sp-44)=count;
    } else {
        g_ecx=count;
        if (!count) return 0;
        g_ebx=block;
        g_ebp=first;
        g_esi=0x40000000;
        g_edx=tile.u;
        MEM32(sp-20)=tile.v;
        MEM32(sp-16)=tile.u;
        MEM32(sp-40)=0xc0000000;
        MEM32(sp-28)=count;
    }
    return 1;
}

static void terrain_sample(uint32_t call,uint32_t slot,uint32_t point,
                           uint32_t shape,uint32_t u,uint32_t v,uint32_t y) {
    MEM32(slot+20)=y;
    MEM32(slot+16)=v;
    MEM32(slot+12)=u;
    MEM32(slot+8)=shape;
    MEM32(slot+4)=point;
    terrain_call(call,FC_ENTRY(fc_guest_tileheight),slot,5);
}

static void ranked_result(uint32_t sp,uint32_t rank) {
    terrain_leave(sp-60,44,MEM32(sp-32+rank*4));
}
void fc_guest_resume_floorshift_0(void) { ranked_result(g_esp+60,0); }
void fc_guest_resume_floorshift_1(void) { ranked_result(g_esp+60,g_ebp); }
void fc_guest_resume_floorshift_2(void) { ranked_result(g_esp+60,g_ecx); }

void fc_guest_floorshift(void) {
    uint32_t sp=g_esp;
    terrain_save(sp-60);
    if (MEM32(sp+8)==0xfffffffdu || !terrain_column(sp,1)) goto none;
    do {
        uint32_t code=(terrain_read(g_edi,4)>>15)&127;
        g_edi+=4;
        if (code>70) break;
        player_sub(code,70);
        g_edx=MEM32(sp-40);
        g_eax=MEM32(sp-36);
        terrain_sample(0x4546cb,sp-84,g_eax,code,g_ebp,g_edx,g_ebx);
        if (g_eax) {
            g_esi++;
            g_ebx+=4;
        }
    } while ((int32_t)--MEM32(sp-44)>0);
    MEM32(sp+4)=g_esi;
    if (!g_esi) goto none;
    /* Sort the actual guest scratch words. Empty ranks retain their
     * previous value, so do not pad or clamp to the last sample. */
    g_ebp=g_esi-1;
    for (uint32_t i=0;i<g_ebp;i++) {
        uint32_t at=sp-32+i*4;
        for (uint32_t j=i+1;j<g_esi;j++) {
            uint32_t next=sp-32+j*4;
            uint32_t a=terrain_read(at,4);
            uint32_t b=terrain_read(next,4);
            if ((int32_t)a>(int32_t)b) {
                /* The PC observer sees this scratch exchange via pointers,
                 * including the temporary value stored in the first slot. */
                terrain_write(at,a^b,4);
                a=terrain_read(next,4)^(a^b);
                terrain_write(next,a,4);
                terrain_write(at,terrain_read(at,4)^a,4);
            }
        }
        g_edx=i+1;
    }
    g_ecx=MEM32(sp+8);
    uint32_t selection=g_ecx+2;
    if (selection<=4) {
        FC_SWITCH(0x454778+4*selection);
        ranked_result(sp,selection==0?0:selection==1?g_ebp:g_ecx);
        return;
    }
none:
    terrain_leave(sp-60,44,0);
}

static void floor_leave(uint32_t sp) {
    terrain_leave(sp-56,40,MEM32(sp-40));
}

/* Plane generators use shifts of 32 for unscaled terms. The PC
 * masks the shift count, including on the fallback path. */
static void normal_x(uint32_t sp) {
    MEM32(sp-60)=g_edx;
    uint32_t first=g_eax<<(g_ebp&31);
    g_ecx=g_ebx;
    g_edi<<=g_ebx&31;
    player_sub(first,g_edi);
    g_eax=first-g_edi;
    terrain_write(g_edx,g_eax,4);
    terrain_call(0x454281,FC_ENTRY(fc_guest_normalize),sp-64,1);
}

static void normal_zy(uint32_t sp) {
    uint32_t dst=MEM32(sp+8);
    terrain_write(dst+8,(g_edi<<(g_edx&31))-(g_eax<<5),4);
    g_esi=1u<<((g_ebx+5)&31);
    uint32_t other=1u<<((g_ebp+g_edx)&31);
    g_edx=dst;
    if (MEM32(sp+12)) {
        g_eax=0u-g_eax;
        terrain_write(dst+4,other+g_esi,4);
    } else {
        g_esi-=other;
        terrain_write(dst+4,g_esi,4);
    }
    normal_x(sp);
}

static void normal_plane(uint32_t sp,unsigned plane) {
    switch (plane) {
    case 0:g_ebp=g_edx=32;g_ebx=5;break;
    case 1:g_ebp=g_edx=5;g_ebx=32;MEM32(sp+12)=1;break;
    case 2:g_ebp=32;g_ebx=g_edx=5;break;
    case 3:g_ebp=g_ebx=5;g_edx=32;break;
    default:g_ebp=g_ebx=g_edx=MEM32(sp+8);break;
    }
    normal_zy(sp);
}

static void floor_normal(uint32_t sp) {
    uint32_t shape=(g_ebp>>15)&127;
    g_esi=MEM32(sp-24);
    MEM32(sp+12)=0;
    uint32_t info=0x48c608+shape*4;
    uint32_t i=terrain_read(info,1);
    uint32_t j=terrain_read(info+1,1);
    uint32_t y=sample_byte(g_esi+i);
    g_eax=sample_byte(g_esi+j)-y;
    g_edi=sample_byte(g_esi+terrain_read(info+2,1))-y;
    if (shape>59) {
        if ((int32_t)MEM32(sp-16)>(int32_t)MEM32(sp-20)) normal_plane(sp,3);
        else {
            g_eax=g_edi;
            g_edi=sample_byte(g_esi+terrain_read(info+3,1))-y;
            normal_plane(sp,2);
        }
    } else {
        uint32_t plane=terrain_read(0x48c7c8+shape,1)>>3;
        if (plane<4) FC_SWITCH(0x4542a0+4*plane);
        normal_plane(sp,plane);
    }
}

#define FLOOR_CONTINUATION(n,operation) \
    void fc_guest_resume_floorquery_##n(void) { \
        uint32_t sp=g_esp+56; operation; floor_leave(sp); \
    }
FLOOR_CONTINUATION(0,normal_plane(sp,0))
FLOOR_CONTINUATION(1,normal_plane(sp,1))
FLOOR_CONTINUATION(2,normal_plane(sp,2))
FLOOR_CONTINUATION(3,normal_plane(sp,3))
FLOOR_CONTINUATION(4,normal_zy(sp))
FLOOR_CONTINUATION(5,normal_x(sp))
#undef FLOOR_CONTINUATION

static int floor_scan(uint32_t sp) {
    do {
        g_edi=terrain_read(g_ebp,4);
        g_ebp+=4;
        g_eax=(g_edi>>15)&127;
        if (g_eax>70) break;
        uint32_t bits=g_edi>>13,channel=bits&3;
        player_flags(FK_NARROW(FK_TEST,24),bits<<24,3u<<24,0);
        g_ecx=(bits&~255u)|channel;
        MEM8(sp-32)=channel;
        if (channel) {
            g_edx=channel;
            uint32_t material=terrain_read(g_ebx+0x370+channel,1);
            player_flags(FK_NARROW(FK_TEST,24),material<<24,0x40u<<24,0);
            if (material&0x40) continue;
        }
        g_ecx=MEM32(sp-16);
        g_edx=MEM32(sp-24);
        terrain_sample(0x454037,sp-80,g_edx,g_eax,g_ecx,MEM32(sp-20),sp-12);
        if (!g_eax) continue;
        uint32_t y=MEM32(sp-12);
        if ((int32_t)y<(int32_t)g_esi) {
            g_esi=y;
            MEM32(sp-8)=g_edi;
        }
        if ((int32_t)y<(int32_t)MEM32(sp-36) && (int32_t)y>(int32_t)MEM32(sp-40)) {
            MEM32(sp-40)=y;
            MEM32(sp-4)=g_edi;
        }
    } while ((int32_t)--MEM32(sp-28)>0);
    if (g_esi==0x40000000) return 0;
    if (MEM32(sp-40)==0xc0000000) {
        g_ebp=MEM32(sp-8);
        MEM32(sp-40)=g_esi;
    } else g_ebp=MEM32(sp-4);
    return 1;
}

static int floor_dynamic(uint32_t sp) {
    player_test(g_esi);
    g_edx=MEM32(sp+4);
    g_eax=sp-32;
    g_ecx=sp+4;
    MEM32(sp-60)=g_eax;
    MEM32(sp-64)=g_ecx;
    MEM32(sp-68)=g_edi;
    MEM32(sp-72)=g_edx;
    terrain_call(0x4540b6,FC_ENTRY(fc_guest_platformtop),sp-76,4);
    if (g_eax) {
        g_ecx=MEM32(sp+4);
        g_edx=MEM32(sp-40);
        if ((int32_t)g_ecx>=(int32_t)g_edx) {
            if (g_edi) {
                for (unsigned i=0;i<3;i++) {
                    g_edx=terrain_read(g_eax+0x38+i*4,4);
                    terrain_write(g_edi+i*4,g_edx,4);
                }
            }
            terrain_write(g_esi,g_eax,4);
            uint32_t material=MEM32(sp+12);
            if (material) {
                g_edx=MEM8(sp-32);
                terrain_write(material,g_edx,4);
            }
            return 1;
        }
    }
    terrain_write(g_esi,0,4);
    return 0;
}

void fc_guest_floorquery(void) {
    uint32_t sp=g_esp;
    terrain_save(sp-56);
    uint32_t material=MEM32(sp+12);
    if (material) terrain_write(material,0,4);
    if (!terrain_column(sp,0) || !floor_scan(sp)) {
        terrain_leave(sp-56,40,0);
        return;
    }
    g_esi=MEM32(sp+16);
    g_edi=MEM32(sp+8);
    if (g_esi && floor_dynamic(sp)) {
        terrain_leave(sp-56,40,g_ecx);
        return;
    }
    material=MEM32(sp+12);
    if (material) {
        g_ecx=MEM32(sp-36)-MEM32(sp-40);
        g_esi=MEM32(sp-40);
        if ((int32_t)g_ecx<8192) {
            g_ecx=(g_ebp>>13)&3;
            g_edx=terrain_read(g_ebx+0x370+g_ecx,1);
            terrain_write(material,g_edx,4);
        }
    }
    if (g_edi) floor_normal(sp);
    floor_leave(sp);
}

/* Connect the PC visibility grid and map section loader to the live
 * buffers. The scratch values are observed for all entry paths. */
#include "native_buffer.h"
#include "gameplay/actors/actor_class.h"
#include "math/native_vector.h"
#include "gameplay/physics/rewrite_contact_layout.h"
#include "core/abi/rewrite_mesh_frame.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "rewrite_view_layout.h"

static int view_candidate(uint32_t s,uint32_t x,uint32_t z,uint32_t radius) {
    g_edx=fc_contact_edge(z,MEM32(s+32),radius);
    uint32_t near_x=fc_contact_edge(x,MEM32(s+36),radius);
    uint32_t row=fc_view_tile(near_x,MEM32(s+60));
    if (row>=FC_VIEW_TILES) return 0;
    uint32_t column=fc_view_tile(g_edx,MEM32(s+64));
    if (column>=FC_VIEW_TILES) return 0;
    uint32_t bits=mesh_word(pc_view_record(0,row,column));
    if (!bits) return 0;
    g_edx=fc_contact_bit(near_x,g_edx);
    return (bits&g_edx)!=0;
}

static void view_index(uint32_t s,uint32_t actor,uint32_t x,uint32_t z) {
    g_edx=fc_view_cell(z,MEM32(s+68));
    uint32_t width=MEM32(s+44);
    if (!fc_view_contains(g_edx,width)) return;
    uint32_t row=fc_view_cell(x,MEM32(s+72));
    if (!fc_view_contains(row,MEM32(s+76))) return;
    uint32_t cell=mesh_word(PC_GRID_CELLS)+width*row+g_edx;
    uint32_t node=MEM32(s+48);
    g_edx=MEM32(s+28);
    uint32_t previous=mesh_byte(cell);
    mesh_store8(cell,g_edx);
    MEM8(s+80)=(uint8_t)previous;
    MEM32(s+28)=++g_edx;
    MEM32(s+48)=node+PC_GRID_NODE_BYTES;
    mesh_store(node,actor);
    if (previous) g_edx=pc_grid_node(previous);
    mesh_store(node+4,previous?g_edx:0);
}

static void view_add(uint32_t s,uint32_t actor) {
    if ((int32_t)mesh_word(actor+PC_ACTOR_ID)<=0) return;
    uint32_t x=mesh_word(actor+PC_ACTOR_BOUND_CENTER);
    uint32_t z=g_edx=mesh_word(actor+PC_ACTOR_CENTER_Z);
    uint32_t kind=mesh_byte(actor+PC_ACTOR_CLASS);
    uint32_t radius=mesh_word(actor+PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS);
    MEM32(s+20)=x;
    MEM32(s+24)=z;
    int visible=kind==FC_CLASS_PLAYER_PROXY || view_candidate(s,x,z,radius);
    if (visible) {
        if ((int32_t)MEM32(s+16)>=FC_VIEW_LIST_LIMIT) return;
        mesh_store(MEM32(s+40),actor);
        ++MEM32(s+16);
        MEM32(s+40)+=4;
    }
    uint32_t flags=mesh_word(actor+PC_ACTOR_FLAGS);
    if (fc_contact_eligible(flags,visible)) view_index(s,actor,x,z);
}

void fc_guest_viewbounds(void) {
    uint32_t sp=g_esp,s=sp-84;
    MEM32(s+36)=mesh_word(PC_VIEW_CENTERS+4);
    MEM32(s+32)=mesh_word(PC_VIEW_CENTERS);
    uint32_t tile=mesh_word(PC_VIEW_ORIGINS);
    g_edx=PC_ACTIVE_SLOTS;
    MEM32(s+64)=tile&255;
    MEM32(s+60)=(tile>>8)&255;
    MEM32(s+44)=mesh_word(PC_GRID_WIDTH);
    MEM32(s+76)=mesh_word(PC_GRID_HEIGHT);
    MEM32(s+72)=mesh_word(PC_GRID_X);
    MEM32(s+68)=mesh_word(PC_GRID_Z);
    uint32_t count=mesh_word(PC_ACTIVE_COUNT);
    MEM32(s+16)=mesh_word(PC_VIEW_COUNTS);
    MEM32(s+28)=1;
    if ((int32_t)count>0) {
        MEM32(s+12)=g_edi;
        MEM32(s+8)=g_esi;
        uint32_t list=mesh_word(PC_VIEW_LISTS);
        MEM32(s+4)=g_ebp;
        MEM32(s)=g_ebx;
        MEM32(s+48)=pc_grid_node(1);
        MEM32(s+52)=count;
        MEM32(s+40)=list+4*MEM32(s+16);
        do {
            uint32_t actor=mesh_word(g_edx);
            MEM32(s+56)=g_edx+=4;
            view_add(s,actor);
            if (!--MEM32(s+52)) break;
            g_edx=MEM32(s+56);
        } while (1);
    }
    g_eax=MEM32(s+28);
    g_ecx=MEM32(s+16);
    mesh_store(PC_GRID_NEXT,g_eax);
    mesh_store(PC_VIEW_COUNTS,g_ecx);
    player_add(sp-68,68);
    g_esp=sp+4;
}

/* Turn file offsets into live pointers in load order. Animated cell
 * records and sector effects refer to the most recent section. */
static void sector_base(uint32_t s) {
    uint32_t lengths=mesh_word(g_ecx+8);
    g_ebx=g_ecx;
    MEM32(s+16)=g_ebx;
    uint32_t first=g_ecx+1488+4*mesh_i16(g_ecx+970);
    mesh_store(g_ecx+8,first);
    uint32_t second=first+2*fc_shift_signed(lengths,16);
    mesh_store(g_ecx,second);
    mesh_store(g_edi,second+2*(lengths&65535));
    uint32_t directory=mesh_word(PC_TERRAIN_SECTIONS);
    g_edx=MEM32(s+32);
    mesh_store(directory+4*g_edx,g_ecx);
    mesh_store8(g_ecx+PC_SECTION_LIGHT_GRID,255);
}

static void sector_animations(uint32_t s) {
    g_edi+=g_esi;
    if ((int32_t)g_eax<=0) return;
    do {
        uint32_t offset=mesh_word(g_esi+8);
        uint32_t target=mesh_word(g_esi+12);
        mesh_store(g_esi+8,offset+g_edi);
        g_edx=mesh_word(g_ebx+8);
        mesh_store(g_esi+12,target+g_edx);
        if (mesh_byte(g_esi+2)>=16) {
            int16_t time=(int16_t)mesh_half(g_esi+4);
            uint32_t frames=mesh_byte(g_esi);
            uint32_t rate=fc_sector_period(frames,time,&g_edx);
            g_ebx=MEM32(s+16);
            mesh_store16(g_esi+4,rate);
        }
        g_eax=mesh_word(g_ecx+8);
        ++g_ebp;
        g_esi+=16;
    } while ((int32_t)g_ebp<(int32_t)g_eax);
}

static void sector_effect(void) {
    uint32_t key=mesh_word(g_ecx+8);
    if ((key&0xf0000000)==0x10000000) {
        mesh_store8(0x4a3d09,1);
        key&=0xffffff03;
    }
    uint32_t count=mesh_i8(PC_LIGHT_GRID_COUNT);
    uint32_t i=count;
    while ((int32_t)i>0) {
        g_edx=PC_LIGHT_GRIDS+4*--i;
        if (mesh_word(g_edx)==key) {
            mesh_store8(g_ebx+PC_SECTION_LIGHT_GRID,i);
            return;
        }
    }
    mesh_store8(PC_LIGHT_GRID_COUNT,mesh_byte(PC_LIGHT_GRID_COUNT)+1);
    g_edx=key&0xf0000000;
    mesh_store(PC_LIGHT_GRIDS+4*count,key);
    mesh_store8(g_ebx+PC_SECTION_LIGHT_GRID,count);
}

static void sector_bind(unsigned resume) {
    uint32_t s=resume?g_esp:g_esp-20;
    switch (resume) {
        case 1: goto block;
        case 2: goto animations;
        case 3: goto effect;
        case 4: goto advance;
    }
    MEM32(s+12)=g_ebx;
    g_eax=MEM32(s+24);
    g_ecx=MEM32(s+28)+g_eax;
    MEM32(s+16)=g_ebx=0;
    MEM32(s+28)=g_ecx;
    if (g_eax>=g_ecx) goto finish;
    MEM32(s+8)=g_edi;
    MEM32(s+4)=g_esi;
    MEM32(s)=g_ebp;
block:
    g_esi=mesh_word(g_eax+4);
    g_edi=g_eax+4;
    g_ecx=g_eax;
    MEM32(s+24)=g_eax+g_esi;
    switch (mesh_word(g_ecx)) {
        case 0x53656374:
            sector_base(s);
            break;
        case 0x53635441:
            mesh_store(g_ecx,mesh_word(0x50dc50));
            mesh_store(0x50dc50,g_ecx);
            g_esi=g_ecx+12;
            g_eax=mesh_word(g_ecx+8);
            g_ebp=0;
            g_edi=g_eax*16;
animations:
            sector_animations(s);
            break;
        case 0x534c4658:
effect:
            sector_effect();
            break;
    }
advance:
    g_eax=MEM32(s+24);
    g_ecx=MEM32(s+28);
    if (g_eax<g_ecx) goto block;
    g_ebp=MEM32(s);
    g_esi=MEM32(s+4);
    g_edi=MEM32(s+8);
finish:
    player_sub(g_eax,g_ecx);
    g_ebx=MEM32(s+12);
    g_ecx=MEM32(s+16);
    g_esp=s+24;
}

void fc_guest_sectorbind(void) { sector_bind(0); }
void fc_guest_resume_sectorbind_0(void) { sector_bind(1); }
void fc_guest_resume_sectorbind_1(void) { sector_bind(2); }
void fc_guest_resume_sectorbind_2(void) { sector_bind(3); }
void fc_guest_resume_sectorbind_3(void) { sector_bind(4); }

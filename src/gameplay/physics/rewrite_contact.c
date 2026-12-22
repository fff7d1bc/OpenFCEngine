/* Guest boundary for the player collider, sweep and pending contact
   displacement. Keep the two existing packed transform entry points
   and both radius computations independently selectable. */
#include "gameplay/player/rewrite_player_frame.h"
#include "native_contact.h"
#include "rewrite_contact_layout.h"

static void corners(uint32_t dst,const FcFootprint *f) {
    uint32_t left=f->center_x-f->radius_x,right=f->center_x+f->radius_x;
    uint32_t far_z=f->center_z+f->radius_z,near_z=f->center_z-f->radius_z;
    player_store_half(dst,left);
    player_store_half(dst+4,far_z);
    player_store_half(dst+8,right);
    player_store_half(dst+12,far_z);
    player_store_half(dst+16,right);
    player_store_half(dst+20,near_z);
    player_store_half(dst+24,left);
    for (unsigned j=2;j<32;j+=8) player_store_half(dst+j,f->center_y);
    player_store_half(dst+28,near_z);
}

void fc_guest_player_footprint(void) {
    uint32_t sp=g_esp,instance=MEM32(sp+4),dst=MEM32(sp+8);
    uint32_t blend=MEM32(sp+12),actor=MEM32(sp+16);
    MEM32(sp-12)=g_ebx; MEM32(sp-16)=g_ebp;
    MEM32(sp-20)=g_esi; MEM32(sp-24)=g_edi;
    uint32_t frame=player_signed_half(instance+PC_SHAPE_FRAME);
    uint32_t model=player_word(instance+PC_SHAPE_MODEL);
    uint32_t shape=pc_contact_boxes(player_word(model+PC_MODEL_CONTACT_BOXES),frame);
    uint32_t rz=player_signed_half(shape+PC_BOX_EXTENT+4);
    uint32_t rx=player_signed_half(shape+PC_BOX_EXTENT);
    uint32_t x=player_signed_half(shape+PC_BOX_CENTER);
    uint32_t z=player_signed_half(shape+PC_BOX_CENTER+4);
    FcFootprint f=fc_footprint(x,z,rx,rz,blend);
    MEM32(sp-8)=x;
    MEM32(sp-4)=x-f.radius_x;
    MEM32(sp+8)=x+f.radius_x;
    MEM32(sp+12)=f.center_z-f.radius_z;
    corners(dst,&f);

    /* World-space history is generated before the vertical extent changes. */
    g_ebp=f.radius_x; g_ebx=f.center_z; g_esi=f.radius_z; g_edi=blend;
    g_edx=dst+32;
    g_ecx=(f.center_y&0xffff0000u)|((f.center_z-f.radius_z)&0xffffu);
    g_eax=instance+PC_SHAPE_BASIS;
    player_add(instance,PC_SHAPE_BASIS);
    player_call(FC_ENTRY(fc_guest_model_world),sp-44,4,instance+PC_SHAPE_BASIS,dst,dst+32,4);

    uint32_t collider=player_word(actor+PC_ACTOR_PLAYER)+PC_PLAYER_COLLIDER;
    MEM32(sp+4)=collider;
    player_store_half(collider+PC_SHAPE_HEIGHT,f.height);
    uint32_t state=player_word(actor+PC_ACTOR_PLAYER);
    uint32_t box=player_word(state+PC_PLAYER_BOX)+PC_BOX_FIRST;
    player_store_half(box+PC_BOX_CENTER,x);
    player_store_half(box+PC_BOX_CENTER+2,f.height+f.padding);
    player_store_half(box+PC_BOX_EXTENT+4,f.radius_z);
    player_store_half(box+PC_BOX_EXTENT,f.radius_x);
    player_store_half(box+PC_BOX_CENTER+4,f.center_z);
    player_store_half(box+PC_BOX_EXTENT+2,f.height-f.padding);
    g_eax=f.height; g_ecx=fc_shift_signed(f.volume,8); g_edx=f.height-f.padding;
    g_edi=box; g_ebp=f.radius_x*f.radius_x; g_esi=f.radius_z*f.radius_z;
    player_shift(g_ecx,(f.volume>>7)&1);
    player_call(FC_ENTRY(fc_guest_sqrt_q16),sp-32,1,g_ecx,0,0,0);
    g_ebx=collider;
    player_store(collider+PC_SHAPE_VOLUME_RADIUS,g_eax);
    g_esi=fc_shift_signed(f.area,8);
    uint32_t carry=(g_eax>>3)&1;
    g_eax=fc_shift_signed(g_eax,4);
    player_shift(g_eax,carry);
    player_store_half(box+PC_BOX_VOLUME_RADIUS,g_eax);
    player_call(FC_ENTRY(fc_guest_sqrt_q16),sp-32,1,g_esi,0,0,0);
    g_eax>>=4;
    player_store_half(collider+PC_SHAPE_RADIUS,g_eax);
    player_store_half(box+PC_BOX_RADIUS,g_eax);
    g_edi=MEM32(sp-24); g_esi=MEM32(sp-20);
    g_ebp=MEM32(sp-16); g_ebx=MEM32(sp-12);
    player_add(sp-8,8);
    g_esp=sp+4;
}

static uint32_t local_half(uint32_t p) {
    return ((uint32_t)MEM16(p)^0x8000u)-0x8000u;
}

/* One selected box from fc_guest_queue_contact_response. Transform the actor's
   bound center into the box frame, then rotate the local push back. */
void fc_guest_push_from_contact_box(void) {
    uint32_t sp=g_esp,center=MEM32(sp+8),pose=MEM32(sp+20),inverse=MEM32(sp+24);
    MEM32(sp-36)=g_ebx; MEM32(sp-40)=g_ebp;
    MEM32(sp-44)=g_esi; MEM32(sp-48)=g_edi;
    uint32_t cx=player_word(center);
    uint32_t ox=player_word(pose+PC_BASIS_ORIGIN);
    uint32_t oy=player_word(pose+PC_BASIS_ORIGIN+4);
    uint32_t cy=player_word(center+4);
    uint32_t cz=player_word(center+8);
    uint32_t oz=player_word(pose+PC_BASIS_ORIGIN+8);
    /* The original narrows before rotation. The unused fourth halfword
       in each vector is caller-owned stack residue. */
    MEM16(sp-22)=(uint16_t)fc_shift_signed(cy-oy,4);
    MEM16(sp-24)=(uint16_t)fc_shift_signed(cx-ox,4);
    MEM16(sp-20)=(uint16_t)fc_shift_signed(cz-oz,4);
    g_ebp=pose; g_edi=oy;
    g_eax=inverse; g_ecx=sp-16; g_edx=sp-24;
    player_shift(fc_shift_signed(cz-oz,4),((cz-oz)>>3)&1);
    player_call(FC_ENTRY(fc_guest_model_vector),sp-68,4,inverse,sp-24,sp-16,1);

    uint32_t box=MEM32(sp+16);
    uint32_t bx=player_signed_half(box+PC_BOX_CENTER);
    uint32_t bz=player_signed_half(box+PC_BOX_CENTER+4);
    uint32_t by=player_signed_half(box+PC_BOX_CENTER+2);
    FcVector delta={local_half(sp-16)-bx,local_half(sp-14)-by,local_half(sp-12)-bz};
    uint32_t ry=player_signed_half(box+PC_BOX_EXTENT+2);
    int inside=fc_inside_extent(delta.y,ry);
    uint32_t rx=inside?player_signed_half(box+PC_BOX_EXTENT):0;
    uint32_t rz=inside?player_signed_half(box+PC_BOX_EXTENT+4):0;
    FcContact c=fc_contact_direction(delta,MEM32(sp+28),inside,rx,rz);
    MEM16(sp-32)=(uint16_t)c.push.x;
    MEM16(sp-30)=(uint16_t)c.push.y;
    MEM16(sp-28)=(uint16_t)c.push.z;
    if (!inside) {
        g_ebx=0u-(delta.y>>31);
        g_esi=g_ebx?0u-delta.y:delta.y;
        g_edi=ry;
        g_ecx=delta.x;
        player_sub(g_esi,ry);
    } else {
        g_ebx=g_esi=c.inside_x;
        g_edi=0;
        g_ecx=c.inside_z;
        if (c.inside_x && c.inside_z) player_shift(c.push.x,c.push.x>>31);
        else player_sub(c.inside_x||c.inside_z,0);
    }
    g_edx=sp-8; g_eax=sp-32;
    player_call(FC_ENTRY(fc_guest_model_vector),sp-68,4,pose,sp-32,sp-8,1);

    /* Both components use the same player record and both prior values
       are read before X is written. The radial path rereads after X. */
    g_eax=player_word(MEM32(sp+4)+PC_ACTOR_PLAYER);
    uint32_t x=player_word(g_eax+PC_PLAYER_PUSH_X);
    uint32_t z=player_word(g_eax+PC_PLAYER_PUSH_Z);
    player_store(g_eax+PC_PLAYER_PUSH_X,x+(local_half(sp-8)<<4));
    g_ecx=local_half(sp-4)<<4;
    g_edx=z+g_ecx;
    player_store(g_eax+PC_PLAYER_PUSH_Z,g_edx);
    g_edi=MEM32(sp-48); g_esi=MEM32(sp-44);
    g_ebp=MEM32(sp-40); g_ebx=MEM32(sp-36);
    player_add(sp-32,32);
    g_esp=sp+4;
}

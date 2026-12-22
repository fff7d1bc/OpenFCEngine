/* Transfer the PC effect's initial attributes to its live instance. */
#include "native_cloud.h"
#include "rewrite_cloud_layout.h"
#include "math/native_vector.h"
#include "core/abi/rewrite_mesh_frame.h"

void fc_guest_effectinit(void) {
    uint32_t sp=g_esp,effect=MEM32(sp+4),info=MEM32(sp+8);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    mesh_store8(effect+6,mesh_byte(info+0x15));
    mesh_store8(effect+0x11,mesh_byte(info+0x16));
    mesh_copy(effect+0x34,0x48c158,9);
    for (unsigned i=0;i<12;i+=4) mesh_store(effect+0x28+i,0);
    for (unsigned i=0;i<12;i+=4) mesh_store(effect+0x58+i,0);
    mesh_store16(effect+0x16,fc_effect_duration(mesh_word(info+0x20)));
    mesh_store16(effect+4,fc_effect_duration(mesh_word(info+0x24)));
    mesh_store8(effect+7,mesh_byte(info+0x28));
    mesh_store(effect+0x24,0);
    mesh_store8(effect+0xf,0);
    mesh_store16(effect+0x1a,mesh_half(info+0x32));
    mesh_store8(effect+0x10,0);
    mesh_store16(effect+0x18,mesh_half(info+0x2c));
    mesh_store8(effect+0xe,mesh_byte(info+0x1e));
    unsigned clamp=mesh_byte(effect+6);
    mesh_store(effect,0);
    mesh_store(effect+0x1c,0);
    if (clamp && (int32_t)mesh_i16(effect+4)<0) mesh_store16(effect+4,0);
    g_eax=effect;
    g_ecx=15*mesh_i16(info+0x2a);
    uint32_t ticks=g_ecx*20;
    player_shift(g_edx=ticks>>12,(ticks>>11)&1);
    mesh_store16(effect+0x14,g_edx);
    g_esp=sp+4;
}

void fc_guest_cloudtake(void) {
    g_ecx=MEM32(g_esp+4);
    g_eax=mesh_word(g_ecx+PC_CLOUD_FREE);
    player_test(g_eax);
    if (g_eax) mesh_store(g_ecx+PC_CLOUD_FREE,g_edx=mesh_word(g_eax+PC_CELL_NEXT));
    g_esp+=4;
}

void fc_guest_cloudpush(void) {
    g_eax=MEM32(g_esp+4);
    g_ecx=MEM32(g_esp+8);
    mesh_store(g_ecx+PC_CELL_NEXT,g_edx=mesh_word(g_eax+PC_CLOUD_ACTIVE));
    uint32_t count=mesh_half(g_eax+PC_CLOUD_COUNT);
    player_flags(FK_NARROW(FK_INC,16),count<<16,1u<<16,g_flag_cf);
    mesh_store16(g_eax+PC_CLOUD_COUNT,count+1);
    mesh_store(g_eax+PC_CLOUD_ACTIVE,g_ecx);
    g_esp+=4;
}

void fc_guest_effectslot(void) {
    g_ecx=MEM32(g_esp+4);
    uint32_t slot=mesh_byte(g_ecx+32);
    if (slot && !(mesh_word(g_ecx+36)&0x40000)) {
        g_eax=mesh_word(PC_FX_AGGREGATES+slot*4);
        if (g_eax) {
            player_test(g_eax);
            g_eax=fc_frame_low8(g_eax,mesh_byte(g_eax));
            g_esp+=4;
            return;
        }
    }
    player_flags(FK_NARROW(FK_TEST,24),0,0,0);
    g_eax=fc_frame_low8(g_eax,0);
    g_esp+=4;
}

static void cloud_add16(uint32_t v,uint32_t delta) {
    player_flags(FK_NARROW(FK_ADD,16),v<<16,delta<<16,((v+delta)&65535)<(v&65535));
}

static int cloud_begin(uint32_t s) {
    fc_frame_save(s+16);
    g_edi=MEM32(s+100);
    if (!g_edi) MEM8(s+104)=0;
    g_ebx=MEM32(s+96);
    g_ecx=mesh_word(g_ebx+PC_FX_ATTACHMENT);
    g_edx=g_ecx?mesh_word(g_ecx+PC_FX_LINK_SOURCE):0;
    player_test(g_ecx);
    MEM32(s-4)=g_eax=g_ebx+PC_FX_POSE;
    g_eax=fc_frame_low8(g_eax,mesh_byte(g_ebx+PC_FX_SELECTOR));
    MEM32(s-8)=g_ecx;
    g_ecx=fc_frame_low16(g_ecx,mesh_half(g_ebx+PC_FX_POLICY));
    MEM32(s-12)=1;
    MEM32(s-16)=g_eax;
    MEM32(s-20)=g_ecx;
    MEM32(s-24)=g_edx;
    mesh_call(0x42b397,FC_ENTRY(fc_guest_effectanchor),s-28,6);
    g_edx=mesh_word(g_ebx+PC_FX_DEFINITION);
    MEM32(s+36)=g_eax;
    g_ecx=mesh_i16(g_ebx+132);
    MEM32(s+32)=g_ecx;
    MEM32(s+40)=fc_effect_duration(mesh_word(g_edx+PC_CLOUD_DEF_DURATION));
    int copy_limit=mesh_half(g_ebx+128)==65535;
    MEM32(s+28)=g_eax=mesh_i16(g_ebx+134);
    if (copy_limit) {
        g_edx=fc_frame_low16(g_edx,mesh_half(g_ebx+130));
        mesh_store16(g_ebx+128,g_edx);
    }
    uint32_t limit=mesh_half(g_ebx+130);
    MEM32(s+24)=0;
    g_eax=fc_frame_low16(g_eax,limit-mesh_half(g_ebx+128));
    int16_t count=(int16_t)mesh_half(g_ebx+PC_CLOUD_BURST);
    MEM32(s+16)=g_eax;
    if (count<=0) return 0;
    MEM32(s+96)=g_esi=g_edi;
    return 1;
}

static uint32_t cloud_get(uint32_t s,uint32_t site) {
    MEM32(s-4)=g_ebx;
    mesh_call(site,FC_ENTRY(fc_guest_cloudtake),s-8,1);
    player_test(g_eax);
    return g_eax;
}

static void cloud_clone(uint32_t src,uint32_t dest) {
    mesh_copy(dest,src,PC_CELL_BYTES/4);
    g_esi=src+PC_CELL_BYTES;
    g_edi=dest+PC_CELL_BYTES;
    g_ecx=0;
}

static void cloud_scatter(uint32_t s) {
    mesh_call(0x42b466,FC_ENTRY(fc_guest_rng_draw_secondary),s-4,0);
    g_eax=(g_eax&65535)<<12;
    g_edi=g_eax>>16;
    player_shift(g_edi,(g_eax>>15)&1);
    mesh_call(0x42b478,FC_ENTRY(fc_guest_rng_draw_secondary),s-4,0);
    g_ecx=MEM32(s+28)-MEM32(s+32);
    g_esi=fc_cloud_interpolate(MEM32(s+32),g_ecx,g_eax);
    g_eax=MEM32(s+32);
    uint32_t range=MEM16(s+16);
    player_flags(FK_NARROW(FK_CMP,16),range<<16,0,0);
    if (range) {
        mesh_call(0x42b49f,FC_ENTRY(fc_guest_rng_draw_secondary),s-4,0);
        g_edx=(uint32_t)(int16_t)MEM16(s+16);
        g_eax=((g_eax&4095)*g_edx)>>12;
        uint32_t low=mesh_half(g_ebx+128);
        cloud_add16(g_eax,low);
        MEM32(s+20)=g_eax=fc_frame_low16(g_eax,g_eax+low);
    } else {
        g_eax=fc_frame_low16(g_eax,mesh_half(g_ebx+130));
        MEM16(s+20)=(uint16_t)g_eax;
    }
}

static void cloud_position(uint32_t s) {
    MEM32(s-4)=g_ecx=s+56;
    MEM32(s-8)=0;
    MEM32(s-12)=g_esi;
    MEM32(s-16)=g_edi;
    mesh_call(0x42b4d6,FC_ENTRY(fc_guest_worldbasis),s-20,4);
    g_ecx=MEM32(s+68);
    g_edx=fc_frame_low16(g_edx,mesh_half(g_ebx+160));
    g_esi=MEM32(s+72);
    g_edi=MEM32(s+76);
    MEM32(s+44)=g_eax=g_ecx;
    int16_t spread=(int16_t)g_edx;
    if (!spread) {
        g_ecx=0;
        mesh_store16(g_ebp+PC_CELL_X,0);
        mesh_store16(g_ebp+PC_CELL_Y,0);
    } else if (spread<0) {
        fc_frame_test_value16(g_edx);
        mesh_call(0x42b50d,FC_ENTRY(fc_guest_rng_draw_secondary),s-4,0);
        uint32_t scale=fc_cloud_random_magnitude(g_eax,mesh_i16(g_ebx+160));
        g_eax=MEM32(s+44);
        mesh_store16(g_ebp+PC_CELL_X,fc_cloud_component(g_eax,scale));
        mesh_store16(g_ebp+PC_CELL_Y,g_edx=fc_cloud_component(g_esi,scale));
        g_ecx=fc_cloud_component(g_edi,scale);
    } else {
        mesh_store16(g_ebp+PC_CELL_X,fc_cloud_component(g_ecx,(uint32_t)spread));
        g_edx=mesh_i16(g_ebx+160);
        mesh_store16(g_ebp+PC_CELL_Y,fc_cloud_component(g_esi,g_edx));
        g_edx=mesh_i16(g_ebx+160);
        g_ecx=fc_cloud_component(g_edi,g_edx);
    }
}

static void cloud_velocity(uint32_t s) {
    g_ecx=(uint32_t)(int16_t)MEM16(s+20);
    g_eax=fc_cloud_component(g_eax,g_ecx);
    g_esi=fc_cloud_component(g_esi,g_ecx);
    g_edi=fc_cloud_component(g_edi,g_ecx);
    mesh_store16(g_ebp+PC_CELL_VX,g_eax);
    mesh_store16(g_ebp+PC_CELL_VY,g_esi);
    mesh_store16(g_ebp+PC_CELL_VZ,g_edi);
    g_eax=fc_frame_low16(g_eax,mesh_half(g_ebx+126));
    if ((int16_t)g_eax<0) {
        fc_frame_test_value16(g_eax);
        mesh_call(0x42b5cf,FC_ENTRY(fc_guest_rng_draw_secondary),s-4,0);
        g_eax=fc_cloud_random_magnitude(g_eax,mesh_i16(g_ebx+126));
    }
    mesh_store16(g_ebp+10,g_eax);
    g_ecx=(uint32_t)(int16_t)g_eax;
    uint32_t reciprocal=g_ecx?0x1000000u/g_ecx:0x1000000u;
    mesh_store16(g_ebp+PC_CELL_WEIGHT,reciprocal);
    g_eax=(uint32_t)(int16_t)reciprocal;
    g_edx=fc_cloud_rate(mesh_i16(g_ebx+124),g_eax);
    mesh_store16(g_ebp+PC_CELL_WEIGHT,g_edx);
}

static int cloud_reserve(uint32_t s) {
    g_eax=MEM32(s+100);
    if (g_eax) {
        g_eax=fc_frame_low8(g_eax,MEM8(s+104));
        if (g_eax&255) {
            fc_frame_test_value8(g_eax);
            if (!cloud_get(s,0x42b61b)) return 0;
            cloud_clone(g_ebp,g_eax);
            g_ebp=g_eax;
        }
    }
    /* A failed global reservation still consumes the earlier free-list take. */
    g_eax=mesh_word(PC_CLOUD_TOTAL);
    g_ecx=mesh_byte(g_ebx+162);
    g_edx=mesh_byte(g_ebx+163);
    g_esi=32-g_ecx;
    g_edi=32-g_edx;
    if ((int32_t)g_eax>=FC_CLOUD_LIMIT) return 0;
    mesh_store(PC_CLOUD_TOTAL,g_ecx=g_eax+1);
    return 1;
}

static uint32_t cloud_color(unsigned channel) {
    int reverse=(int16_t)mesh_half(g_ebx+PC_CLOUD_RED_RATE+2*channel)<0;
    return mesh_byte(g_ebx+(reverse?PC_CLOUD_RGB_HIGH:PC_CLOUD_RGB_LOW)+channel);
}

static void cloud_jitter(uint32_t s,uint32_t offset,uint32_t shift,uint32_t site) {
    player_sub(shift,32);
    if ((int32_t)shift>=32) return;
    for (unsigned i=0;i<3;i++) {
        mesh_call(site+13*i,FC_ENTRY(fc_guest_rng_draw_secondary),s-4,0);
        g_ecx=shift;
        g_eax=fc_shift_signed(g_eax,g_ecx&31);
        uint32_t p=g_ebp+offset+2*i;
        uint32_t before=mesh_half(p);
        cloud_add16(before,g_eax);
        mesh_store16(p,before+g_eax);
    }
}

static void cloud_rotate(uint32_t s,uint32_t v,uint32_t site) {
    MEM32(s-4)=1;
    MEM32(s-8)=v;
    MEM32(s-12)=v;
    MEM32(s-16)=g_edi;
    mesh_call(site,FC_ENTRY(fc_guest_model_vector),s-20,4);
}

static void cloud_world(uint32_t s) {
    cloud_jitter(s,PC_CELL_VX,g_esi,0x42b6d1);
    cloud_jitter(s,PC_CELL_X,g_edi,0x42b6fd);
    uint32_t flags=mesh_byte(g_ebx+PC_FX_POLICY_HIGH);
    player_flags(FK_NARROW(FK_TEST,24),flags<<24,1u<<24,0);
    int own=(flags&1)!=0;
    g_edi=own?g_ebx+PC_FX_POSE:MEM32(s+36);
    cloud_rotate(s,g_eax=g_ebp+PC_CELL_VX,own?0x42b735:0x42b76a);
    cloud_rotate(s,g_esi=g_ebp+PC_CELL_X,own?0x42b745:0x42b77a);
    uint32_t origin=own?g_ebx+88:g_edi+36;
    g_eax=mesh_word(origin);
    if (!own) g_eax-=mesh_word(g_ebx+40);
    mesh_store16(g_esi,mesh_half(g_esi)+fc_shift_signed(g_eax,4));
    g_ecx=mesh_word(origin+4);
    if (!own) g_ecx-=mesh_word(g_ebx+44);
    g_ecx=fc_shift_signed(g_ecx,4);
    mesh_store16(g_ebp+PC_CELL_Y,mesh_half(g_ebp+PC_CELL_Y)+g_ecx);
    g_edx=mesh_word(origin+8);
    if (!own) g_edx-=mesh_word(g_ebx+48);
}

static void cloud_age(uint32_t s) {
    g_edx=fc_shift_signed(g_edx,4);
    mesh_store16(g_ebp+PC_CELL_Z,mesh_half(g_ebp+PC_CELL_Z)+g_edx);
    /* Publish the timer before the optional random size draw. The
       continuation ORs the size into the halfword it finds on return. */
    g_eax=MEM32(s+40)&FC_CLOUD_TIME_MASK;
    mesh_store8(g_ebp+PC_CELL_TINT_MASK,0);
    mesh_store16(g_ebp+PC_CELL_AGE_SIZE,g_eax);
    g_eax=fc_frame_low8(g_eax,mesh_byte(g_ebx+PC_CLOUD_SIZE));
    if ((int8_t)g_eax<0) {
        fc_frame_test_value8(g_eax);
        mesh_call(0x42b7c5,FC_ENTRY(fc_guest_rng_draw_secondary),s-4,0);
        g_ecx=0-mesh_i8(g_ebx+PC_CLOUD_SIZE);
        g_edx=g_ecx?g_eax%g_ecx:0;
        if (g_ecx) g_eax/=g_ecx;
        g_edx=((g_edx+1)<<FC_CLOUD_SIZE_SHIFT)&FC_CLOUD_SIZE_MASK;
    } else {
        g_eax=fc_frame_low8(g_eax,g_eax&FC_CLOUD_SIZE_MAX);
        g_edx=fc_frame_low16(g_edx,g_eax&255)<<FC_CLOUD_SIZE_SHIFT;
    }
}

static int cloud_submit(uint32_t s) {
    uint32_t tag=mesh_half(g_ebp+PC_CELL_AGE_SIZE)|g_edx;
    mesh_store16(g_ebp+PC_CELL_AGE_SIZE,tag);
    fc_frame_test_value16(tag);
    MEM32(s-4)=g_ebp;
    MEM32(s-8)=g_ebx;
    mesh_call(0x42b7f2,FC_ENTRY(fc_guest_cloudpush),s-12,2);
    g_ecx=mesh_i16(g_ebx+PC_CLOUD_BURST);
    MEM32(s+24)=g_eax=MEM32(s+24)+1;
    MEM32(s+96)=g_esi=MEM32(s+96)+PC_CELL_BYTES;
    return (int32_t)g_eax<(int32_t)g_ecx;
}

/* Source particles are either templates copied into the free list
 * or freshly initialized in place. Both paths share the live limit,
 * color selection, perturbations, transform and active-list insertion. */
static void cloud_emit(unsigned resume) {
    uint32_t s=resume?g_esp:g_esp-92;
    switch (resume) {
        case 1: goto advance;
        case 2: goto scatter;
        case 3: goto position;
        case 4: goto axis;
        case 5: goto velocity;
        case 6: goto reserve;
        case 7: goto red;
        case 8: goto green;
        case 9: goto blue;
        case 10: goto age;
        case 11: goto submit;
        case 12: goto done;
    }
    if (!cloud_begin(s)) goto done;
    goto source;
advance:
    g_esi=MEM32(s+96);
    g_edi=MEM32(s+100);
source:
    if (g_edi) {
        g_eax=fc_frame_low8(g_eax,MEM8(s+104));
        fc_frame_test_value8(g_eax);
        if (!(g_eax&255)) {
            g_ebp=cloud_get(s,0x42b433);
            if (!g_ebp) goto done;
            cloud_clone(g_esi,g_ebp);
            goto reserve;
        }
        g_ebp=g_esi;
    } else {
        player_test(g_edi);
        g_ebp=cloud_get(s,0x42b454);
        if (!g_ebp) goto done;
    }
scatter:
    cloud_scatter(s);
position:
    cloud_position(s);
axis:
    mesh_store16(g_ebp+PC_CELL_Z,g_ecx);
velocity:
    cloud_velocity(s);
reserve:
    if (!cloud_reserve(s)) goto done;
    g_eax=cloud_color(0);
red:
    mesh_store8(g_ebp+PC_CELL_RED,g_eax);
    g_eax=cloud_color(1);
green:
    mesh_store8(g_ebp+PC_CELL_GREEN,g_eax);
    g_eax=cloud_color(2);
blue:
    mesh_store8(g_ebp+PC_CELL_BLUE,g_eax);
    cloud_world(s);
age:
    cloud_age(s);
submit:
    if (cloud_submit(s)) goto advance;
done:
    fc_frame_return(s+16);
    player_add(s+16,76);
    g_esp=s+96;
}

void fc_guest_cloudemit(void) { cloud_emit(0); }
void fc_guest_resume_cloudemit_0(void) { cloud_emit(1); }
void fc_guest_resume_cloudemit_1(void) { cloud_emit(2); }
void fc_guest_resume_cloudemit_2(void) { cloud_emit(3); }
void fc_guest_resume_cloudemit_3(void) { cloud_emit(4); }
void fc_guest_resume_cloudemit_4(void) { cloud_emit(5); }
void fc_guest_resume_cloudemit_5(void) { cloud_emit(6); }
void fc_guest_resume_cloudemit_6(void) { cloud_emit(7); }
void fc_guest_resume_cloudemit_7(void) { cloud_emit(8); }
void fc_guest_resume_cloudemit_8(void) { cloud_emit(9); }
void fc_guest_resume_cloudemit_9(void) { cloud_emit(10); }
void fc_guest_resume_cloudemit_10(void) { cloud_emit(11); }
void fc_guest_resume_cloudemit_11(void) { cloud_emit(12); }

/* Unlink from the active list, then return the cell to the free list. */
void fc_guest_cloudfade(void) {
    g_edx=MEM32(g_esp+8);
    g_eax=MEM32(g_esp+4);
    g_ecx=MEM32(g_esp+12);
    if (g_edx) MEM32(g_esp-4)=g_esi;
    mesh_store(g_edx?g_edx:g_eax+PC_CLOUD_ACTIVE,mesh_word(g_ecx+PC_CELL_NEXT));
    mesh_store(g_ecx+PC_CELL_NEXT,g_edx=mesh_word(g_eax+PC_CLOUD_FREE));
    uint32_t count=mesh_half(g_eax+PC_CLOUD_COUNT);
    mesh_store16(g_eax+PC_CLOUD_COUNT,count-1);
    player_flags(FK_NARROW(FK_DEC,16),count<<16,1u<<16,0);
    mesh_store(g_eax+PC_CLOUD_FREE,g_ecx);
    g_esp+=4;
}

static void cloud_anchor(uint32_t s) {
    g_edi=MEM32(s+68);
    g_ebp=0;
    g_eax=mesh_word(g_edi+PC_FX_ATTACHMENT);
    if (g_eax) {
        player_sub(g_eax,0);
        g_ecx=mesh_word(g_eax+PC_FX_LINK_SOURCE);
    } else {
        player_test(0);
        g_ecx=0;
    }
    MEM32(s-4)=g_edx=g_edi+PC_FX_POSE;
    g_edx=fc_frame_low16(g_edx,mesh_half(g_edi+PC_FX_POLICY));
    MEM32(s-8)=g_eax;
    g_eax=fc_frame_low8(g_eax,mesh_byte(g_edi+PC_FX_SELECTOR));
    MEM32(s-12)=0;
    MEM32(s-16)=g_eax;
    MEM32(s-20)=g_edx;
    MEM32(s-24)=g_ecx;
    mesh_call(0x42a17b,FC_ENTRY(fc_guest_effectanchor),s-28,6);
    g_esi=mesh_word(g_edi+PC_CLOUD_ACTIVE);
    MEM32(s+44)=g_eax;
}

static void cloud_rates(uint32_t s) {
    g_ebx=MEM32(s+72);
    MEM32(s+24)=0;
    MEM32(s+36)=fc_cloud_ticks(g_ebx<<12);
    FcGlowStep red=fc_cloud_tint_step(mesh_half(g_edi+PC_CLOUD_RED_RATE),g_ebx);
    uint32_t flags=mesh_byte(g_edi+PC_CLOUD_TINT);
    MEM32(s+68)=red.amount;
    g_ecx=red.negative_product;
    if (fc_cloud_tint_mode(flags)!=FC_CLOUD_BUDGET) {
        FcGlowStep green=fc_cloud_tint_step(mesh_half(g_edi+PC_CLOUD_GREEN_RATE),g_ebx);
        FcGlowStep blue=fc_cloud_tint_step(mesh_half(g_edi+PC_CLOUD_BLUE_RATE),g_ebx);
        MEM32(s+20)=green.amount;
        MEM32(s+16)=blue.amount;
        g_ecx=blue.negative_product;
    }
    MEM32(s+32)=mesh_i16(g_edi+PC_CLOUD_ACCELERATION);
    MEM32(s+40)=g_edx=mesh_word(PC_CLOUD_FRAME);
    MEM32(s+28)=0;
}

static void cloud_move(uint32_t s) {
    uint32_t cell=g_esi,step=MEM32(s+36);
    uint32_t next=mesh_word(cell+PC_CELL_NEXT);
    int16_t vy=(int16_t)mesh_half(cell+PC_CELL_VY);
    int16_t weight=(int16_t)mesh_half(cell+PC_CELL_WEIGHT);
    MEM32(s+48)=next;
    int16_t vx=(int16_t)mesh_half(cell+PC_CELL_VX);
    int16_t target_y=(int16_t)mesh_half(g_edi+PC_CLOUD_TARGET_Y);
    int16_t vz=(int16_t)mesh_half(cell+PC_CELL_VZ);
    int16_t target_z=(int16_t)mesh_half(g_edi+PC_CLOUD_TARGET_Z);
    int16_t target_x=(int16_t)mesh_half(g_edi+PC_CLOUD_TARGET_X);
    FcCloudMotion x=fc_cloud_motion(vx,target_x,weight,0,step);
    FcCloudMotion y=fc_cloud_motion(vy,target_y,weight,MEM32(s+32),step);
    FcCloudMotion z=fc_cloud_motion(vz,target_z,weight,0,step);
    uint32_t new_x=mesh_half(cell+PC_CELL_VX)+(x.velocity-(uint32_t)vx);
    uint32_t new_y=mesh_half(cell+PC_CELL_VY)+(y.velocity-(uint32_t)vy);
    uint32_t new_z=mesh_half(cell+PC_CELL_VZ)+(z.velocity-(uint32_t)vz);
    mesh_store16(cell+PC_CELL_VX,new_x);
    mesh_store16(cell+PC_CELL_VY,new_y);
    mesh_store16(cell+PC_CELL_VZ,new_z);
    g_eax=(uint32_t)(int16_t)new_y;
    g_ebp=x.delta;
    g_edx=z.delta;
    g_ecx=MEM32(s+28);
    mesh_store16(cell+PC_CELL_Y,mesh_half(cell+PC_CELL_Y)+y.delta);
    mesh_store16(cell+PC_CELL_X,mesh_half(cell+PC_CELL_X)+x.delta);
    g_ebx=MEM32(s+40)^g_ecx;
    mesh_store16(cell+PC_CELL_Z,mesh_half(cell+PC_CELL_Z)+z.delta);
}

static void cloud_tint(uint32_t s) {
    if (!fc_cloud_tint_due(g_ebx)) return;
    uint32_t mode=mesh_byte(g_edi+PC_CLOUD_TINT);
    uint32_t mask=mesh_byte(g_esi+PC_CELL_TINT_MASK);
    FcCloudTint tint=fc_cloud_tint(mode,mask);
    g_eax=MEM32(s+68);
    if (tint.mode==FC_CLOUD_BUDGET) {
        g_edx=tint.red?~0u:0;
        player_flags(FK_TEST,g_edx,g_eax,0);
        MEM32(s-4)=g_edx&=g_eax;
        MEM32(s-8)=g_esi;
        mesh_call(0x42a332,FC_ENTRY(fc_guest_particle_budget),s-12,2);
        return;
    }
    g_ebp=MEM32(s+16);
    if (tint.mode==FC_CLOUD_REVERSIBLE) {
        if (tint.blue<0) g_ebp=0-g_ebp;
        g_ecx=MEM32(s+20);
        if (tint.green<0) g_ecx=0-g_ecx;
        if (tint.red<0) {
            player_sub(0,g_eax);
            g_eax=0-g_eax;
        } else player_flags(FK_NARROW(FK_TEST,24),mask<<24,8u<<24,0);
        MEM32(s-4)=g_ebp;
        MEM32(s-8)=g_ecx;
    } else {
        MEM32(s-4)=tint.blue?g_ebp:0;
        MEM32(s-8)=g_edx=tint.green?MEM32(s+20):0;
        g_ecx=g_eax;
        uint32_t allow=tint.red?~0u:0;
        player_flags(FK_TEST,allow,g_ecx,0);
        g_eax=allow&g_ecx;
    }
    MEM32(s-12)=g_eax;
    MEM32(s-16)=g_esi;
    MEM32(s-20)=g_edi;
    mesh_call(0x42a39a,FC_ENTRY(fc_guest_particle_rgb),s-24,5);
}

static int cloud_below_floor(uint32_t s) {
    if (!fc_cloud_floor_due(g_ebx) || (mesh_byte(g_edi+PC_FX_POLICY)&FC_CLOUD_SKIP_FLOOR) ||
        (int16_t)mesh_half(g_esi+PC_CELL_VY)>=0) return 0;
    uint32_t basis=MEM32(s+44);
    for (unsigned i=0;i<3;i++) {
        g_ecx=mesh_i16(g_esi+PC_CELL_X+2*i)<<4;
        if (!i) MEM32(s-4)=MEM32(s-8)=MEM32(s-12)=0;
        g_edx=mesh_word(basis+36+4*i);
        player_add(g_edx,g_ecx);
        MEM32(s+52+4*i)=g_edx+=g_ecx;
    }
    MEM32(s-16)=g_eax=s+52;
    mesh_call(0x42a3f3,FC_ENTRY(fc_guest_floorquery),s-20,4);
    g_ecx=MEM32(s+56);
    player_sub(g_ecx,g_eax);
    return (int32_t)g_ecx<(int32_t)g_eax;
}

static void cloud_unlink(uint32_t s,int ground) {
    uint32_t previous=MEM32(s+24);
    if (ground) g_ecx=previous;
    else g_edx=previous;
    MEM32(s-4)=g_esi;
    MEM32(s-8)=previous;
    MEM32(s-12)=g_edi;
    if (ground) mesh_call(0x42a40a,FC_ENTRY(fc_guest_cloudfade),s-16,3);
    else mesh_call(0x42a43f,FC_ENTRY(fc_guest_cloudfade),s-16,3);
    mesh_store(PC_CLOUD_TOTAL,g_eax=mesh_word(PC_CLOUD_TOTAL)-1);
}

/* Only survivors advance the predecessor. A floor removal skips this
   visit's timer read, and the next link was saved before moving. */
static void cloud_expire(uint32_t s) {
    g_ecx=fc_frame_low16(g_ecx,mesh_half(g_esi+PC_CELL_AGE_SIZE));
    uint32_t elapsed=(g_ecx&FC_CLOUD_TIME_MASK)?MEM32(s+72):0;
    FcCloudAge age=fc_cloud_age(g_ecx,elapsed);
    g_eax=age.remaining;
    if (age.expired) {
        player_flags(FK_NARROW(FK_TEST,16),g_eax<<16,g_eax<<16,0);
        cloud_unlink(s,0);
        return;
    }
    MEM32(s+24)=g_esi;
    mesh_store16(g_esi+PC_CELL_AGE_SIZE,age.packed);
}

void fc_guest_cloudstep(void) {
    uint32_t s=g_esp-64;
    fc_frame_save(s+16);
    cloud_anchor(s);
    if (!g_esi && mesh_byte(g_edi+PC_FX_REPEATS)==FC_FX_NO_REPEAT) {
        mesh_store8(g_edi+PC_FX_FLAGS,mesh_byte(g_edi+PC_FX_FLAGS)|FC_FX_REMOVE);
    } else {
        cloud_rates(s);
        while (g_esi) {
            cloud_move(s);
            cloud_tint(s);
            if (cloud_below_floor(s)) cloud_unlink(s,1);
            else cloud_expire(s);
            g_esi=MEM32(s+48);
            g_ecx=++MEM32(s+28);
        }
    }
    g_eax=0;
    fc_frame_return(s+16);
    player_add(s+16,48);
    g_esp=s+68;
}

void fc_guest_pieceinit(void) {
    uint32_t sp=g_esp,s=sp-44;
    player_sub(sp,36);
    MEM32(s+4)=g_esi;
    MEM32(s)=1;
    MEM32(s-4)=136;
    mesh_call(0x4383bb,FC_ENTRY(fc_guest_poolalloc),s-8,2);
    g_esi=g_eax;
    if (g_esi) {
        MEM32(s)=g_edi;
        g_edi=MEM32(s+48);
        MEM32(s-4)=g_edi;
        MEM32(s-8)=g_esi;
        player_test(g_esi);
        mesh_call(0x4383d5,FC_ENTRY(fc_guest_effectinit),s-12,2);
        for (unsigned i=0;i<8;i+=2)
            mesh_store16(g_esi+102+i,mesh_half(g_edi+56+i));
        g_ecx=s+8;
        g_edx=mesh_i16(g_edi+66);
        g_eax=mesh_i16(g_edi+64);
        MEM32(s-4)=g_ecx;
        MEM32(s-8)=0;
        player_sub(0,g_edx);
        MEM32(s-12)=g_edx=0-g_edx;
        MEM32(s-16)=g_eax;
        mesh_call(0x438410,FC_ENTRY(fc_guest_worldbasis),s-20,4);
        g_ecx=fc_shift_signed(MEM32(s+32),4);
        g_edx=fc_shift_signed(MEM32(s+36),4);
        mesh_store16(g_esi+112,g_ecx);
        mesh_store16(g_esi+114,g_edx);
        mesh_store16(g_esi+116,fc_shift_signed(MEM32(s+40),4));
        mesh_store16(g_esi+118,g_ecx=fc_frame_low16(g_ecx,mesh_half(g_edi+68)));
        mesh_store16(g_esi+120,g_edx=fc_frame_low16(g_edx,mesh_half(g_edi+70)));
        mesh_store8(g_esi+124,mesh_byte(g_edi+72));
        mesh_store(g_esi+36,0x4384c0);
        mesh_store8(g_esi+100,mesh_byte(g_edi+52));
        mesh_store8(g_esi+101,g_edx=fc_frame_low8(g_edx,mesh_byte(g_edi+53)));
        mesh_store8(g_esi+122,mesh_byte(g_edi+54));
        mesh_store8(g_esi+123,g_ecx=fc_frame_low8(g_ecx,mesh_byte(g_edi+74)));
        uint32_t time=mesh_byte(g_edi+73);
        mesh_store8(g_esi+125,time<=50?time:50);
        time=mesh_byte(g_esi+125);
        if ((int8_t)time>=0 && !(mesh_byte(g_esi+123)&8)) {
            g_edx=fc_frame_low16(g_edx,time);
            mesh_store16(g_esi+10,time);
        } else mesh_store16(g_esi+10,20);
        mesh_store16(g_esi+8,0);
        g_eax=g_esi;
        g_edi=MEM32(s);
    }
    g_esi=MEM32(s+4);
    player_add(sp-36,36);
    g_esp=sp+4;
}

static uint32_t piece_state(void) { return mesh_word(g_esi+128); }

static void piece_spin(uint32_t s) {
    mesh_call(0x438658,FC_ENTRY(fc_guest_rng_draw_primary),s-4,0);
    mesh_store(piece_state(),1280+8*(g_eax&31));
    g_edi=piece_state();
    int8_t ratio=(int8_t)mesh_byte(g_esi+124);
    mesh_store(g_edi,fc_cloud_gravity(mesh_word(g_edi),ratio));
    uint32_t state=piece_state();
    mesh_store(state,g_ecx=(0-mesh_word(state))<<4);
    g_eax=piece_state();
    g_edi=mesh_i16(g_esi+120);
    g_edx=mesh_i16(g_esi+118);
    mesh_store16(g_eax+4,0);
    g_ecx=piece_state();
    g_edi-=g_edx;
    mesh_store16(g_ecx+6,0);
    if ((int32_t)g_edi>0) {
        player_sub(g_edi,0);
        mesh_call(0x4386c0,FC_ENTRY(fc_guest_rng_draw_primary),s-4,0);
        g_edx=piece_state();
        g_eax=fc_cloud_spin(g_eax,g_edi);
        uint32_t low=mesh_half(g_esi+118);
        uint32_t sum=g_eax+low;
        player_flags(FK_NARROW(FK_ADD,16),g_eax<<16,low<<16,sum>65535);
        mesh_store16(g_edx+8,g_eax=fc_frame_low16(g_eax,sum));
        mesh_call(0x4386de,FC_ENTRY(fc_guest_rng_draw_primary),s-4,0);
        g_ecx=piece_state();
        mesh_store16(g_ecx+10,fc_cloud_spin(g_eax,g_edi)+mesh_half(g_esi+118));
    } else {
        g_edx=piece_state();
        mesh_store16(g_edx+8,mesh_half(g_esi+120));
        g_ecx=piece_state();
        mesh_store16(g_ecx+10,g_edx=fc_frame_low16(g_edx,mesh_half(g_esi+120)));
    }
}

static void piece_speed(uint32_t s) {
    g_eax=mesh_i16(g_esi+108);
    g_ecx=mesh_i16(g_esi+106);
    g_edi=g_eax-g_ecx;
    if ((int32_t)g_edi>0) {
        player_sub(g_edi,0);
        mesh_call(0x43872a,FC_ENTRY(fc_guest_rng_draw_primary),s-4,0);
        g_edx=mesh_i16(g_esi+106);
        g_eax=fc_cloud_spin(g_eax,g_edi)+g_edx;
    }
    if (g_eax) {
        g_ecx=fc_shift_signed(mesh_i16(g_esi+112)*g_eax,8);
        g_edx=piece_state();
        mesh_store(g_edx+12,g_ecx);
        for (unsigned i=1;i<3;i++) {
            g_edx=piece_state();
            g_ecx=fc_shift_signed(mesh_i16(g_esi+112+2*i)*g_eax,8);
            mesh_store(g_edx+12+4*i,g_ecx);
        }
    } else {
        g_eax=piece_state();
        mesh_store(g_eax+12,0);
        g_ecx=piece_state();
        mesh_store(g_ecx+16,0);
        g_edx=piece_state();
        mesh_store(g_edx+20,0);
    }
    if (mesh_half(g_esi+26)&0x104) {
        g_eax=piece_state()+12;
        player_add(g_ebp,4);
        MEM32(s-4)=1;
        MEM32(s-8)=MEM32(s-12)=g_eax;
        MEM32(s-16)=g_ebp+=4;
        mesh_call(0x4387b3,FC_ENTRY(fc_guest_transform_many),s-20,4);
    }
}

/* Inherit a signed fraction of the parent velocity when requested. */
static void piece_impulse(uint32_t s) {
    g_ecx=MEM32(s+24);
    if (!g_ecx || !(mesh_byte(g_ecx+73)&2)) return;
    uint32_t flags=mesh_half(g_esi+26);
    g_eax=0;
    if (flags&512) return;
    g_eax=(mesh_half(g_ecx+64)<<3)&65535;
    if (flags&1024) g_eax=0-g_eax;
    if (!(g_eax&65535)) return;
    g_eax=(uint32_t)(int16_t)g_eax;
    uint32_t actor=g_ecx;
    for (unsigned i=0;i<3;i++) {
        uint32_t v=mesh_word(actor+4+4*i);
        uint32_t slot=piece_state()+12+4*i;
        uint32_t delta=fc_cloud_inherit(v,g_eax);
        uint32_t adjusted=mesh_word(slot)+delta;
        mesh_store(slot,adjusted);
        if (i<2) {
            g_edi=delta;
            g_ebp=adjusted;
        } else {
            g_ecx=delta;
            g_eax=adjusted;
        }
    }
}

static void piece_launch(uint32_t s) {
    piece_spin(s);
    piece_speed(s);
    piece_impulse(s);
    g_edx=mesh_word(g_esi+32);
    if (mesh_word(g_edx+32)) {
        g_eax=piece_state();
        g_ecx=fc_frame_low16(g_ecx,mesh_half(g_esi+22));
        mesh_store16(g_eax+24,g_ecx);
    } else {
        g_edx=piece_state();
        mesh_store16(g_edx+24,0);
    }
    g_eax=fc_frame_low8(g_eax,mesh_byte(g_esi+101));
    mesh_store16(g_esi+12,0);
    mesh_store16(g_esi+22,0);
    mesh_store(g_esi+132,0);
    player_flags(FK_NARROW(FK_CMP,24),g_eax<<24,0,0);
    if (g_eax&255) {
        g_ecx=fc_frame_low8(g_ecx,mesh_byte(g_esi+16))>>1;
        g_edx=mesh_word(g_esi+28);
        player_flags(FK_TEST,g_ecx,1,0);
        MEM32(s-4)=g_ecx&=1;
        MEM32(s-8)=0;
        MEM32(s-12)=g_eax;
        MEM32(s-16)=0;
        MEM32(s-20)=g_edx;
        mesh_call(0x438886,FC_ENTRY(fc_guest_effectbirth),s-24,5);
    }
    g_eax=fc_frame_low8(g_eax,1);
}

void fc_guest_pieceburst(void) {
    uint32_t s=g_esp-16;
    fc_frame_save(s+16);
    g_esi=MEM32(s+20);
    g_ebx=0;
    g_eax=mesh_word(g_esi+28);
    g_ebp=g_eax?mesh_word(g_eax+52):0;
    if (!g_ebp) mesh_store8(g_esi+15,mesh_byte(g_esi+15)|1);
    else {
        MEM32(s-4)=1;
        MEM32(s-8)=28;
        player_sub(g_ebp,0);
        mesh_call(0x43863f,FC_ENTRY(fc_guest_poolalloc),s-12,2);
        mesh_store(g_esi+128,g_eax);
        if (g_eax) {
            player_sub(g_eax,0);
            piece_launch(s);
            fc_frame_return(s+16);
            return;
        }
    }
    g_eax=fc_frame_low8(g_eax,0);
    player_flags(FK_NARROW(FK_TEST,24),0,0,0);
    fc_frame_return(s+16);
}

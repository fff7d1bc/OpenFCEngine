/* Frame-relative model attachments and tracking poses. Geometry is
 * composed in model order before the two independent recoil updates. */
#include "native_attachment.h"
#include "math/native_vector.h"
#include "core/abi/rewrite_simulation_frame.h"

static inline void attach_store(uint32_t p,uint32_t v) { sim_write(p,v,4); }
static inline void attach_half(uint32_t p,uint32_t v) { sim_write(p,v,2); }

static void attach_copy(uint32_t dest,uint32_t src,unsigned count) {
    /* Forward copies must preserve overlapping words. */
    for (unsigned i=0;i<count;++i) attach_store(dest+4*i,sim_word(src+4*i));
}

static uint32_t sample_joint(unsigned offset,unsigned literal) {
    uint32_t v=sim_i16(g_ebx+offset);
    return literal?v:sim_i16(g_edi+2*(v+g_esi));
}

/* The four continuation PCs enter at different stages of the same
 * joint. Preserve inputs that have already been read by the caller. */
static void joint_chain(uint32_t s,unsigned stage) {
    for (;;) {
        if (stage<2) {
            MEM32(s+28)=sim_read(g_ebx,1);
            MEM32(s+32)=g_eax=sim_read(g_ebx+7,1);
            g_edx=sample_joint(18,g_eax&1);
        }
        if (stage<3) {
            g_ecx=sample_joint(16,g_eax&2);
            player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,4u<<24,0);
            unsigned literal=g_eax&4;
            g_eax=sim_i16(g_ebx+14);
            if (!literal) {
                player_add(g_eax,g_esi);
                g_eax=sim_i16(g_edi+2*(g_eax+g_esi));
            }
            MEM32(s-4)=g_ebp=s+36;
            MEM32(s-8)=g_edx;
            MEM32(s-12)=g_ecx;
            MEM32(s-16)=g_eax;
            sim_call(0x441fc4,FC_ENTRY(fc_guest_localbasis),s-20,4);
            g_ecx=(g_ecx&0xffffff00u)|(uint8_t)MEM32(s+32);
            g_eax=sample_joint(8,g_ecx&32);
        }
        if (stage<4) {
            MEM32(s+72)=g_eax<<4;
            MEM32(s+76)=sample_joint(10,g_ecx&16)<<4;
            uint32_t z=sim_i16(g_ebx+12);
            if (g_ecx&8) g_eax=z;
            else {
                g_ecx=z+g_esi;
                g_eax=sim_i16(g_edi+2*g_ecx);
            }
        }
        MEM32(s+80)=g_eax<<4;
        g_edx=48*MEM32(s+28);
        player_shift(g_edx,0);
        g_ebp=s+84+g_edx;
        MEM32(s-4)=4;
        MEM32(s-8)=g_ebp;
        MEM32(s-12)=g_eax=s+36;
        MEM32(s-16)=g_esi=g_ebp-48;
        sim_call(0x442038,FC_ENTRY(fc_guest_transform_many),s-20,4);
        uint32_t parent_x=sim_word(g_esi+36);
        uint32_t x=sim_word(g_ebp+36);
        uint32_t y=sim_word(g_ebp+40);
        g_ecx=sim_word(g_ebp+44);
        attach_store(g_ebp+36,x+parent_x);
        g_edx=sim_word(g_esi+40);
        attach_store(g_ebp+40,y+g_edx);
        g_eax=sim_word(g_esi+44);
        g_ecx+=g_eax;
        attach_store(g_ebp+44,g_ecx);
        /* A terminal part ends processing before either output is copied. */
        uint32_t flags=sim_read(g_ebx+7,1);
        g_eax=(g_eax&0xffffff00u)|flags;
        if (flags&128) break;
        if (MEM32(s+16)==3) {
            attach_copy(MEM32(s+288),g_ebp,12);
            g_edi=MEM32(s+20);
        }
        g_eax=MEM32(s+16);
        if (g_eax==5) {
            attach_copy(MEM32(s+284),g_ebp,12);
            g_ecx=0;
            break;
        }
        g_esi=MEM32(s+24);
        g_ebx+=20;
        MEM32(s+16)=g_eax+1;
        stage=0;
    }
    g_edi=MEM32(s);
    g_esi=MEM32(s+4);
    g_ebp=MEM32(s+8);
    g_ebx=MEM32(s+12);
    player_add(s+16,260);
    g_esp=s+280;
}

void fc_guest_jointpose(void) {
    uint32_t s=g_esp-276;
    uint32_t instance=MEM32(g_esp+4);
    MEM32(s+12)=g_ebx;
    MEM32(s+8)=g_ebp;
    MEM32(s+4)=g_esi;
    uint32_t model=sim_word(instance);
    MEM32(s)=g_edi;
    MEM32(s+16)=1;
    attach_copy(s+84,instance+4,12);
    g_esi=sim_i16(instance+0x48);
    g_edi=sim_word(model+24);
    g_ebx=sim_word(model+20);
    MEM32(s+20)=g_edi;
    MEM32(s+24)=g_esi;
    joint_chain(s,0);
}
void fc_guest_resume_jointpose_0(void) { joint_chain(g_esp,1); }
void fc_guest_resume_jointpose_1(void) { joint_chain(g_esp,2); }
void fc_guest_resume_jointpose_2(void) { joint_chain(g_esp,3); }
void fc_guest_resume_jointpose_3(void) { joint_chain(g_esp,4); }

void fc_guest_attachpose(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    g_ecx=sim_word(g_eax+0xb4);
    player_add(g_eax,40);
    g_eax+=40;
    g_esi=sim_word(g_ecx+0xac);
    MEM32(sp-16)=g_edi=g_esi+0x1c8;
    MEM32(sp-20)=g_ebx=g_esi+0x17c;
    MEM32(sp-24)=g_eax;
    sim_call(0x441ed5,FC_ENTRY(fc_guest_jointpose),sp-28,3);
    uint32_t index=sim_i16(g_esi+0x1c0);
    uint32_t model=sim_word(g_esi+0x178);
    MEM32(sp-16)=g_esi+0x1ac;
    g_edx=sim_word(model+0x34);
    g_ecx=index<<4;
    player_shift(g_ecx,(index>>28)&1);
    MEM32(sp-20)=g_eax=g_edx+g_ecx+8;
    MEM32(sp-24)=g_ebx;
    sim_call(0x441efd,FC_ENTRY(fc_guest_model_point),sp-28,3);
    index=sim_i16(g_esi+0x20c);
    g_eax=sim_word(g_esi+0x1c4);
    MEM32(sp-16)=g_esi+0x1f8;
    g_ecx=sim_word(g_eax+0x34);
    player_shift(index<<4,(index>>28)&1);
    MEM32(sp-20)=g_edx=(index<<4)+g_ecx+8;
    MEM32(sp-24)=g_edi;
    sim_call(0x441f25,FC_ENTRY(fc_guest_model_point),sp-28,3);
    g_edi=MEM32(sp-12);
    g_esi=MEM32(sp-8);
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

static void track_attachment(uint32_t s) {
    uint32_t target=g_ebp;
    uint32_t pitch=0,yaw=0;
    if (target) {
        uint32_t x=sim_word(target+0x5c);
        uint32_t dx=x-sim_word(g_ebx+0x50);
        uint32_t y=sim_word(g_ebx+0x54);
        uint32_t z=sim_word(g_ebx+0x58);
        MEM32(s+24)=g_esi=dx;
        MEM32(s+28)=sim_word(target+0x60)-y;
        MEM32(s+32)=sim_word(target+0x64)-z;
        FcApproximation range=fc_distance2(dx,MEM32(s+32));
        g_ecx=range.major;
        g_eax=range.minor;
        player_add(range.correction,g_ecx);
        MEM32(s-4)=MEM32(s+28);
        MEM32(s-8)=g_edx=g_ecx+range.correction;
        sim_call(0x4471b2,FC_ENTRY(fc_guest_heading),s-12,2);
        pitch=fc_attachment_pitch(g_eax);
    }
    g_edx=sim_i16(g_edi+0xc0);
    g_ecx=pitch-g_edx;
    uint32_t current=g_edx;
    if ((int32_t)g_ecx>=24 || (int32_t)g_ecx<= -24)
        current=sim_i16(g_edi+0xc0);
    attach_half(g_edi+0xc0,fc_attachment_step(current,pitch));
    if (target) {
        player_test(g_ebp);
        MEM32(s-4)=g_esi;
        MEM32(s-8)=g_eax=MEM32(s+32);
        sim_call(0x44721d,FC_ENTRY(fc_guest_heading),s-12,2);
        yaw=fc_attachment_yaw(g_eax,sim_i16(g_edi+0xb0));
    }
    uint32_t prior=sim_i16(g_edi+0xbe);
    attach_half(g_edi+0xbe,fc_attachment_step(prior,yaw));
}

static void proxy_pose(uint32_t s) {
    uint32_t roll=sim_i16(g_edi+0xf0);
    g_ecx=sim_i16(g_edi+0xb0);
    g_eax=sim_i16(g_edi+0xc0);
    g_esi=g_ebx+0x2c;
    MEM32(s-4)=g_esi;
    MEM32(s-8)=roll;
    g_edx=sim_i16(g_edi+0xbe);
    player_add(g_ecx,g_edx);
    MEM32(s-12)=g_eax;
    MEM32(s-16)=(g_ecx+=g_edx);
    MEM32(s+40)=g_esi;
    sim_call(0x4472c2,FC_ENTRY(fc_guest_worldbasis),s-20,4);
    g_edi+=0x78;
    attach_store(g_ebx+0x78,sim_word(g_edi));
    attach_store(g_ebx+0x7c,sim_word(g_edi+4));
    uint32_t z=sim_word(g_edi+8);
    MEM32(s-4)=g_ebx+0x5c;
    g_edx=sim_word(g_ebx+0x28);
    attach_store(g_ebx+0x80,z);
    uint32_t index=sim_i16(g_ebx+0x70);
    MEM32(s+20)=g_ebx+0x28;
    g_eax=sim_word(g_edx+0x34);
    player_shift(index<<4,(index>>28)&1);
    MEM32(s-8)=g_ecx=g_eax+(index<<4)+8;
    MEM32(s-12)=g_esi;
    sim_call(0x4472fe,FC_ENTRY(fc_guest_model_point),s-16,3);
    MEM32(s-4)=g_edx=MEM32(s+44);
    MEM32(s-8)=g_ebx;
    sim_call(0x44730c,FC_ENTRY(fc_guest_attachpose),s-12,2);
}

static void proxy_recoil(uint32_t s) {
    uint32_t state=MEM32(s+16);
    g_ebx=state+0x174;
    g_esi=state+0x1a0;
    for (g_ebp=2;g_ebp;--g_ebp,g_esi+=76,g_ebx+=2) {
        g_edi=sim_i16(g_ebx);
        if ((int32_t)g_edi<=0) continue;
        g_edi-=MEM32(s+44);
        if ((int32_t)g_edi<=0) g_edi=0;
        else {
            uint32_t offset=fc_attachment_recoil(g_edi);
            uint32_t carry=g_edi>88?(g_edi-132)>>28:(0u-g_edi)>>29;
            player_shift(offset,carry&1);
            MEM32(s-4)=g_esi;
            MEM32(s-8)=offset;
            MEM32(s-12)=g_eax=g_esi-12;
            MEM32(s-16)=g_esi;
            sim_call(g_edi>88?0x44734d:0x447365,FC_ENTRY(fc_guest_advance),s-20,4);
        }
        attach_half(g_ebx,g_edi);
    }
}

void fc_guest_proxyupdate(void) {
    uint32_t s=g_esp-36;
    player_sub(g_esp,20);
    MEM32(s+12)=g_ebx;
    g_ebx=MEM32(s+40);
    MEM32(s+8)=g_ebp;
    MEM32(s+4)=g_esi;
    MEM32(s)=g_edi;
    g_edi=sim_word(g_ebx+0xb4);
    attach_store(g_ebx+0x84,sim_word(g_edi+0x84));
    MEM32(s-4)=g_eax=g_ebx+0x50;
    MEM32(s-8)=0;
    MEM32(s-12)=g_ecx=g_edi+40;
    sim_call(0x4470f7,FC_ENTRY(fc_guest_frame_socket),s-16,3);
    uint32_t state=sim_word(g_edi+0xac);
    MEM32(s+16)=state;
    MEM32(s+40)=g_ebp=sim_word(state+0x6c);
    if (g_ebp) {
        uint32_t id=sim_word(state+0x68);
        if (id!=sim_word(g_ebp+8)) {
            attach_store(state+0x6c,0);
            MEM32(s+40)=g_ebp=0;
        }
    }
    track_attachment(s);
    proxy_pose(s);
    proxy_recoil(s);
    g_eax=MEM32(s+16);
    g_esi=MEM32(s+40);
    g_edi=g_eax+0x214;
    player_add(g_eax,0x238);
    g_eax+=0x238;
    attach_copy(g_edi,g_esi,9);
    g_esi+=36;
    g_edi+=36;
    MEM32(s-4)=g_eax;
    MEM32(s-8)=2;
    MEM32(s-12)=g_ecx=MEM32(s+20);
    sim_call(0x44739f,FC_ENTRY(fc_guest_frame_socket),s-16,3);
    g_edi=MEM32(s);
    g_esi=MEM32(s+4);
    g_ebp=MEM32(s+8);
    g_ebx=MEM32(s+12);
    player_add(s+16,20);
    g_esp=s+40;
}

static void arc_components(uint32_t sp) {
    MEM32(sp-36)=g_eax;
    MEM32(sp-40)=65536;
    sim_call(0x44d3c9,FC_ENTRY(fc_guest_heading),sp-44,2);
    MEM32(sp-36)=g_ecx=sp+16;
    MEM32(sp-40)=g_edx=sp+12;
    player_shift(fc_shift_signed(g_eax,12),(g_eax>>11)&1);
    MEM32(sp-44)=g_eax=fc_shift_signed(g_eax,12);
    sim_call(0x44d3dd,FC_ENTRY(fc_guest_sincos),sp-48,3);
    uint32_t horizontal=MEM32(sp+16);
    if (horizontal>>31) MEM32(sp+16)=horizontal=0u-horizontal;
    g_esi=fc_shift_signed(MEM32(sp+4),2);
    uint32_t scaled=fc_shift_signed(horizontal,2)*g_esi;
    player_shift(fc_shift_signed(scaled,12),(scaled>>11)&1);
    MEM32(sp-36)=g_ecx=sp-20;
    MEM32(sp-40)=g_eax=fc_shift_signed(scaled,12);
    sim_call(0x44d405,FC_ENTRY(fc_guest_scale_xy),sp-44,2);
    uint32_t vertical=fc_shift_signed(MEM32(sp+12),2)*g_esi;
    g_eax=MEM32(sp+8);
    attach_store(g_eax,MEM32(sp-20));
    g_edx=MEM32(sp-16);
    g_ecx=fc_shift_signed(vertical,12);
    player_shift(g_ecx,(vertical>>11)&1);
    g_edi=MEM32(sp-32);
    g_esi=MEM32(sp-28);
    attach_store(g_eax+4,g_ecx);
    attach_store(g_eax+8,g_edx);
    g_ebx=MEM32(sp-24);
    g_ebp=MEM32(sp-4);
    g_esp=sp+4;
}

void fc_guest_higharc(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebp;
    g_ebp=sp-4;
    MEM32(sp-24)=g_ebx;
    MEM32(sp-28)=g_esi;
    g_ebx=MEM32(sp+12);
    g_esi=MEM32(sp+16);
    uint32_t x=sim_word(g_ebx);
    uint32_t dx=sim_word(g_esi)-x;
    g_ecx=sim_word(g_esi+8);
    MEM32(sp-20)=dx;
    g_eax=sim_word(g_ebx+8);
    player_sub(g_ecx,g_eax);
    MEM32(sp-16)=(g_ecx-=g_eax);
    MEM32(sp-32)=g_edi;
    MEM32(sp-36)=g_edx=sp-20;
    sim_call(0x44d1b7,FC_ENTRY(fc_guest_planar),sp-40,1);
    uint32_t distance=(int32_t)g_eax<2?2:g_eax;
    uint32_t height=sim_word(g_esi+4);
    height-=sim_word(g_ebx+4);
    MEM32(sp+4)*=300;
    FcArc arc=fc_attachment_arc(MEM32(sp+4),MEM32(sp+20),distance,height);
    g_edi=distance>>1;
    g_esi=arc.coefficient;
    MEM32(sp-12)=height>>31?0u-height:height;
    MEM32(sp-8)=g_esi;
    MEM32(sp+20)=arc.term;
    g_eax=arc.product;
    g_edx=g_eax&0xffff0000u;
    uint32_t value=0x4000u-g_eax;
    g_ecx=value<<2;
    if (g_ecx>>31) g_edi=0;
    else {
        player_shift(g_ecx,(value>>30)&1);
        MEM32(sp-36)=g_ecx;
        sim_call(0x44d2fd,FC_ENTRY(fc_guest_sqrt_q16),sp-40,1);
        g_edi=g_eax;
    }
    g_ebx=g_edi+65536;
    g_ecx=g_esi<<1;
    int positive=(int32_t)g_ecx>0;
    uint32_t divisor;
    if (positive) divisor=g_ecx=fc_shift_signed(g_ecx,1);
    else divisor=g_esi=fc_shift_signed(0u-g_ecx,1);
    uint32_t factor=divisor?0x80000000u/divisor:0;
    MEM32(sp+20)=factor;
    MEM32(sp-12)=g_ebx;
    g_eax=fc_fixed_product(factor,g_ebx);
    g_edx=g_eax&0xffff0000u;
    if (positive) player_test(g_eax);
    else {
        player_sub(0,g_eax);
        g_eax=0u-g_eax;
    }
    arc_components(sp);
}
void fc_guest_resume_higharc_0(void) { arc_components(g_esp+32); }

/* Advance the moving reference point until caught or out of range.
 * The faster case still advances once. Subtract half a step on exit. */
void fc_guest_leadpoint(void) {
    uint32_t sp=g_esp;
    MEM32(sp-16)=g_ebx;
    MEM32(sp-20)=g_ebp;
    MEM32(sp-24)=g_esi;
    MEM32(sp-28)=g_edi;
    uint32_t motion=MEM32(sp+28),direction=MEM32(sp+24);
    uint32_t speed=MEM32(sp+12),point=MEM32(sp+20);
    MEM32(sp+28)=(int32_t)(motion<<4)<(int32_t)speed?8:0;
    g_edi=fc_attachment_lead(sim_word(direction),motion);
    g_ebx=fc_attachment_lead(sim_word(direction+4),motion);
    g_ebp=fc_attachment_lead(sim_word(direction+8),motion);
    for (unsigned i=0;i<12;i+=4) MEM32(sp-12+i)=sim_word(point+i);
    g_esi=0;
    MEM32(sp+12)=speed<<6;
    do {
        ++MEM32(sp+28);
        g_esi+=MEM32(sp+12);
        MEM32(sp-12)+=g_edi;
        MEM32(sp-8)+=g_ebx;
        uint32_t z=MEM32(sp-4);
        player_add(z,g_ebp);
        MEM32(sp-4)=g_eax=z+g_ebp;
        MEM32(sp-32)=g_ecx=MEM32(sp+4);
        MEM32(sp-36)=g_edx=sp-12;
        sim_call(0x44cf83,FC_ENTRY(fc_guest_separation),sp-40,2);
    } while ((int32_t)g_eax>(int32_t)g_esi && (int32_t)g_esi<(int32_t)MEM32(sp+16)
             && MEM32(sp+28)<9);
    g_esi=MEM32(sp+4);
    g_edi=fc_shift_signed(g_edi,1);
    g_ebx=fc_shift_signed(g_ebx,1);
    g_ebp=fc_shift_signed(g_ebp,1);
    uint32_t x=sim_word(g_esi);
    uint32_t y=sim_word(g_esi+4);
    uint32_t dz=MEM32(sp-4)-sim_word(g_esi+8);
    MEM32(sp-12)-=x+g_edi;
    MEM32(sp-8)=g_ecx=MEM32(sp-8)-y-g_ebx;
    MEM32(sp-4)=g_edx=dz-g_ebp;
    player_sub(dz,g_ebp);
    MEM32(sp-32)=g_eax=sp-12;
    sim_call(0x44cfd5,FC_ENTRY(fc_guest_normalize),sp-36,1);
    g_ecx=MEM32(sp+8);
    attach_store(g_ecx,MEM32(sp-12));
    g_eax=MEM32(sp-8);
    g_edx=MEM32(sp-4);
    attach_store(g_ecx+4,g_eax);
    attach_store(g_ecx+8,g_edx);
    g_edi=MEM32(sp-28);
    g_esi=MEM32(sp-24);
    g_ebp=MEM32(sp-20);
    g_ebx=MEM32(sp-16);
    player_add(sp-12,12);
    g_esp=sp+4;
}

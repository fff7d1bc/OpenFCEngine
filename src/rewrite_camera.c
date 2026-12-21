/* Guest boundary. Retain the call frame, scratch values and
   condition operands observed in the two original PC editions. */
#include "recomp_types.h"
#include "native_camera.h"
#include "rewrite_camera.h"

static uint32_t camera_read(uint32_t p) {
    uint32_t v=MEM32(p);
    return v;
}
static void camera_store(uint32_t p,uint32_t v) {
    MEM32(p)=v;
}
static void camera_last(uint32_t kind,uint32_t left,uint32_t right) {
    g_flag_k=kind;
    g_flag_a=left;
    g_flag_b=right;
    g_flag_cf=kind==FK_ADD ? left+right<left : kind==FK_CMP && left<right;
}

void fc_guest_action_sample(void) {
    uint32_t sp=g_esp,bits=MEM32(sp+4),p=MEM32(sp+8);
    int held=(bits&camera_read(p))!=0;
    uint32_t old=camera_read(p+4);
    FcActionSample sample=fc_action_sample(held,old);
    if (sample.write) camera_store(p+4,sample.state);
    g_eax=p;
    g_ecx=held?bits:old;
    if (held) {
        g_edx=sample.state;
        camera_last(FK_TEST,old==2?0u:~0u,3);
    } else camera_last(FK_CMP,old,old==3?3u:2u);
    g_esp=sp+4;
}

void fc_guest_camera_angle(void) {
    uint32_t sp=g_esp;
    FcAngle r=fc_camera_angle(MEM32(sp+4),MEM32(sp+8),MEM32(sp+12));
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_ebp;
    MEM32(sp-12)=g_esi;
    MEM32(sp-16)=g_edi;
    MEM32(sp+4)=r.start;
    g_eax=g_ecx=r.value;
    g_edx=r.remainder;
    switch (r.end) {
    case FC_ANGLE_CHANGED: camera_last(FK_CMP,r.value,r.start); break;
    case FC_ANGLE_EQUAL: camera_last(FK_CMP,r.value,r.target); break;
    case FC_ANGLE_STEP_UP: camera_last(FK_ADD,r.start,r.correction); break;
    case FC_ANGLE_STEP_DOWN: camera_last(FK_CMP,r.start,r.correction); break;
    }
    g_esp=sp+4;
}
void fc_guest_camera_pitch(void) {
    uint32_t sp=g_esp;
    FcPitch r=fc_camera_pitch(MEM32(sp+4));
    MEM32(sp-4)=g_ebp;
    MEM32(sp+4)=r.complement;
    g_eax=r.height;
    g_ecx=r.curve;
    g_edx=r.offset&0xffff0000u;
    camera_last(FK_CMP,r.offset+0xd800u,0x9000);
    g_esp=sp+4;
}
void fc_guest_camera_height(void) {
    uint32_t sp=g_esp,actor=MEM32(sp+4);
    MEM32(sp-4)=g_ebp;
    MEM32(sp-8)=g_ecx;
    MEM32(sp-12)=g_edi;
    uint32_t camera=camera_read(actor+0xac);
    uint32_t y=camera_read(actor+0x54);
    uint32_t anchor=camera_read(camera+0xd4);
    uint32_t error=y-anchor,position=y;
    g_ecx=camera;
    if (!error) {
        camera_store(camera+0xd8,0);
        camera_last(FK_CMP,y,anchor);
    } else {
        MEM32(sp-16)=g_esi;
        MEM32(sp-20)=g_ebx;
        FcHeightDrive adjustment=fc_height_drive(error);
        MEM32(sp+4)=adjustment.scale;
        MEM32(sp-8)=adjustment.square;
        uint32_t speed=camera_read(camera+0xd8);
        if ((speed^adjustment.drive)>>31) camera_store(camera+0xd8,0);
        uint32_t steps=MEM32(sp+12);
        if (!(steps>>31)) for (uint32_t t=0;t<steps;t++) {
            speed=camera_read(camera+0xd8);
            camera_store(camera+0xd8,speed+adjustment.drive);
        }
        speed=camera_read(camera+0xd8);
        uint32_t offset=fc_height_offset(error,speed,MEM32(sp+8));
        g_edx=camera_read(camera+0xd4);
        position=g_edx+offset;
        camera_last(FK_ADD,offset,g_edx);
    }
    camera_store(camera+0xd4,position);
    g_eax=position;
    g_esp=sp+4;
}

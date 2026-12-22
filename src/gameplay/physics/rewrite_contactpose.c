/* Packed collision models, contact responses and terrain alignment. */
#include "native_contactpose.h"
#include "rewrite_contact_layout.h"
#include "rewrite_motion_layout.h"
#include "gameplay/rewrite_session_layout.h"
#include "core/abi/rewrite_simulation_frame.h"

static int point_inside(uint32_t record,uint32_t point,uint32_t x,uint32_t extra) {
    for (unsigned axis=0;axis<3;++axis) {
        uint32_t center=sim_i16(record+PC_BOX_CENTER+2*axis);
        uint32_t value=axis?sim_word(point+4*axis):x;
        uint32_t extent=sim_i16(record+PC_BOX_EXTENT+2*axis);
        if (!fc_contact_point_axis(value,center,extent,extra)) return 0;
    }
    return 1;
}

void fc_guest_pointbox(void) {
    uint32_t sp=g_esp;
    uint32_t count=MEM32(sp+16);
    fc_frame_save(sp);
    uint32_t index=fc_contact_first_box(count);
    uint32_t box=g_ecx=MEM32(sp+4)+index*MEM32(sp+20);
    if ((int32_t)count>0) {
        uint32_t point=MEM32(sp+8),x=sim_word(point);
        while (!point_inside(box,point,x,MEM32(sp+12))) {
            ++index;
            box+=MEM32(sp+20);
            g_ecx=box;
            if (index==count) break;
        }
    }
    g_edx=count;
    g_eax=index;
    if (index==count) player_test(g_eax=UINT32_MAX);
    else player_sub(index,count);
    g_esp=sp+4;
}

static int box_overlap(uint32_t box,const FcContactInterval *bounds) {
    for (unsigned i=0;i<3;i++) {
        uint32_t coord=box+2*i;
        uint32_t position=0;
        if (!i) position=sim_i16(coord);
        uint32_t extent=sim_i16(coord+PC_BOX_EXTENT);
        if (i) position=sim_i16(coord);
        if ((int32_t)bounds[i].upper<=(int32_t)(position-extent)) return 0;
        if ((int32_t)bounds[i].lower>=(int32_t)(sim_i16(coord)+extent)) return 0;
    }
    return 1;
}

void fc_guest_boxaxes(void) {
    uint32_t sp=g_esp;
    uint32_t box=MEM32(sp+8);
    MEM32(sp-104)=g_ebx;
    MEM32(sp-108)=g_ebp;
    MEM32(sp-112)=g_esi;
    uint32_t y=sim_i16(box+PC_BOX_CENTER+2),x=sim_i16(box+PC_BOX_CENTER);
    g_esi=MEM32(sp+4);
    uint32_t width=sim_i16(box+PC_BOX_EXTENT);
    MEM32(sp-116)=g_edi;
    uint32_t z=sim_i16(box+PC_BOX_CENTER+4);
    uint32_t height=sim_i16(box+PC_BOX_EXTENT+2),depth=sim_i16(box+PC_BOX_EXTENT+4);
    uint32_t src=sp-48,dst=sp-96;
    for (unsigned i=0;i<36;i+=4) MEM32(src+i)=0;
    MEM32(src)=width<<4;
    MEM32(src+16)=height<<4;
    MEM32(src+32)=g_eax=depth<<4;
    MEM32(src+36)=x<<4;
    MEM32(src+40)=y<<4;
    MEM32(src+44)=z<<4;
    player_shift(g_eax,(depth>>28)&1);
    MEM32(sp-120)=4;
    MEM32(sp-124)=g_ecx=dst;
    MEM32(sp-128)=g_edx=src;
    MEM32(sp-132)=g_esi;
    sim_call(0x44fb47,FC_ENTRY(fc_guest_transform_many),sp-136,4);
    FcContactInterval bounds[3];
    for (unsigned i=0;i<3;i++) {
        uint32_t p=dst+4*i;
        uint32_t center=sim_word(g_esi+PC_BASIS_ORIGIN+4*i)+MEM32(p+36);
        FcVector radii={MEM32(p),MEM32(p+12),MEM32(p+24)};
        bounds[i]=fc_contact_interval(center,radii);
    }
    MEM32(sp+8)=bounds[0].lower;
    MEM32(sp+4)=bounds[1].lower;
    g_edx=bounds[1].upper;
    uint32_t count=MEM32(sp+16),stride=MEM32(sp+20);
    unsigned skip=fc_contact_first_box(count);
    uint32_t record=MEM32(sp+12)+skip*stride;
    MEM32(sp-100)=count-skip;
    MEM32(sp+12)=0;
    while ((int32_t)MEM32(sp-100)>0) {
        MEM32(sp+12)<<=1;
        if (box_overlap(record,bounds)) MEM32(sp+12)|=1;
        record+=stride;
        --MEM32(sp-100);
    }
    g_ecx=32-count;
    g_eax=MEM32(sp+12)<<(g_ecx&31);
    g_edi=MEM32(sp-116);
    g_esi=MEM32(sp-112);
    g_ebp=MEM32(sp-108);
    g_ebx=MEM32(sp-104);
    player_add(sp-100,100);
    g_esp=sp+4;
}

/* The flight grid has a shared origin and an inclusive last row.
 * Round each row of signed samples before interpolating between rows. */
static uint32_t flight_row(uint32_t p,uint32_t fraction) {
    uint32_t left=sim_i8(p)<<8,right=sim_i8(p+1)<<8;
    return left+fc_flight_blend(left,right,fraction);
}

void fc_guest_flightheight(void) {
    uint32_t sp=g_esp;
    uint32_t p=MEM32(sp+4),origin=sim_word(0x4a3ad8);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    uint32_t z=sim_word(p+8)-origin;
    MEM32(sp-12)=g_edi;
    uint32_t x=sim_word(p)-origin;
    uint32_t column=fc_shift_signed(z,14),row=fc_shift_signed(x,14);
    g_ecx=column;
    g_edx=z&0x3fff;
    g_eax=0x8000;
    player_test(column);
    if (!(column>>31)) {
        uint32_t stride=sim_word(0x4a3adc);
        player_sub(column,stride-2);
        if ((int32_t)column<=(int32_t)(stride-2)) {
            player_test(row);
            if (!(row>>31)) {
                uint32_t limit=sim_word(0x4a3ae0);
                player_sub(row,limit);
                if ((int32_t)row<=(int32_t)limit) {
                    uint32_t start=sim_word(0x4a3ae4)+row*stride+column;
                    g_ecx=flight_row(start,g_edx);
                    uint32_t far_row=flight_row(start+stride,g_edx);
                    uint32_t offset=fc_flight_blend(g_ecx,far_row,x&0x3fff);
                    player_add(offset,g_ecx);
                    g_eax=g_ecx+offset;
                }
            }
        }
    }
    g_esp=sp+4;
}

void fc_guest_footbasis(void) {
    uint32_t sp=g_esp;
    uint32_t roll=sim_i16(MEM32(sp+4)+0xf0);
    uint32_t dst=MEM32(sp+16);
    player_flags(FK_NARROW(FK_TEST,16),roll<<16,roll<<16,0);
    if (roll) {
        MEM32(sp-4)=g_ecx=dst;
        MEM32(sp-8)=g_edx=roll;
        MEM32(sp-12)=0;
        MEM32(sp-16)=g_eax=MEM32(sp+8);
        sim_call(0x4437c5,FC_ENTRY(fc_guest_worldbasis),sp-20,4);
    } else {
        /* Use the supplied direction as-is, including the vertical part. */
        MEM32(sp-4)=g_edi;
        MEM32(sp-8)=g_esi;
        uint32_t direction=MEM32(sp+12);
        g_ecx=g_esi=dst+24;
        MEM32(sp-12)=g_eax=dst;
        MEM32(sp-16)=g_ecx;
        sim_write(dst+24,sim_word(direction),4);
        g_edi=sim_word(direction+4);
        sim_write(dst+28,g_edi,4);
        uint32_t z=sim_word(direction+8);
        sim_write(dst+12,0,4);
        sim_write(dst+16,65536,4);
        sim_write(dst+32,z,4);
        MEM32(sp-20)=g_edx=dst+12;
        sim_write(dst+20,0,4);
        sim_call(0x4437aa,FC_ENTRY(fc_guest_cross),sp-24,3);
        g_esi=MEM32(sp-8);
        g_edi=MEM32(sp-4);
    }
    g_esp=sp+4;
}

static void pose_return(uint32_t s) {
    g_edi=MEM32(s);
    g_esi=MEM32(s+4);
    player_add(s+8,12);
    g_esp=s+24;
}
void fc_guest_resume_vehiclepose_0(void) {
    sim_write(g_esi+0x48,g_edi,4);
    sim_write(g_esi+0x40,g_edi,4);
    sim_write(g_esi+0x38,g_edi,4);
    sim_write(g_esi+0x30,g_edi,4);
    sim_write(g_esi+0x3c,65536,4);
    pose_return(g_esp);
}

static void pose_angles(uint32_t s,uint32_t mode) {
    g_eax=sim_i16(g_esi+0x130);
    g_ecx=sim_i16(g_esi+0x136);
    player_flags(FK_TEST,mode,0xc0000000,0);
    if (mode&0xc0000000) {
        g_eax=sim_word(g_esi+0xb0);
        g_ecx=sim_i16(g_esi+0xb4);
    }
    MEM32(s-4)=g_edi=g_esi+PC_ACTOR_BASIS;
    MEM32(s-8)=g_ecx;
    MEM32(s-12)=g_eax;
    MEM32(s-16)=g_ecx=sim_i16(g_esi+0x12a);
    sim_call(0x424ced,FC_ENTRY(fc_guest_worldbasis),s-20,4);
    uint32_t frame=sim_i16(g_esi+PC_ACTOR_MODEL+PC_SHAPE_FRAME);
    g_ecx=sim_word(g_esi+PC_ACTOR_MODEL);
    MEM32(s-4)=g_esi+PC_ACTOR_BOUND_CENTER;
    g_edx=sim_word(g_ecx+PC_MODEL_CONTACT_BOXES);
    player_shift(frame<<PC_BOX_POSE_SHIFT,(frame>>(32-PC_BOX_POSE_SHIFT))&1);
    MEM32(s-8)=g_eax=pc_contact_boxes(g_edx,frame);
    MEM32(s-12)=g_edi;
    sim_call(0x424d0c,FC_ENTRY(fc_guest_model_point),s-16,3);
}

static void pose_filter(uint32_t s) {
    /* Update the up direction by one quarter of the terrain correction. */
    for (unsigned i=0;i<12;i+=4) {
        uint32_t axis=sim_word(g_esi+0x38+i);
        uint32_t sample=MEM32(s+8+i);
        if (!i) g_edi=sample;
        g_ecx=axis+sample;
        uint32_t mixed=g_ecx+axis*2;
        MEM32(s+8+i)=fc_shift_signed(mixed,2);
        if (i==8) player_shift(MEM32(s+16),(mixed>>1)&1);
    }
    MEM32(s-4)=g_edx=g_esi+PC_ACTOR_BASIS;
    MEM32(s-8)=(g_esi+=0x140);
    MEM32(s-12)=g_eax=s+8;
    sim_call(0x424c74,FC_ENTRY(fc_guest_up_heading),s-16,3);
}

void fc_guest_vehiclepose(void) {
    uint32_t s=g_esp-20;
    MEM32(s+4)=g_esi;
    g_esi=MEM32(s+24);
    MEM32(s)=g_edi;
    g_edx=sim_word(g_esi+0x118);
    uint32_t mode=g_edx;
    if (mode&0x200) {
        g_edi=0;
        player_test(0);
        MEM32(s-4)=0;
        MEM32(s-8)=0;
        if (mode&0x100) {
            MEM32(s-12)=0;
            MEM32(s-16)=g_eax=g_esi+PC_ACTOR_X;
            sim_call(0x424be6,FC_ENTRY(fc_guest_floorquery),s-20,4);
            sim_write(g_esi+PC_ACTOR_Y,g_eax,4);
        } else {
            MEM32(s-12)=g_ecx=s+8;
            MEM32(s-16)=g_edx=g_esi+PC_ACTOR_X;
            sim_call(0x424c1d,FC_ENTRY(fc_guest_floorquery),s-20,4);
        }
    }
    if (mode&0x100) {
        uint32_t z=sim_word(g_esi+0x148);
        sim_write(g_esi+0x4c,z,4);
        sim_write(g_esi+PC_ACTOR_BASIS,z,4);
        uint32_t x=sim_word(g_esi+0x140);
        sim_write(g_esi+0x44,x,4);
        sim_write(g_esi+0x34,g_eax=0u-x,4);
        if (mode&0x200) player_sub(0,x);
        else player_test(g_edi=0);
        g_esp=s;
        fc_guest_resume_vehiclepose_0();
        return;
    }
    if (mode&0x200) pose_filter(s);
    else pose_angles(s,mode);
    pose_return(s);
}

/* Offsets from the saved-register frame. The radial path holds a planar
   vector where the part path keeps a radius. The part loop reuses its
   first two argument slots as a count and a descending selection bit. */
enum {
    PUSH_SAVED=16, PUSH_LOCALS=44, PUSH_FRAME=PUSH_SAVED+PUSH_LOCALS,
    PUSH_DELTA=16, PUSH_RADIUS=PUSH_DELTA, PUSH_INVERSE=24,
    PUSH_ACTOR=PUSH_FRAME+4, PUSH_OTHER=PUSH_FRAME+8,
    PUSH_HITS=PUSH_FRAME+12, PUSH_FLAGS=PUSH_FRAME+16,
    PUSH_REMAINING=PUSH_ACTOR, PUSH_PART_BIT=PUSH_OTHER
};

/* Simple radial contacts and selected parts both set the response
   bit, even when the selection contains no actual contact. */
void fc_guest_resume_queue_contact_response_0(void) {
    uint32_t s=g_esp;
    uint32_t queued=g_esi+PC_MOTION_TURN_QUEUED;
    uint32_t flags=sim_read(queued,1)|0x10;
    sim_write(queued,flags,1);
    g_eax=fc_frame_low8(g_eax,flags);
    fc_frame_restore(s+PUSH_SAVED);
    player_add(s+PUSH_SAVED,PUSH_LOCALS);
    g_esp=s+PUSH_FRAME+4;
}

static void queue_radial_push(uint32_t actor,uint32_t delta) {
    uint32_t state=sim_word(actor+PC_ACTOR_PLAYER);
    g_ecx=MEM32(delta);
    sim_write(state+PC_PLAYER_PUSH_X,sim_word(state+PC_PLAYER_PUSH_X)+g_ecx,4);
    /* The X store precedes the second player lookup and the Z read. */
    g_eax=sim_word(actor+PC_ACTOR_PLAYER);
    g_edx=MEM32(delta+4);
    uint32_t prior=sim_word(g_eax+PC_PLAYER_PUSH_Z);
    player_add(prior,g_edx);
    sim_write(g_eax+PC_PLAYER_PUSH_Z,prior+g_edx,4);
}

static void radial_contact(uint32_t s) {
    uint32_t other=g_edi=MEM32(s+PUSH_OTHER);
    uint32_t actor=g_esi=MEM32(s+PUSH_ACTOR);
    uint32_t delta=s+PUSH_DELTA;
    uint32_t x=sim_word(other+PC_SHAPE_X);
    MEM32(delta)=x-sim_word(actor+PC_ACTOR_X);
    uint32_t z=sim_word(other+PC_SHAPE_Z);
    g_eax=sim_word(actor+PC_ACTOR_Z);
    player_sub(z,g_eax);
    MEM32(delta+4)=g_ecx=z-g_eax;
    g_edx=delta;
    FC_FRAME_INVOKE(sim_call,s,0x4430a8,FC_ENTRY(fc_guest_planar),delta);

    /* The planar child normalizes in place. Clamp penetration before
       applying elapsed time, then scale that same vector in place. */
    uint32_t distance=g_eax;
    uint32_t radius=g_ecx=sim_word(g_edi+PC_SHAPE_VOLUME_RADIUS);
    g_edi=sim_word(g_esi+PC_ACTOR_MODEL+PC_SHAPE_VOLUME_RADIUS);
    uint32_t reach=g_ecx=radius+g_edi;
    uint32_t step=fc_contact_clamp(distance,reach)*sim_word(PC_MISSION_DELTA);
    player_shift(step<<1,step>>31);
    g_edx=delta;
    g_eax=step<<1;
    FC_FRAME_INVOKE(sim_call,s,0x4430e3,FC_ENTRY(fc_guest_scale_xy),g_eax,delta);
    queue_radial_push(g_esi,delta);
}

static void push_selected_part(uint32_t s,uint32_t actor,uint32_t box,uint32_t basis) {
    /* Keep the radius read after the first four argument writes. */
    MEM32(s-4)=MEM32(s+PUSH_FLAGS);
    MEM32(s-8)=g_edx=s+PUSH_INVERSE;
    MEM32(s-12)=basis;
    MEM32(s-16)=box;
    MEM32(s-20)=g_eax=MEM32(s+PUSH_RADIUS);
    MEM32(s-24)=g_ecx=actor+PC_ACTOR_BOUND_CENTER;
    MEM32(s-28)=actor;
    sim_call(0x443192,FC_ENTRY(fc_guest_push_from_contact_box),s-32,7);
}

static void part_contact(uint32_t s) {
    uint32_t other=MEM32(s+PUSH_OTHER);
    uint32_t frame=sim_i16(other+PC_SHAPE_FRAME);
    g_ecx=sim_word(other+PC_SHAPE_MODEL);
    g_ebx=other+PC_SHAPE_BASIS;
    g_ebp=sim_word(g_ecx+PC_MODEL_CONTACT_BOXES);
    MEM32(s-4)=g_eax=s+PUSH_INVERSE;
    MEM32(s-8)=g_ebx;
    g_edx=frame<<PC_BOX_POSE_SHIFT;
    player_shift(g_edx,(frame>>(32-PC_BOX_POSE_SHIFT))&1);
    g_edi=pc_contact_boxes(g_ebp,frame);
    sim_call(0x443135,FC_ENTRY(fc_guest_transpose),s-12,2);

    /* The player's proxy supplies the pose, the player's own model the
       radius. Read it even when the other model has no selected parts. */
    uint32_t actor=g_esi=MEM32(s+PUSH_ACTOR);
    MEM32(s+PUSH_PART_BIT)=1u<<FC_SECOND_PART_TOP;
    uint32_t proxy=sim_word(actor+PC_ACTOR_PROXY);
    uint32_t model=sim_word(actor+PC_ACTOR_MODEL);
    uint32_t pose=sim_i16(proxy+PC_ACTOR_MODEL+PC_SHAPE_FRAME);
    g_ecx=sim_word(model+PC_MODEL_CONTACT_BOXES);
    uint32_t count=sim_word(g_ebp+PC_BOX_COUNT);
    g_eax=count-1;
    player_flags(FK_DEC,count,1,(pose>>(32-PC_BOX_POSE_SHIFT))&1);
    MEM32(s+PUSH_RADIUS)=g_edx=sim_i16(pc_contact_boxes(g_ecx,pose)+PC_BOX_RADIUS);
    if (g_eax>>31) return;
    MEM32(s+PUSH_REMAINING)=count;
    do {
        uint32_t selected=MEM32(s+PUSH_HITS),bit=MEM32(s+PUSH_PART_BIT);
        if (selected&bit) {
            fc_frame_test32(selected,bit);
            push_selected_part(s,g_esi,g_edi,g_ebx);
        }
        g_ecx=sim_word(g_ebp+PC_BOX_STRIDE);
        g_edi+=g_ecx;
        MEM32(s+PUSH_PART_BIT)=g_edx=bit>>1;
        player_flags(FK_DEC,MEM32(s+PUSH_REMAINING),1,bit&1);
        g_eax=--MEM32(s+PUSH_REMAINING);
    } while (g_eax);
}

/* ground_response supplies the overlap mask. A radial second shape
   takes precedence. Otherwise each selected part calls fc_guest_push_from_contact_box.
   Both routes queue force for fc_guest_pending_impulse. */
void fc_guest_queue_contact_response(void) {
    uint32_t s=g_esp-PUSH_FRAME;
    fc_frame_save(s+PUSH_SAVED);
    if (MEM32(s+PUSH_HITS)&FC_SECOND_RADIAL) radial_contact(s);
    else part_contact(s);
    g_esp=s;
    fc_guest_resume_queue_contact_response_0();
}

/* The next sweep starts from the four world-space corners saved here. */
enum { PC_HISTORY_FOOTPRINT=32 };

/* Four sweeps from the previous pose, followed by the four edges.
 * All eight calls intentionally share the same stack. The terrain
 * query can retain its previous contact threshold across rays. */
static void footprint_ray(uint32_t s,uint32_t site,uint32_t start,uint32_t end,uint32_t hit) {
    MEM32(s-4)=0;
    MEM32(s-8)=0;
    MEM32(s-12)=hit;
    MEM32(s-16)=end;
    MEM32(s-20)=start;
    sim_call(site,FC_ENTRY(fc_guest_gridwalk),s-24,5);
    g_ecx=g_esi<<3;
    g_esi=g_ecx|(g_eax&7);
}

void fc_guest_footrays(void) {
    uint32_t s=g_esp-16;
    g_eax=MEM32(s+20);
    MEM32(s+12)=g_ebx;
    MEM32(s+8)=g_ebp;
    MEM32(s+4)=g_esi;
    g_edx=sim_i16(g_eax+PC_ACTOR_HEADING);
    uint32_t state=sim_word(g_eax+PC_ACTOR_PLAYER);
    g_esi=g_eax+PC_ACTOR_BASIS;
    MEM32(s)=g_edi;
    MEM32(s-4)=g_esi;
    MEM32(s-8)=g_ecx=g_eax+PC_MOTION_FACING_X;
    MEM32(s-12)=g_edx;
    MEM32(s-16)=g_eax;
    player_add(state,PC_PLAYER_SUPPORT_HISTORY);
    g_ebp=state+PC_PLAYER_SUPPORT_HISTORY;
    sim_call(0x4436a8,FC_ENTRY(fc_guest_footbasis),s-20,4);
    MEM32(s-4)=4;
    MEM32(s-8)=g_edi=MEM32(s+24);
    MEM32(s-12)=g_ebp;
    MEM32(s-16)=g_esi;
    sim_call(0x4436b9,FC_ENTRY(fc_guest_model_world),s-20,4);

    g_esi=0;
    g_ebp+=PC_HISTORY_FOOTPRINT;
    uint32_t hits=MEM32(s+28);
    player_sub(hits,g_edi);
    g_ebx=hits-g_edi;
    MEM32(s+20)=4;
    do {
        g_eax=g_edi+g_ebx;
        footprint_ray(s,0x4436e0,g_ebp,g_edi,g_eax);
        g_edi+=12;
        player_flags(FK_DEC,MEM32(s+20),1,g_ebp+12<g_ebp);
        g_ebp+=12;
    } while (--MEM32(s+20));

    g_ebp=MEM32(s+24);
    g_ebx=MEM32(s+28)+48;
    for (g_edi=1;g_edi<=4;g_edi++) {
        g_ecx=MEM32(s+24);
        player_flags(FK_TEST,g_edi,3,0);
        g_eax=3*(g_edi&3);
        g_edx=g_ecx+4*g_eax;
        footprint_ray(s,0x44372d,g_ebp,g_edx,g_ebx);
        g_ebx+=12;
        g_ebp+=12;
    }
    player_sub(4,4);
    g_eax=g_esi;
    g_edi=MEM32(s);
    g_esi=MEM32(s+4);
    g_ebp=MEM32(s+8);
    g_ebx=MEM32(s+12);
    g_esp=s+20;
}

/* In contact_responses the frame includes the two extra saved registers.
   The caller supplies the player and the number of actor hits this step. */
enum { SWEEP_PLAYER=180, SWEEP_ACTOR_HITS=184 };

enum SurfacePhase {
    FIRST_RAY, NEXT_RAY, WALL_X, WALL_Z, WALL_SUM, WALL_DIFFERENCE,
    DIAGONAL_Z, STEP_X, STEP_Z, APPLY_CONTACT, ADVANCE_RAY
};

static void contact_return(uint32_t s) {
    g_edi=MEM32(s);
    g_esi=MEM32(s+4);
    player_add(s+8,160);
    g_esp=s+172;
}

/* Inspect rays in reverse. Ignore repeated surfaces before reading
   coordinates, so the last ray cast on a given wall wins. */
static void contact_responses(uint32_t s,enum SurfacePhase phase) {
    for (;;) {
        if (phase<=NEXT_RAY) {
            if (phase==NEXT_RAY) g_eax=MEM32(s+28);
            g_ecx=g_eax&7;
            MEM32(s+28)=g_eax=fc_shift_signed(g_eax,3);
            uint32_t seen=fc_mark_surface(g_edx,g_ecx);
            if (seen==g_edx) phase=ADVANCE_RAY;
            else {
                MEM32(s+24)=seen;
                uint32_t hit_z=sim_word(g_edi);
                uint32_t hit_x=sim_word(g_edi-8);
                sim_write(g_esi+PC_MOTION_TURN_QUEUED,g_ecx,1);
                g_esi=g_ebx-hit_x;
                g_edx=g_ebp-hit_z;
                g_eax=g_ecx-1;
                if (g_eax<4) {
                    FC_SWITCH(0x443668+4*g_eax);
                    phase=(enum SurfacePhase)(WALL_X+g_eax);
                } else phase=STEP_X;
            }
        }
        /* A resumed wall handler already knows the surface from its
           entry point. The separate Z entry has X ready and Z in EAX. */
        if (phase>=WALL_X && phase<=WALL_DIFFERENCE) {
            unsigned surface=phase-WALL_X+1;
            FcWallProjection wall=fc_wall_projection(surface,g_esi,g_edx);
            g_esi=wall.x;
            g_edx=wall.z;
        } else if (phase==DIAGONAL_Z) g_edx=g_eax;
        if (phase<=STEP_X) g_esi=fc_surface_step(g_esi);
        if (phase<=STEP_Z) g_edx=fc_surface_step(g_edx);
        if (phase<=APPLY_CONTACT) {
            /* Any actor contact doubles the wall step once. Add it to the
               push already queued by actor contacts and earlier surfaces. */
            if (MEM32(s+SWEEP_ACTOR_HITS)) { g_esi*=2;g_edx*=2; }
            uint32_t pending=MEM32(s+20);
            g_ecx=sim_word(pending+PC_HISTORY_PUSH_X)+g_esi;
            g_esi=MEM32(s+SWEEP_PLAYER);
            sim_write(pending+PC_HISTORY_PUSH_X,g_ecx,4);
            g_ecx=sim_word(pending+PC_HISTORY_PUSH_Z)+g_edx;
            g_edx=MEM32(s+24);
            sim_write(pending+PC_HISTORY_PUSH_Z,g_ecx,4);
        }
        g_edi-=12;
        g_eax=--MEM32(s+16);
        if (!g_eax) break;
        phase=NEXT_RAY;
    }
    g_ebx=MEM32(s);
    g_ebp=MEM32(s+4);
    contact_return(s+8);
}

void fc_guest_sweep_player_footprint(void) {
    uint32_t s=g_esp-168;
    MEM32(s+4)=g_esi;
    g_esi=MEM32(s+172);
    MEM32(s)=g_edi;
    uint32_t state=sim_word(g_esi+PC_ACTOR_PLAYER);
    MEM32(s-4)=g_eax=s+72;
    MEM32(s-8)=g_ecx=s+24;
    MEM32(s-12)=g_esi;
    player_add(state,PC_PLAYER_SUPPORT_HISTORY);
    MEM32(s+12)=g_edi=state+PC_PLAYER_SUPPORT_HISTORY;
    sim_call(0x4434ba,FC_ENTRY(fc_guest_footrays),s-16,3);

    /* Publish the four vertices even on a clear sweep. */
    uint32_t x=0,z=0;
    for (unsigned i=0;i<48;i+=12) {
        uint32_t vertex=s+24+i;
        uint32_t prev=g_edi+PC_HISTORY_FOOTPRINT+i;
        uint32_t vx=MEM32(vertex);
        g_ecx=MEM32(vertex+4);
        g_edx=MEM32(vertex+8);
        sim_write(prev,vx,4);
        sim_write(prev+4,g_ecx,4);
        sim_write(prev+8,g_edx,4);
        x+=vx;
        z+=g_edx;
    }
    if (!g_eax) { contact_return(s);return; }
    MEM32(s-4)=g_ebp;
    MEM32(s-8)=g_ebx;
    g_ebx=fc_shift_signed(x,2);
    g_ebp=fc_shift_signed(z,2);
    g_edi=s+164;
    g_edx=0;
    MEM32(s+8)=8;
    contact_responses(s-8,FIRST_RAY);
}
void fc_guest_resume_sweep_player_footprint_0(void) { contact_responses(g_esp,NEXT_RAY); }
void fc_guest_resume_sweep_player_footprint_1(void) { contact_responses(g_esp,WALL_X); }
void fc_guest_resume_sweep_player_footprint_2(void) { contact_responses(g_esp,WALL_Z); }
void fc_guest_resume_sweep_player_footprint_3(void) { contact_responses(g_esp,WALL_SUM); }
void fc_guest_resume_sweep_player_footprint_4(void) { contact_responses(g_esp,WALL_DIFFERENCE); }
void fc_guest_resume_sweep_player_footprint_5(void) { contact_responses(g_esp,DIAGONAL_Z); }
void fc_guest_resume_sweep_player_footprint_6(void) { contact_responses(g_esp,STEP_X); }
void fc_guest_resume_sweep_player_footprint_7(void) { contact_responses(g_esp,STEP_Z); }
void fc_guest_resume_sweep_player_footprint_8(void) { contact_responses(g_esp,APPLY_CONTACT); }
void fc_guest_resume_sweep_player_footprint_9(void) { contact_responses(g_esp,ADVANCE_RAY); }

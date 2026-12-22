/* Moving platforms and view-specific effects. */
#include "native_world.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/hud/rewrite_radio_layout.h"
#include "math/native_vector.h"
#include "core/abi/rewrite_mesh_frame.h"

static void screen_attach(uint32_t screen,int remove) {
    FcScreenRange views=fc_screen_range(mesh_byte(screen+160));
    for (unsigned i=views.first;i<views.end;i++) {
        g_eax=mesh_word(0x511fd0+4*i);
        if (!g_eax) continue;
        g_eax=mesh_word(g_eax+172);
        if (g_eax && (!remove || mesh_word(g_eax+768)==screen))
            mesh_store(g_eax+768,remove?0:screen);
    }
    uint32_t end=0x511fd0+4*views.end;
    if (remove) {
        g_edx=end;
        g_ecx=g_eax=0;
        player_test(0);
    } else {
        g_ecx=end;
        g_edx=0;
        player_flags(FK_DEC,1,1,0);
    }
}

void fc_guest_screenbind(void) {
    MEM32(g_esp-4)=g_esi;
    screen_attach(MEM32(g_esp+4),0);
    g_esp+=4;
}

void fc_guest_screendetach(void) {
    MEM32(g_esp-4)=g_ebx;
    MEM32(g_esp-8)=g_esi;
    screen_attach(MEM32(g_esp+8),1);
    g_esp+=4;
}

static void grid_pose(uint32_t s) {
    g_eax=MEM32(s+32);
    g_esi=MEM32(s+24);
    g_edi=MEM32(s+28);
    MEM32(s-4)=g_eax;
    MEM32(s-8)=g_edi;
    MEM32(s-12)=g_esi;
    MEM32(s-16)=2;
    mesh_call(0x430a75,FC_ENTRY(fc_guest_common_actor_method),s-20,4);
    g_edi=mesh_word(g_edi+8);
    g_edx=mesh_i16(g_edi+44);
    g_eax=mesh_i16(g_edi+42);
    MEM32(s-4)=g_esi+44;
    MEM32(s-8)=g_edx;
    MEM32(s-12)=g_eax;
    MEM32(s-16)=g_ecx=mesh_i16(g_edi+40);
    mesh_call(0x430a93,FC_ENTRY(fc_guest_worldbasis),s-20,4);
    player_test(g_ebx=0);
    g_ebp=g_esi+80;
    MEM32(s-4)=MEM32(s-8)=MEM32(s-12)=0;
    MEM32(s-16)=g_ebp;
    mesh_call(0x430aa4,FC_ENTRY(fc_guest_floorquery),s-20,4);
    uint32_t y=g_eax+(mesh_i16(g_edi+46)<<4);
    mesh_store8(g_esi+160,0);
    mesh_store(g_esi+84,y);
    uint32_t x=mesh_word(g_ebp);
    y=mesh_word(g_ebp+4);
    mesh_store16(g_esi+164,0xfff6);
    mesh_store(g_esi+92,x);
    uint32_t z=mesh_word(g_ebp+8);
    mesh_store(g_esi+96,y);
    uint32_t flags=mesh_word(g_esi+36);
    mesh_store(g_esi+100,z);
    mesh_store(g_esi+36,(flags&0xffffdcf7)|0x320005);
    mesh_store8(g_esi+161,mesh_byte(g_edi+48));
}

void fc_guest_gridinit(void) {
    uint32_t s=g_esp-16;
    fc_frame_save(s+16);
    grid_pose(s);
    uint32_t w=fc_grid_half(mesh_i16(g_edi+36));
    uint32_t h=fc_grid_half(mesh_i16(g_edi+38));
    MEM32(s+32)=w;
    for (unsigned i=0;i<15;i++) {
        mesh_store16(g_esi+174+8*i,0);
        mesh_store16(g_esi+172+8*i,0);
    }
    for (unsigned i=0;i<5;i++) {
        uint32_t p=g_esi+168+i*24;
        mesh_store16(p,w);
        mesh_store16(p+8,0);
        mesh_store16(p+16,0-w);
    }
    uint32_t half=fc_grid_half(h);
    for (unsigned i=0;i<3;i++) {
        uint32_t p=g_esi+170+i*8;
        mesh_store16(p,h);
        mesh_store16(p+24,half);
        mesh_store16(p+48,0);
        mesh_store16(p+72,0-half);
        mesh_store16(p+96,0-h);
    }
    g_edi=h;
    g_ebp=half;
    g_eax=MEM32(s+32);
    g_edx=h*h;
    uint32_t sum=g_eax*g_eax+g_edx;
    MEM32(s-4)=g_ecx=fc_shift_signed(sum,8);
    player_shift(g_ecx,(sum>>7)&1);
    mesh_call(0x430b98,FC_ENTRY(fc_guest_sqrt_q16),s-8,1);
    mesh_store16(g_esi+162,g_eax>>4);
    player_test(g_eax=0);
    fc_frame_return(s+16);
}

static void grid_uv(uint32_t offset) {
    uint32_t cmd=g_ecx;
    if ((int32_t)mesh_word(0x511f90)>0) {
        g_edx=(offset>>31)*63;
        uint32_t u=offset&63,v=fc_grid_row(offset);
        mesh_store8(cmd+14,u);
        mesh_store8(cmd+8,u);
        mesh_store8(cmd+12,u+32);
        mesh_store8(cmd+11,v);
        mesh_store8(cmd+9,v);
        player_flags(FK_NARROW(FK_ADD,24),v<<24,12u<<24,(v&255)>243);
        mesh_store8(cmd+10,u+32);
        g_eax=fc_frame_low8(v,v+12);
        mesh_store8(cmd+15,g_eax);
        mesh_store8(cmd+13,g_eax);
    } else {
        uint32_t step=(int32_t)offset<224?32:31;
        mesh_store8(cmd+14,offset);
        mesh_store8(cmd+8,offset);
        player_add(offset,step);
        mesh_store8(cmd+12,offset+step);
        mesh_store8(cmd+10,offset+step);
        g_eax=fc_frame_low8(offset+step,12);
        mesh_store8(cmd+11,0);
        mesh_store8(cmd+9,0);
        mesh_store8(cmd+15,12);
        mesh_store8(cmd+13,12);
    }
}

static void grid_submit(uint32_t sp) {
    uint32_t cmd=g_ecx=mesh_word(FC_DRAW_CURSOR);
    mesh_store(FC_DRAW_CURSOR,cmd+FC_DRAW_PACKET_BYTES);
    mesh_store8(cmd+4,0x84);
    mesh_store8(cmd+6,0);
    mesh_store8(cmd+5,7);
    mesh_store(cmd+16,MEM32(sp+4));
    uint32_t layer=mesh_word(PC_RADIO_FRAME);
    mesh_store8(cmd+7,13);
    mesh_store(cmd+20,layer);
    g_edx=MEM32(sp+16);
    uint32_t p=g_edx+8*g_eax;
    mesh_store(cmd+40,mesh_word(p));
    mesh_store(cmd+44,mesh_word(p+8));
    mesh_store(cmd+48,mesh_word(p+32));
    mesh_store(cmd+52,mesh_word(p+24));
    int16_t tr=(int16_t)mesh_half(p+12);
    int16_t tl=(int16_t)mesh_half(p+4);
    int16_t bl=(int16_t)mesh_half(p+28);
    int16_t br=(int16_t)mesh_half(p+36);
    mesh_store(cmd,fc_grid_depth(tl,tr,bl,br));
    grid_uv(MEM32(sp+8));
}

void fc_guest_gridtile(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+12);
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    uint32_t p=MEM32(sp+20)+g_eax;
    g_ecx=mesh_byte(p+3);
    g_ecx|=mesh_byte(p+1);
    g_ecx|=mesh_byte(p+4);
    MEM32(sp-12)=g_edi;
    g_edx=mesh_byte(p);
    g_ecx|=g_edx;
    player_flags(FK_NARROW(FK_TEST,24),g_ecx<<24,1u<<24,0);
    if (!(g_ecx&1)) {
        player_sub(g_ecx,192);
        if (g_ecx==192) grid_submit(sp);
    }
    g_esp=sp+4;
}

/* The four command pairs are compacted by the common actor callback.
 * Consume a recognized command at the same slot. Unrelated commands
 * remain in the queue. */
static int world_queue_start(uint32_t s) {
    fc_frame_save(s+16);
    g_esi=MEM32(s+20);
    g_ebp=0;
    g_ecx=mesh_byte(g_esi+12);
    g_eax=g_esi+12;
    player_test(g_ecx);
    if (!g_ecx) return 0;
    g_edi=g_eax;
    return 1;
}

static int world_queue_next(void) {
    player_sub(g_ebp,4);
    if ((int32_t)g_ebp>=4) return 0;
    g_ecx=mesh_byte(g_edi);
    player_test(g_ecx);
    return g_ecx!=0;
}

static void screen_command(void) {
    if (g_ecx==75) {
        g_ecx=g_eax>>3;
        g_eax&=7;
        player_sub(g_ecx,8);
        if (g_ecx>=8) return;
        g_ebx=mesh_word(g_esi+164);
        g_ecx*=3;
        g_eax<<=g_ecx;
        g_edx=(g_ebx&~(7u<<g_ecx))|g_eax;
        mesh_store(g_esi+164,g_edx);
        player_test(g_edx);
    } else {
        g_ecx=g_eax>>5;
        g_eax&=31;
        uint32_t slot=g_esi+168+g_ecx;
        uint32_t value=(mesh_byte(slot)&0xe0)|g_eax;
        g_edx=fc_frame_low8(g_edx,value);
        player_flags(FK_NARROW(FK_TEST,24),value<<24,value<<24,0);
        mesh_store8(slot,value);
    }
}

void fc_guest_screenqueue(void) {
    uint32_t s=g_esp-16;
    if (world_queue_start(s)) {
        do {
            g_eax=mesh_byte(g_edi+1);
            if (g_ecx==75 || g_ecx==76) {
                screen_command();
                MEM32(s-4)=g_ebp;
                MEM32(s-8)=g_esi;
                mesh_call(0x431126,FC_ENTRY(fc_guest_remove_pair),s-12,2);
            } else {
                g_ecx-=76;
                ++g_ebp;
                g_edi+=2;
            }
        } while (world_queue_next());
    }
    fc_frame_return(s+16);
}

static void lift_pause(void) {
    uint32_t enabled=g_eax;
    g_eax=mesh_byte(g_esi+198);
    if (enabled) {
        player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,0xfdu<<24,0);
        g_eax&=0xfd;
    } else {
        g_eax|=2;
        player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,g_eax<<24,0);
    }
    mesh_store8(g_esi+198,g_eax);
}

static void lift_command(uint32_t s) {
    g_ecx=0;
    if (g_eax>10) {
        /* Direct placement updates the attached model immediately. */
        uint32_t point=mesh_i16(g_esi+112);
        uint32_t target=g_eax-11;
        mesh_store(g_esi+192,g_ebx);
        mesh_store8(g_esi+202,target);
        uint32_t y=mesh_word(g_esi+160+4*target);
        MEM32(s-4)=g_esi+92;
        mesh_store(g_esi+84,y);
        uint32_t model=mesh_word(g_esi+40);
        g_ecx=mesh_word(model+52);
        player_shift(point<<4,(point>>28)&1);
        MEM32(s-8)=g_edx=(point<<4)+g_ecx+8;
        MEM32(s-12)=g_eax=g_esi+44;
        mesh_call(0x4307b2,FC_ENTRY(fc_guest_model_point),s-16,3);
        return;
    }
    if (g_eax) {
        g_ecx=mesh_word(g_esi+192);
        --g_eax;
        player_test(g_ecx);
        if ((int32_t)g_ecx<=0) return;
        g_ecx=mesh_i8(g_esi+201);
        player_sub(g_ecx,g_eax);
        if (g_ecx==g_eax) return;
        g_edx=fc_lift_direction(g_ecx,g_eax);
        player_flags(FK_INC,g_edx-1,1,g_ecx<g_eax);
        mesh_store8(g_esi+202,g_eax);
        mesh_store8(g_esi+203,g_edx);
    } else player_test(0);
    mesh_store(g_esi+192,g_ebx);
}

static void lift_queue(unsigned resume) {
    uint32_t s=resume?g_esp:g_esp-16;
    if (resume==1) goto command;
    if (resume==2) goto consume;
    if (resume==3) goto next;
    if (!world_queue_start(s)) goto done;
    g_ebx=~0u;
command:
    g_eax=mesh_byte(g_edi+1);
    if (g_ecx==82) lift_command(s);
    else if (g_ecx==83) {
        g_ecx=0;
        lift_pause();
    } else {
        g_ecx-=83;
        ++g_ebp;
        g_edi+=2;
        goto next;
    }
consume:
    MEM32(s-4)=g_ebp;
    MEM32(s-8)=g_esi;
    mesh_call(0x4307ee,FC_ENTRY(fc_guest_remove_pair),s-12,2);
next:
    if (world_queue_next()) goto command;
done:
    fc_frame_return(s+16);
}

void fc_guest_liftqueue(void) { lift_queue(0); }
void fc_guest_resume_liftqueue_0(void) { lift_queue(1); }
void fc_guest_resume_liftqueue_1(void) { lift_queue(2); }
void fc_guest_resume_liftqueue_2(void) { lift_queue(3); }

static int lift_ready(uint32_t s) {
    g_edx=fc_frame_low8(g_edx,mesh_byte(g_esi+198));
    if (g_edx&2) return 0;
    uint32_t wait=mesh_half(g_esi+196);
    if ((int16_t)wait>0) {
        mesh_store16(g_esi+196,wait-1);
        return 0;
    }
    MEM8(s+16)=0;
    for (unsigned i=0;i<2;i++) {
        uint32_t player=mesh_word(0x511fd0+4*i);
        if (!player || mesh_word(player+196)!=g_esi) continue;
        uint32_t state=mesh_word(player+172);
        g_ebx=mesh_word(state+64);
        if (!g_ebx) {
            MEM8(s+16)=1;
            break;
        }
    }
    g_ecx=MEM32(s+20);
    uint32_t countdown=mesh_word(g_esi+192);
    g_ebx=fc_frame_low8(g_ebx,g_edx&5);
    if ((int32_t)countdown<0) return 1;
    if (g_ebx&255) {
        if (!MEM8(s+16) || (g_edx&4)) return 0;
    } else if (countdown) {
        countdown-=g_ecx;
        mesh_store(g_esi+192,countdown);
        if ((int32_t)countdown>0) return 0;
    } else if (!MEM8(s+16)) return 0;
    mesh_store(g_esi+192,~0u);
    return 1;
}

static void lift_arrive(uint32_t s) {
    g_ecx=mesh_word(g_esi+160+4*g_eax);
    mesh_store(g_esi+84,g_ecx);
    if (g_ebx&255) mesh_store(g_esi+192,1);
    else mesh_store(g_esi+192,g_ecx=mesh_word(g_esi+172+4*g_eax));
    mesh_store8(g_esi+201,g_eax);
    if (g_edx&255) {
        g_eax=mesh_word(g_esi+36);
        mesh_store8(g_esi+33,0);
        if (g_eax&0x400000) {
            player_flags(FK_TEST,g_eax,0x400000,0);
            g_edx=mesh_i8(g_esi+34);
            g_eax=mesh_word(g_esi+8);
            MEM32(s-4)=g_edx;
            MEM32(s-8)=g_eax;
            mesh_call(0x4306b7,FC_ENTRY(fc_guest_channelstop),s-12,2);
            mesh_store(g_esi+36,g_eax=mesh_word(g_esi+36)&0xffbfffff);
        }
    }
    g_eax=fc_frame_low8(g_eax,mesh_byte(g_esi+205));
    if (g_eax&255) {
        g_ecx=mesh_word(g_esi+88);
        g_edx=mesh_word(g_esi+80);
        MEM32(s-4)=~0u;
        MEM32(s-8)=g_ecx;
        player_flags(FK_TEST,g_eax,255,0);
        MEM32(s-12)=g_edx;
        MEM32(s-16)=g_eax&=255;
        mesh_call(0x4306e4,FC_ENTRY(fc_guest_soundpoint),s-20,4);
    }
}

static void lift_move(uint32_t s) {
    g_edx=fc_frame_low8(g_edx,mesh_byte(g_esi+204));
    int rising=mesh_byte(g_esi+203)==1;
    g_eax=mesh_i8(g_esi+202);
    mesh_store8(g_esi+33,g_edx);
    uint32_t rate=mesh_word(g_esi+(rising?184:188));
    uint32_t height=fc_lift_height(mesh_word(g_esi+84),rate,g_ecx,rising);
    mesh_store(g_esi+84,height);
    g_ebp=mesh_word(g_esi+160+4*g_eax);
    if (fc_lift_reached(height,g_ebp,rising)) {
        uint32_t next=g_eax+(rising?1:-1u);
        int turn=rising?(int8_t)next>=(int8_t)mesh_byte(g_esi+200):(int8_t)next<0;
        mesh_store8(g_esi+202,next);
        if (turn) {
            mesh_store8(g_esi+203,rising?2:1);
            mesh_store8(g_esi+202,g_eax+(rising?-1u:1));
        }
    }
    if (g_eax!=mesh_i8(g_esi+202)) lift_arrive(s);
    uint32_t point=mesh_i16(g_esi+112);
    g_edx=mesh_word(g_esi+40);
    MEM32(s-4)=g_esi+92;
    g_esi+=44;
    g_eax=mesh_word(g_edx+52);
    player_shift(point<<4,(point>>28)&1);
    MEM32(s-8)=g_ecx=(point<<4)+g_eax+8;
    MEM32(s-12)=g_esi;
    mesh_call(0x430706,FC_ENTRY(fc_guest_model_point),s-16,3);
}

void fc_guest_liftstep(void) {
    uint32_t s=g_esp-12;
    MEM32(s+8)=g_ebx;
    MEM32(s+4)=g_ebp;
    MEM32(s)=g_esi;
    g_esi=MEM32(s+16);
    g_eax=fc_frame_low8(g_eax,mesh_byte(g_esi+12));
    if (g_eax&255) {
        player_flags(FK_NARROW(FK_TEST,24),g_eax<<24,g_eax<<24,0);
        MEM32(s-4)=g_esi;
        mesh_call(0x43050f,FC_ENTRY(fc_guest_liftqueue),s-8,1);
    }
    if (lift_ready(s)) lift_move(s);
    g_esi=MEM32(s);
    g_ebp=MEM32(s+4);
    g_ebx=MEM32(s+8);
    player_test(g_eax=0);
    g_esp=s+16;
}

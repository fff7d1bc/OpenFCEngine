/* Shared PC channel evaluator. The material and surface lists differ
 * in time accumulation, register layout and stack scratch. */
#include "native_lighting.h"
#include "math/native_vector.h"
#include "rewrite_lighting.h"
#include "core/abi/rewrite_kinematics_frame.h"

enum {
    SCENE_CLOCK=0x511ee4, PALETTES=0x4a057c, SURFACES=0x4a0580, MATERIALS=0x50dc50,
    LIGHT_BYTES=0x4a3078, REMAINING=0x4a3b08, PEAKS=0x4a3c08, GRID_CLOCK=0x4a3d08
};

void fc_guest_uvoffset(void) {
    uint32_t speed=MEM32(g_esp+4);
    if (!speed) player_test(g_eax=0);
    else {
        FcUv uv=fc_uv_offset(speed,kin_read(SCENE_CLOCK,4));
        g_eax=uv.offset;
        if ((int32_t)speed>32) player_flags(FK_TEST,uv.phase,28,0);
        else {
            g_edx=uv.remainder;
            g_ecx=28;
            if (speed>>31) player_sub(27,g_edx);
            else player_shift(fc_shift_signed(uv.phase,6),(uv.phase>>5)&1);
        }
    }
    g_esp+=4;
}

void fc_guest_keyframes(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_esi;
    uint32_t node=MEM32(sp+4);
    if (node) {
        MEM32(sp-8)=g_edi;
        MEM32(sp-12)=g_ebp;
        MEM32(sp-16)=g_ebx;
        do {
            g_eax=kin_read(node+8,4);
            uint32_t palette=kin_read(node+4,4);
            if ((int32_t)g_eax>0) {
                MEM32(sp+4)=g_eax;
                do {
                    uint32_t rate=kin_read(node+13,1);
                    uint32_t dest=palette+12*kin_read(node+12,1);
                    g_ecx=fc_palette_phase(rate,MEM32(sp+8));
                    for (unsigned c=0;c<3;c++) {
                        uint32_t lo=kin_read(node+14+c,1),hi=kin_read(node+17+c,1);
                        FcTint tint=fc_palette_value(lo,hi,g_ecx);
                        g_edx=tint.bias;
                        kin_write(dest+5+c,tint.byte,1);
                    }
                    g_eax=MEM32(sp+4)-1;
                    MEM32(sp+4)=g_eax;
                } while (g_eax);
            }
            node=kin_read(node,4);
        } while (node);
        g_ebx=MEM32(sp-16);
        g_ebp=MEM32(sp-12);
        g_edi=MEM32(sp-8);
    }
    player_test(0);
    g_esi=MEM32(sp-4);
    g_esp=sp+4;
}

static void decay_grid(uint32_t sp) {
    uint32_t carry=kin_read(GRID_CLOCK,4)&255;
    g_eax=fc_grid_decay(MEM32(sp+4),carry);
    MEM32(sp+4)=g_eax;
    /* Low bits of the quotient, including on the next visit. */
    g_edx=g_eax&3;
    kin_write(GRID_CLOCK,g_edx,1);
    g_esi=PEAKS+2;
    g_edi=64;
    static const uint32_t draws[]={0x450eb1,0x450ece,0x450eee,0x450f0e};
    for (unsigned i=0;i<256;i+=4) {
        uint32_t one=kin_read(REMAINING+i+1,1);
        g_ebx=kin_read(REMAINING+i,1)-g_eax;
        MEM32(sp-12)=one-g_eax;
        MEM32(sp-8)=kin_read(REMAINING+i+2,1)-g_eax;
        g_ecx=kin_read(REMAINING+i+3,1)-g_eax;
        MEM32(sp-4)=g_ecx;
        for (unsigned j=0;j<4;j++) {
            uint32_t slot=sp-16+4*j;
            uint32_t value=j?(g_ecx=MEM32(slot)):g_ebx;
            if ((int32_t)value>=0) continue;
            player_test(value);
            kin_call(draws[j],FC_ENTRY(fc_guest_rng_draw_primary),sp-32,0);
            uint32_t peak=64+(g_eax&63);
            kin_write(PEAKS+i+j,peak,1);
            if (j==0) g_ebx=2*peak;
            else {
                if (j==2) g_ecx=2*peak;
                if (j==3) g_edx=2*peak;
                if (j>=2) g_eax=MEM32(sp+4);
                MEM32(slot)=2*peak;
            }
            if (j<2) g_eax=MEM32(sp+4);
        }
        g_ecx=fc_frame_low8(g_ecx,MEM8(sp-12));
        g_edx=fc_frame_low8(g_edx,MEM8(sp-8));
        kin_write(REMAINING+i+1,g_ecx,1);
        g_ecx=fc_frame_low8(g_ecx,MEM8(sp-4));
        kin_write(REMAINING+i,g_ebx,1);
        kin_write(REMAINING+i+2,g_edx,1);
        kin_write(REMAINING+i+3,g_ecx,1);
        g_esi+=4;
        --g_edi;
    }
}

enum ChannelStage {
    BEGIN_LIST,BEGIN_RECORD,FORWARD,BOUNCE,BACKWARD,RANDOM_FRAME,PERIODIC,
    WAVE_CALL,CHECK_COPY,COPY_FRAME,NEXT_RECORD,NEXT_LIST,FINISH_LIST
};

static void discrete_frame(int material,enum ChannelStage mode,uint32_t sp) {
    uint32_t p=g_esi;
    if (mode==RANDOM_FRAME) {
        kin_call(material?0x450d39:0x41a072,FC_ENTRY(fc_guest_rng_draw_primary),sp-32,0);
        g_ecx=kin_read(p,1);
        g_edx=g_ecx?g_eax%g_ecx:0;
        g_eax=g_ecx?g_eax/g_ecx:0;
        kin_write(p+1,g_edx,1);
        return;
    }
    uint32_t index=kin_read(p+1,1);
    if (mode==BACKWARD || (mode==BOUNCE && (g_ebx&2))) {
        if (mode==BACKWARD) {
            if (!index) {
                uint32_t count=kin_read(p,1);
                if (material) g_edx=fc_frame_low8(g_edx,count);
                kin_write(p+1,count,1);
            }
            index=kin_read(p+1,1);
        } else if (!index) {
            if (material) {
                g_ecx=fc_frame_low8(g_ecx,1);
                g_edx=fc_frame_low8(g_edx,g_ebx^2);
            } else {
                g_eax=g_ebx^2;
                g_edx=fc_frame_low8(g_edx,1);
            }
            kin_write(p+1,1,1);
            kin_write(p+3,g_ebx^2,1);
            return;
        }
        g_eax=(uint8_t)(index-1);
        kin_write(p+1,g_eax,1);
        return;
    }
    uint32_t count=kin_read(p,1);
    g_ecx=fc_frame_low8(g_ecx,count);
    g_eax=(uint8_t)(index+1);
    g_edx=fc_frame_low8(g_edx,g_eax);
    kin_write(p+1,g_eax,1);
    if (g_eax!=count) return;
    if (mode==FORWARD) kin_write(p+1,0,1);
    else {
        if (material) {
            g_eax=(uint8_t)(count-2);
            g_ecx=fc_frame_low8(g_ecx,g_ebx^2);
        } else {
            g_edx=fc_frame_low8(g_edx,g_ebx^2);
            g_ecx=fc_frame_low8(g_ecx,count-2);
        }
        kin_write(p+1,count-2,1);
        kin_write(p+3,g_ebx^2,1);
    }
}

static void periodic_frame(int material,uint32_t sp,int resume) {
    uint32_t p=g_esi,sample=material?sp-12:sp+4;
    if (!resume) {
        int16_t rate=(int16_t)kin_read(p+4,2);
        uint32_t delta=material?MEM32(sp+4):g_ebp;
        uint32_t phase=kin_read(p+6,2);
        uint32_t step=fc_channel_delta(rate,delta);
        if (!material) g_ebp=step;
        phase=(phase+step)&0x7fff;
        int sine=kin_read(p+2,1)==17;
        kin_write(p+6,phase,2);
        uint32_t other=material?sp-8:sp-4;
        uint32_t first=sine?sample:other,second=sine?other:sample;
        g_ecx=material?second:first;
        g_edx=material?first:second;
        MEM32(sp-32)=second;
        MEM32(sp-36)=first;
        g_eax=phase>>3;
        if (sine) player_shift(g_eax,(phase>>2)&1);
        else {
            player_flags(FK_TEST,g_eax,2047,0);
            g_eax&=2047;
        }
    }
    MEM32(sp-40)=g_eax;
    kin_call(material?0x450d93:0x41a0ce,FC_ENTRY(fc_guest_sincos),sp-44,3);
    uint32_t value=MEM32(sample);
    if (!material) g_edx=value;
    uint32_t count=kin_read(p,1);
    g_eax=fc_channel_index(value,count);
    MEM32(sample)=g_eax;
    if ((int32_t)g_eax>=(int32_t)count) {
        g_eax=count-1;
        MEM32(sample)=g_eax;
    }
    g_ecx=kin_read(p+1,1);
    if (g_eax!=g_ecx) {
        kin_write(p+1,g_eax,1);
        g_edi=1;
    }
}

static enum ChannelStage read_frame(int material,uint32_t sp) {
    uint32_t p=g_esi;
    g_ebx=kin_read(p+3,1);
    if (g_ebx&4) return NEXT_RECORD;
    unsigned mode=kin_read(p+2,1);
    g_eax=fc_frame_low8(g_eax,mode);
    g_edi=0;
    if (mode>=16) return PERIODIC;
    uint32_t delta=g_ebp;
    if (material) {
        delta=MEM16(sp+4);
        g_eax=fc_frame_low16(g_eax,delta);
    }
    kin_write(p+6,kin_read(p+6,2)-delta,2);
    if ((int16_t)kin_read(p+6,2)>0) return CHECK_COPY;
    uint32_t period=kin_read(p+4,2);
    if (material) g_ecx=fc_frame_low16(g_ecx,period);
    else g_edx=fc_frame_low16(g_edx,period);
    g_eax=kin_read(p+2,1);
    kin_write(p+6,kin_read(p+6,2)+period,2);
    g_edi=1;
    player_sub(g_eax,3);
    if (g_eax>3) return CHECK_COPY;
    static const enum ChannelStage table[]={FORWARD,BACKWARD,BOUNCE,RANDOM_FRAME};
    FC_SWITCH((material?0x450f60:0x41a184)+4*g_eax);
    return table[g_eax];
}

static void copy_frame(void) {
    g_ecx=kin_read(g_esi+12,4);
    /* Interleave each read and store. Some frame destinations
     * overlap the source, so later reads can see earlier writes. */
    for (unsigned i=0;i<6;i+=2) {
        g_edi=fc_frame_low16(g_edi,kin_read(g_eax+i,2));
        kin_write(g_ecx+i,g_edi,2);
    }
    if (g_edx) {
        g_edx=fc_frame_low16(g_edx,kin_read(g_eax+6,2));
        kin_write(g_ecx+6,g_edx,2);
    }
}

static void channel_list(int material,enum ChannelStage stage) {
    uint32_t sp=g_esp+(stage==WAVE_CALL?36:28);
    uint32_t cursor=material?sp-4:sp-8;
    while (stage!=FINISH_LIST) {
        switch (stage) {
        case BEGIN_LIST:
            if (material) {
                g_eax=kin_read(g_ebp+8,4);
                g_esi=g_ebp+12;
                MEM32(cursor)=0;
                stage=(int32_t)g_eax>0?BEGIN_RECORD:NEXT_LIST;
            } else {
                g_eax=MEM32(sp-12);
                MEM32(cursor)=0;
                g_ecx=kin_read(g_eax+8,4);
                g_esi=g_eax+12;
                stage=(int32_t)g_ecx>0?BEGIN_RECORD:NEXT_LIST;
            }
            break;
        case BEGIN_RECORD:
            stage=read_frame(material,sp);
            break;
        case FORWARD:case BOUNCE:case BACKWARD:case RANDOM_FRAME:
            discrete_frame(material,stage,sp);
            stage=CHECK_COPY;
            break;
        case PERIODIC:case WAVE_CALL:
            periodic_frame(material,sp,stage==WAVE_CALL);
            stage=CHECK_COPY;
            break;
        case CHECK_COPY:
            if (g_edi) {
                uint32_t source=kin_read(g_esi+8,4);
                g_edx=g_ebx&1;
                uint32_t index=kin_read(g_esi+1,1);
                g_eax=source+index*(g_edx?8:6);
                stage=COPY_FRAME;
            } else stage=NEXT_RECORD;
            break;
        case COPY_FRAME:
            copy_frame();
            stage=NEXT_RECORD;
            break;
        case NEXT_RECORD:
            if (material) {
                g_eax=MEM32(cursor)+1;
                g_ecx=kin_read(g_ebp+8,4);
                MEM32(cursor)=g_eax;
                stage=(int32_t)g_eax<(int32_t)g_ecx?BEGIN_RECORD:NEXT_LIST;
            } else {
                g_eax=MEM32(sp-12);
                g_ecx=MEM32(cursor)+1;
                g_edx=kin_read(g_eax+8,4);
                MEM32(cursor)=g_ecx;
                stage=(int32_t)g_ecx<(int32_t)g_edx?BEGIN_RECORD:NEXT_LIST;
            }
            g_esi+=16;
            break;
        case NEXT_LIST:
            if (material) {
                g_ebp=kin_read(g_ebp,4);
                stage=g_ebp?BEGIN_LIST:FINISH_LIST;
            } else {
                g_eax=kin_read(g_eax,4);
                MEM32(sp-12)=g_eax;
                stage=g_eax?BEGIN_LIST:FINISH_LIST;
            }
            break;
        case FINISH_LIST:break;
        }
    }
    if (material) {
        g_eax=fc_frame_low8(g_eax,kin_read(GRID_CLOCK+1,1));
        if (g_eax&255) decay_grid(sp);
        g_edi=MEM32(sp-28);
        g_esi=MEM32(sp-24);
        g_ebp=MEM32(sp-20);
        g_ebx=MEM32(sp-16);
    } else {
        g_ebx=MEM32(sp-28);
        g_ebp=MEM32(sp-24);
        g_esi=MEM32(sp-20);
        g_edi=MEM32(sp-16);
    }
    player_add(sp-12,12);
    g_esp=sp+4;
}

void fc_guest_channels(void) {
    uint32_t sp=g_esp;
    player_sub(sp,12);
    g_eax=kin_read(SCENE_CLOCK,4);
    g_ecx=kin_read(PALETTES,4);
    MEM32(sp-16)=g_eax;
    MEM32(sp-20)=g_ecx;
    kin_call(0x419f70,FC_ENTRY(fc_guest_keyframes),sp-24,2);
    g_eax=kin_read(SURFACES,4);
    MEM32(sp-12)=g_eax;
    if (!g_eax) {
        player_add(sp-12,12);
        g_esp=sp+4;
        return;
    }
    MEM32(sp-16)=g_edi;
    MEM32(sp-20)=g_esi;
    MEM32(sp-24)=g_ebp;
    g_ebp=MEM32(sp+4);
    MEM32(sp-28)=g_ebx;
    g_esp=sp-28;
    channel_list(0,BEGIN_LIST);
}
void fc_guest_resume_channels_0(void) {channel_list(0,BEGIN_LIST);}
void fc_guest_resume_channels_1(void) {channel_list(0,BEGIN_RECORD);}
void fc_guest_resume_channels_2(void) {channel_list(0,FORWARD);}
void fc_guest_resume_channels_3(void) {channel_list(0,BOUNCE);}
void fc_guest_resume_channels_4(void) {channel_list(0,BACKWARD);}
void fc_guest_resume_channels_5(void) {channel_list(0,RANDOM_FRAME);}
void fc_guest_resume_channels_6(void) {channel_list(0,PERIODIC);}
void fc_guest_resume_channels_7(void) {channel_list(0,WAVE_CALL);}
void fc_guest_resume_channels_8(void) {channel_list(0,CHECK_COPY);}
void fc_guest_resume_channels_9(void) {channel_list(0,COPY_FRAME);}
void fc_guest_resume_channels_10(void) {channel_list(0,NEXT_RECORD);}
void fc_guest_resume_channels_11(void) {channel_list(0,NEXT_LIST);}

void fc_guest_lightgrid(void) {
    uint32_t sp=g_esp;
    MEM32(sp-16)=g_ebx;
    MEM32(sp-20)=g_ebp;
    g_ebp=kin_read(MATERIALS,4);
    MEM32(sp-24)=g_esi;
    MEM32(sp-28)=g_edi;
    g_esp=sp-28;
    channel_list(1,g_ebp?BEGIN_LIST:FINISH_LIST);
}
void fc_guest_resume_lightgrid_0(void) {channel_list(1,BEGIN_LIST);}
void fc_guest_resume_lightgrid_1(void) {channel_list(1,BEGIN_RECORD);}
void fc_guest_resume_lightgrid_2(void) {channel_list(1,FORWARD);}
void fc_guest_resume_lightgrid_3(void) {channel_list(1,BOUNCE);}
void fc_guest_resume_lightgrid_4(void) {channel_list(1,BACKWARD);}
void fc_guest_resume_lightgrid_5(void) {channel_list(1,RANDOM_FRAME);}
void fc_guest_resume_lightgrid_6(void) {channel_list(1,PERIODIC);}
void fc_guest_resume_lightgrid_7(void) {channel_list(1,WAVE_CALL);}
void fc_guest_resume_lightgrid_8(void) {channel_list(1,CHECK_COPY);}
void fc_guest_resume_lightgrid_9(void) {channel_list(1,COPY_FRAME);}
void fc_guest_resume_lightgrid_10(void) {channel_list(1,NEXT_RECORD);}
void fc_guest_resume_lightgrid_11(void) {channel_list(1,NEXT_LIST);}

static void folded_grid(uint32_t descriptor,uint32_t sp) {
    FcGridSamples cells;
    FcGridLevels levels;
    for (unsigned i=0;i<256;i+=4) {
        /* Preserve the four-cell fetch order used by the light grid trace. */
        uint32_t x=REMAINING+i,y=PEAKS+i;
        cells.remaining[1]=kin_read(x+1,1);
        cells.peak[1]=kin_read(y+1,1);
        cells.remaining[2]=kin_read(x+2,1);
        cells.remaining[3]=kin_read(x+3,1);
        cells.peak[2]=kin_read(y+2,1);
        cells.remaining[0]=kin_read(x,1);
        cells.peak[0]=kin_read(y,1);
        cells.peak[3]=kin_read(y+3,1);
        levels=fc_grid_countdown(cells,(uint8_t)(descriptor>>8),(uint8_t)descriptor);
        for (unsigned j=0;j<4;j++) kin_write(LIGHT_BYTES+i+j,levels.brightness[j],1);
    }
    /* No calls or resume points expose intermediate scratch. All three
       arrays live in the image below 0x4a3d08. The Windows host reserves
       guest stacks above the image (ANY_LO = 0x10000000). Only the last
       group survives in the frame, including the raw fourth countdown. */
    MEM32(sp-24)=levels.folded[2];
    MEM32(sp-20)=0;
    MEM32(sp-16)=cells.peak[1];
    MEM32(sp-12)=cells.peak[2];
    MEM32(sp-8)=cells.remaining[3];
    MEM32(sp-4)=cells.peak[3];
    MEM32(sp+4)=levels.folded[1];
    g_ecx=0;
    g_edx=levels.brightness[3];
    g_eax=PEAKS+258;
}

static void pulse_grid(uint32_t descriptor,uint32_t sp) {
    MEM32(sp-12)=8+((descriptor>>20)&15);
    MEM32(sp-20)=(descriptor>>8)&255;
    MEM32(sp-8)=(descriptor&255)*kin_read(SCENE_CLOCK,4);
    uint32_t step=g_edi=256u<<((descriptor>>16)&15);
    g_ebp=LIGHT_BYTES;
    g_ebx=(descriptor>>24)&15;
    g_edx=16*step-1;
    g_esi=g_ecx=15*step;
    MEM32(sp-24)=g_ebx;
    MEM32(sp-16)=g_edx;
    MEM32(sp-4)=g_esi;
    MEM32(sp+4)=g_ecx;
    for (unsigned row=0;row<16;row++) {
        if (row) g_esi=MEM32(sp-4);
        uint32_t offset=g_ebx?g_ecx:0;
        g_ecx=MEM32(sp-8);
        g_ebx=offset+g_ecx+g_esi;
        for (unsigned col=0;col<16;col++) {
            g_eax=g_edx&g_ebx;
            uint32_t sample=0;
            if (g_eax<=4095) {
                player_sub(g_eax,4095);
                MEM32(sp-44)=g_eax;
                kin_call(0x451fc5,FC_ENTRY(fc_guest_sine),sp-48,1);
                g_ecx=MEM32(sp-12);
                g_edx=MEM32(sp-16);
                sample=fc_shift_signed(g_eax,g_ecx);
            }
            g_eax=fc_grid_pulse(sample,MEM32(sp-20));
            kin_write(g_ebp,g_eax,1);
            ++g_ebp;
            g_esi-=step;
            g_ebx-=step;
        }
        g_ebx=MEM32(sp-24);
        g_ecx=MEM32(sp+4)-step;
        MEM32(sp+4)=g_ecx;
    }
}

void fc_guest_terrainlight(void) {
    uint32_t sp=g_esp;
    g_eax=MEM32(sp+4);
    MEM32(sp-28)=g_ebx;
    MEM32(sp-32)=g_ebp;
    MEM32(sp-36)=g_esi;
    MEM32(sp-40)=g_edi;
    g_esp=sp-40;
    switch (g_eax>>28) {
    case 0:pulse_grid(g_eax,sp);break;
    case 1:folded_grid(g_eax,sp);break;
    default:g_ecx=(g_eax>>28)-1;break;
    }
    g_edi=MEM32(sp-40);
    g_esi=MEM32(sp-36);
    g_ebp=MEM32(sp-32);
    g_ebx=MEM32(sp-28);
    player_add(sp-24,24);
    g_esp=sp+4;
}

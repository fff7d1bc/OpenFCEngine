/* PC model binding. Emit the real stack arguments, ordered
 * vertex fetches and all transform publications, including on overlap. */
#include "native_sockets.h"
#include "math/native_vector.h"
#include "rewrite_sockets.h"
#include "core/abi/rewrite_kinematics_frame.h"

#define SOCKET_ART 0x02000000u
static inline uint32_t socket_signed(uint32_t addr) {
    return (uint32_t)(int16_t)kin_read(addr,2);
}

static void vertex_position(uint32_t src,uint32_t arg) {
    uint32_t x=socket_signed(src)<<4;
    g_ecx=MEM32(arg);
    kin_write(g_ecx,x,4);
    g_edx=socket_signed(src+2)<<4;
    kin_write(g_ecx+4,g_edx,4);
    uint32_t z=socket_signed(src+4);
    g_eax=z<<4;
    player_shift(g_eax,(z>>28)&1);
    kin_write(g_ecx+8,g_eax,4);
}

static int socket_position(uint32_t model,uint32_t n,uint32_t dest) {
    g_esi=model;
    uint32_t asset=kin_read(model,4),position;
    if (kin_read(asset+12,4)&SOCKET_ART) {
        uint32_t table=g_eax=kin_read(asset+0x38,4);
        player_test(table);
        if (!table) return 0;
        uint32_t count=g_ecx=kin_read(table,4);
        player_sub(n,count);
        if ((int32_t)count<=(int32_t)n) return 0;
        /* On articulated models the selector only admits a lookup.
         * All valid selectors use the first record of this frame. */
        position=table+4+8*socket_signed(model+0x48)*count;
    } else {
        g_ecx=kin_read(asset+0x30+n,1);
        uint32_t frames=kin_read(asset+0x1c,4);
        uint32_t frame=socket_signed(model+0x48);
        player_sub(g_ecx,255);
        g_edx=kin_read(frames+4+4*frame,4);
        if (g_ecx==255) return 0;
        position=g_edx+4+8*g_ecx;
    }
    vertex_position(position,dest);
    return 1;
}

void fc_guest_socketread(void) {
    uint32_t sp=g_esp,n=g_edx=MEM32(sp+8);
    MEM32(sp-4)=g_esi;
    if (n>>31) player_test(n);
    else player_sub(n,3);
    int found=n<4 && socket_position(MEM32(sp+4),n,sp+12);
    if (!found) g_eax=MEM32(sp+12);
    g_esi=MEM32(sp-4);
    if (!found) for (unsigned j=0;j<3;j++) kin_write(g_eax+4*j,0,4);
    g_esp=sp+4;
}

void fc_guest_socketselect(void) {
    uint32_t sp=g_esp;
    MEM32(sp-4)=g_ebx;
    MEM32(sp-8)=g_esi;
    MEM32(sp-12)=g_edi;
    g_edi=MEM32(sp+4);
    g_esi=kin_read(g_edi,4);
    if (!g_esi) {
        g_ecx=MEM32(sp+16);
        player_add(g_edi,0x34);
        g_edi+=0x34;
        g_edx=kin_read(g_edi,4);
        kin_write(g_ecx,g_edx,4);
        g_eax=kin_read(g_edi+4,4);
        kin_write(g_ecx+4,g_eax,4);
        g_edx=kin_read(g_edi+8,4);
        g_edi=MEM32(sp-12);
        g_esi=MEM32(sp-8);
        kin_write(g_ecx+8,g_edx,4);
    } else {
        uint32_t mode=MEM8(sp+12);
        uint32_t bits=mode?kin_read(g_esi+12,4):0;
        if (mode && !(bits&SOCKET_ART)) {
            player_flags(FK_TEST,bits,SOCKET_ART,0);
            g_eax=socket_signed(g_edi+0x48);
            g_ecx=kin_read(g_esi+0x1c,4);
            g_edx=kin_read(g_ecx+4+4*g_eax,4);
            g_ebx=kin_read(g_edx,4);
            kin_call(0x42c4ff,FC_ENTRY(fc_guest_rng_draw_secondary),sp-16,0);
            uint32_t table=kin_read(g_esi+0x1c,4);
            uint32_t frame=socket_signed(g_edi+0x48);
            uint32_t src=kin_read(table+4+4*frame,4);
            vertex_position(src+4+8*fc_vertex_index(g_eax,g_ebx),sp+16);
        } else {
            uint32_t selector=MEM8(sp+8);
            if (selector<4) {
                fc_frame_cmp8(selector,3);
                g_eax=fc_frame_low8(g_eax,selector);
                g_ecx=MEM32(sp+16);
                MEM32(sp-16)=g_ecx;
                MEM32(sp-20)=g_edx=selector;
                MEM32(sp-24)=g_edi;
                kin_call(0x42c536,FC_ENTRY(fc_guest_socketread),sp-28,3);
            } else {
                uint32_t frame=socket_signed(g_edi+0x48);
                uint32_t bounds=kin_read(g_esi+0x34,4);
                vertex_position(bounds+16*frame+8,sp+16);
            }
        }
        g_edi=MEM32(sp-12);
        g_esi=MEM32(sp-8);
    }
    g_ebx=MEM32(sp-4);
    g_esp=sp+4;
}

/* The nine rotation words precede three translation words. A forward
 * copy matters for overlapping parent and output, as do the component
 * stores before the next fetch. */
static void socket_copy(uint32_t src,uint32_t dst,unsigned count) {
    for (unsigned j=0;j<count;j++) kin_write(dst+j*4,kin_read(src+j*4,4),4);
    g_esi=src+4*count;
    g_edi=dst+4*count;
    g_ecx=0;
}

static void socket_four(uint32_t site,void (*child)(void),uint32_t sp,
                        uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
    MEM32(sp-104)=d;
    MEM32(sp-108)=c;
    MEM32(sp-112)=b;
    MEM32(sp-116)=a;
    kin_call(site,child,sp-120,4);
}

/* Negative values select a bounded draw. The radial path rereads
 * the signed field after calling the primary stream. */
static uint32_t socket_draw(uint32_t sp,uint32_t site,uint32_t current,uint32_t addr) {
    kin_call(site,FC_ENTRY(fc_guest_rng_draw_primary),sp-104,0);
    uint32_t limit=addr?socket_signed(addr):current;
    g_ecx=0u-(uint32_t)(int16_t)limit;
    g_edx=fc_socket_sample(g_eax,limit);
    g_eax=g_ecx?g_eax/g_ecx:0;
    return g_edx;
}

typedef enum { FROM_MODEL, FROM_ACTOR, FREE_AXES } AxisSource;
typedef enum { READ_ANGLES, ROTATE, PUBLISH } AxisStage;
static void socket_axes(uint32_t sp,AxisSource owner,AxisStage stage) {
    static const uint32_t sites[][3]={
        {0x42cb33,0x42cb48,0x42cb7e},
        {0x42cde3,0x42cdf8,0x42ce2e},
        {0x42cf75,0x42cf8a,0x42cfbc}
    };
    const uint32_t *call=sites[owner];
    if (stage==READ_ANGLES) {
        uint32_t family=kin_read(g_esi+4,1);
        g_eax=family==0x5c?0:family-0x5e;
        if (family==0x5c || family==0x5e) {
            uint32_t p=g_esi+(family==0x5c?0x3c:0x48);
            g_ebx=fc_frame_low16(g_ebx,kin_read(p,2));
            g_esi=fc_frame_low16(g_esi,kin_read(p+2,2));
            stage=ROTATE;
        } else {
            g_eax=fc_frame_low8(g_eax,0);
            stage=PUBLISH;
        }
    }
    if (stage==ROTATE) {
        fc_frame_test_value16(g_ebx);
        if ((int16_t)g_ebx<0) g_ebx=socket_draw(sp,call[0],g_ebx,0);
        fc_frame_test_value16(g_esi);
        if ((int16_t)g_esi<0) g_esi=socket_draw(sp,call[1],g_esi,0);
        uint32_t yaw=(uint32_t)(int16_t)g_ebx,pitch=(uint32_t)(int16_t)g_esi;
        if (yaw==0 && pitch==1024) g_eax=fc_frame_low8(g_eax,0);
        else {
            player_sub(1024,pitch);
            if (owner==FREE_AXES) {
                g_ecx=yaw;
                g_edx=pitch;
                g_eax=1024-pitch;
            } else {
                g_eax=pitch;
                g_edx=yaw;
                g_ecx=1024-pitch;
            }
            socket_four(call[2],FC_ENTRY(fc_guest_worldbasis),sp,yaw,1024-pitch,0,owner==FREE_AXES?g_edi:sp-36);
            g_eax=fc_frame_low8(g_eax,1);
        }
    }
    if (owner==FREE_AXES) {
        if ((uint8_t)g_eax!=1) socket_copy(0x48c158,g_edi,9);
        return;
    }
    uint32_t actor=MEM32(sp+12);
    if ((uint8_t)g_eax) {
        g_ecx=actor;
        g_eax=sp-36;
        MEM32(sp-104)=3;
        MEM32(sp-108)=g_edi;
        uint32_t base=owner==FROM_MODEL?kin_read(actor+0x34,4):actor;
        player_add(base,4);
        if (owner==FROM_MODEL) g_edx=base+4;
        else g_ecx=base+4;
        MEM32(sp-112)=g_eax;
        MEM32(sp-116)=base+4;
        kin_call(owner==FROM_MODEL?0x42cb9f:0x42ce4c,FC_ENTRY(fc_guest_transform_many),sp-120,4);
    } else {
        uint32_t base;
        if (owner==FROM_MODEL) {
            g_eax=actor;
            base=kin_read(actor+0x34,4);
        } else base=g_edx=actor;
        socket_copy(base+4,g_edi,9);
    }
}

typedef enum { MODEL_OFFSET, ACTOR_OFFSET, ABSOLUTE, FREE_POINT } PointSource;
typedef enum { READ_RADIUS, READ_PITCH, PLACE } PointStage;
static inline uint32_t radial_part(uint32_t word,uint32_t distance) {
    return fc_shift_signed(fc_radial_product(word,distance),8);
}
static void socket_radial(uint32_t sp,PointSource mode,PointStage stage) {
    static const uint32_t sites[][3]={
        {0x42ca20,0x42ca3a,0x42ca5a},
        {0x42ccec,0x42cd06,0x42cd26},
        {0x42cc3c,0x42cc5a,0x42cc7a},
        {0x42ceb4,0x42ced2,0x42cef2}
    };
    const uint32_t *call=sites[mode];
    int relative=mode==MODEL_OFFSET || mode==ACTOR_OFFSET;
    if (stage==READ_RADIUS) {
        if (mode==ABSOLUTE) {
            g_edi=MEM32(sp+20);
            g_ecx=0;
        }
        uint32_t radius=kin_read(g_esi+0x1c,2);
        if (mode==FREE_POINT) g_edi=MEM32(sp+20);
        if (!radius) {
            if (relative) {
                g_eax=MEM32(sp-80);
                g_ecx=MEM32(sp-84);
                g_edx=fc_frame_low8(g_edx,0);
            } else g_eax=fc_frame_low8(g_eax,0);
            stage=PLACE;
        } else {
            uint32_t angle=kin_read(g_esi+0x18,2);
            if (mode==ABSOLUTE) player_flags(FK_NARROW(FK_CMP,16),angle<<16,0,0);
            else fc_frame_test_value16(angle);
            if (mode==MODEL_OFFSET) g_ebx=fc_frame_low16(g_ebx,angle);
            else if (mode==ACTOR_OFFSET) g_edi=fc_frame_low16(g_edi,angle);
            else g_eax=fc_frame_low16(g_eax,angle);
            if ((int16_t)angle<0) {
                uint32_t draw=socket_draw(sp,call[0],angle,g_esi+0x18);
                if (mode==ACTOR_OFFSET) g_edi=draw;
                else g_ebx=draw;
            } else if (!relative) g_ebx=g_eax;
            stage=READ_PITCH;
        }
    }
    if (stage==READ_PITCH) {
        g_edx=fc_frame_low16(g_edx,kin_read(g_esi+0x1a,2));
        fc_frame_test_value16(g_edx);
        if ((int16_t)g_edx<0) socket_draw(sp,call[1],g_edx,g_esi+0x1a);
        uint32_t pitch=(uint32_t)(int16_t)g_edx;
        uint32_t basis=g_eax=mode==FREE_POINT?sp-36:sp-72;
        g_edx=(uint32_t)(int16_t)(mode==ACTOR_OFFSET?g_edi:g_ebx);
        g_ecx=0u-pitch;
        player_sub(0,pitch);
        socket_four(call[2],FC_ENTRY(fc_guest_worldbasis),sp,g_edx,g_ecx,0,basis);
        if (relative) {
            uint32_t distance=socket_signed(g_esi+0x1c);
            g_ecx=radial_part(MEM32(basis+24),distance);
            g_eax=radial_part(MEM32(basis+28),distance);
            uint32_t z=radial_part(MEM32(basis+32),distance);
            MEM32(sp-76)=z;
            if (mode==MODEL_OFFSET) g_ebx=MEM32(sp+24);
            else g_edi=z;
            g_edx=fc_frame_low8(distance,1);
        } else {
            uint32_t x=MEM32(basis+24),y=MEM32(basis+28);
            uint32_t distance=socket_signed(g_esi+0x1c);
            kin_write(g_edi+36,radial_part(x,distance),4);
            uint32_t z=MEM32(basis+32);
            distance=socket_signed(g_esi+0x1c);
            kin_write(g_edi+40,radial_part(y,distance),4);
            g_edx=socket_signed(g_esi+0x1c);
            g_ecx=radial_part(z,g_edx);
            kin_write(g_edi+44,g_ecx,4);
            g_eax=fc_frame_low8(distance,1);
            if (mode==ABSOLUTE) g_ecx=0;
        }
    }
    if (!relative) {
        if ((uint8_t)g_eax!=1) {
            uint32_t value=mode==FREE_POINT?(g_eax=0):g_ecx;
            for (unsigned i=0;i<3;i++) kin_write(g_edi+36+4*i,value,4);
        }
    } else if (mode==MODEL_OFFSET) {
        if ((uint8_t)g_edx) {
            uint32_t x=kin_read(g_ebp,4)+g_ecx;
            uint32_t z=kin_read(g_edi+44,4);
            kin_write(g_ebp,x,4);
            g_edx=kin_read(g_edi+40,4)+g_eax;
            g_eax=MEM32(sp-76);
            g_ecx=z+g_eax;
            kin_write(g_edi+40,g_edx,4);
            kin_write(g_edi+44,g_ecx,4);
        }
    } else if ((uint8_t)g_edx) {
        uint32_t x=kin_read(g_ebp+40,4);
        g_edi=MEM32(sp+20);
        kin_write(g_edi+36,x+g_ecx,4);
        g_ecx=kin_read(g_ebp+44,4)+g_eax;
        g_eax=MEM32(sp-76);
        kin_write(g_edi+40,g_ecx,4);
        g_edx=kin_read(g_ebp+48,4)+g_eax;
        kin_write(g_edi+44,g_edx,4);
    } else {
        g_edi=MEM32(sp+20);
        g_ebp+=40;
        g_eax=g_edi+36;
        g_ecx=kin_read(g_ebp,4);
        kin_write(g_eax,g_ecx,4);
        g_edx=kin_read(g_ebp+4,4);
        kin_write(g_eax+4,g_edx,4);
        g_ecx=kin_read(g_ebp+8,4);
        kin_write(g_eax+8,g_ecx,4);
    }
}

static void socket_model(uint32_t sp,int choose,int place) {
    if (!place) {
        if (choose) {
            uint32_t alternate=0;
            if (kin_read(g_esi+0x32,1)&0x80) {
                uint32_t asset=kin_read(g_ebx,4);
                uint32_t flags=kin_read(asset+12,4);
                player_flags(FK_TEST,flags,SOCKET_ART,0);
                alternate=!(flags&SOCKET_ART);
            }
            if (!alternate) player_test(0);
            g_eax=alternate;
        }
        g_edi=MEM32(sp+20);
        g_ecx=fc_frame_low8(g_ecx,kin_read(g_edx,1));
        g_ebp=g_edi+36;
        socket_four(0x42ca04,FC_ENTRY(fc_guest_socketselect),sp,g_ebx,g_ecx,g_eax,g_ebp);
    }
    socket_radial(sp,MODEL_OFFSET,place?PLACE:READ_RADIUS);
    uint32_t flags=kin_read(g_esi+0x32,2);
    g_eax=fc_frame_low16(g_eax,flags);
    int rotated=0;
    if (!(flags&0x100)) {
        rotated=(flags&4)!=0;
        if (rotated) {
            player_flags(FK_NARROW(FK_TEST,24),flags<<24,4u<<24,0);
            g_ecx=g_ebx+4;
            socket_four(0x42cae0,FC_ENTRY(fc_guest_transform_many),sp,g_ecx,g_ebp,g_ebp,1);
        }
        uint32_t dx=kin_read(g_ebx+40,4);
        uint32_t x=kin_read(g_ebp,4);
        uint32_t z=kin_read(g_edi+44,4);
        kin_write(g_ebp,x+dx,4);
        uint32_t dy=kin_read(g_ebx+44,4);
        g_ebp=kin_read(g_edi+40,4)+dy;
        kin_write(g_edi+40,g_ebp,4);
        uint32_t dz=kin_read(g_ebx+48,4);
        if (rotated) {
            g_ecx=dz;
            g_edx=z+dz;
        } else {
            g_edx=dy;
            g_eax=dz;
            g_ecx=z+dz;
        }
        kin_write(g_edi+44,z+dz,4);
    }
    socket_axes(sp,rotated?FROM_MODEL:FREE_AXES,READ_ANGLES);
}

static void attached_axes(uint32_t sp) {
    socket_axes(sp,kin_read(g_esi+0x32,2)&0x104?FROM_ACTOR:FREE_AXES,READ_ANGLES);
}

static void socket_anchor(uint32_t sp) {
    if (!g_ebp) {
        if (g_edi && (kin_read(g_edi+0x49,1)&4)) {
            uint32_t context=g_edi;
            g_edi=MEM32(sp+20);
            g_ecx=g_edi+36;
            g_edx=kin_read(context+16,4);
            kin_write(g_ecx,g_edx,4);
            g_edx=kin_read(context+20,4);
            kin_write(g_ecx+4,g_edx,4);
            g_eax=kin_read(context+24,4);
            kin_write(g_ecx+8,g_eax,4);
        } else socket_radial(sp,FREE_POINT,READ_RADIUS);
        socket_axes(sp,FREE_AXES,READ_ANGLES);
        return;
    }
    g_ebx=kin_read(g_ebp+0x34,4);
    MEM32(sp+24)=g_ebx;
    if (g_ebx) {
        socket_model(sp,1,0);
        return;
    }
    if (g_esi && (kin_read(g_esi+0x32,1)&1)) {
        g_edi=MEM32(sp+20);
        g_ebp+=40;
        g_ecx=g_edi+36;
        g_edx=kin_read(g_ebp,4);
        kin_write(g_ecx,g_edx,4);
        g_eax=kin_read(g_ebp+4,4);
        kin_write(g_ecx+4,g_eax,4);
        g_edx=kin_read(g_ebp+8,4);
        kin_write(g_ecx+8,g_edx,4);
    } else socket_radial(sp,kin_read(g_esi+0x33,1)&1?ABSOLUTE:ACTOR_OFFSET,READ_RADIUS);
    attached_axes(sp);
}

static void socket_adjust(uint32_t sp) {
    uint32_t scale=socket_signed(g_eax);
    g_ecx=fc_frame_low16(g_ecx,scale);
    g_ebp=MEM32(sp+12);
    if (!scale) {
        g_ecx=fc_frame_low16(g_ecx,kin_read(g_ebp+0x3c,2));
        kin_write(g_eax,g_ecx,2);
    } else if (scale>>31) {
        uint32_t value=256;
        if (g_ebp) {
            g_ecx=scale;
            uint32_t product=fc_socket_scale(kin_read(g_ebp+0x3c,2),scale);
            g_ebx=value=fc_shift_signed(product,12);
        }
        kin_write(g_eax,value,2);
    }
    socket_anchor(sp);
}

static void socket_publish(uint32_t sp) {
    g_edx=MEM32(sp+28);
    kin_write(g_edx,g_ecx,1);
    socket_adjust(sp);
}

static void socket_selector(uint32_t sp,int context) {
    if (context && (kin_read(g_edi+0x49,1)&0x20)) {
        g_ecx=fc_frame_low8(g_ecx,kin_read(g_edi+0x48,1));
    } else {
        uint32_t choice=kin_read(g_esi+0x1e,1);
        if (context && choice==255 && g_edx) choice=kin_read(g_edx+14,1);
        g_ecx=fc_frame_low8(g_ecx,choice);
    }
    socket_publish(sp);
}

static void socket_size(uint32_t sp,int context,FcSizeField field,int dx) {
    uint32_t value=0;
    if (field==FC_SIZE_BYTE) value=(uint32_t)(int8_t)kin_read(g_esi+0x50,1);
    g_eax=MEM32(sp+24);
    if (field!=FC_SIZE_NONE) {
        if (field!=FC_SIZE_BYTE) {
            uint32_t offset=field==FC_SIZE_WIDE?0x4c:field==FC_SIZE_TALL?0x36:0x34;
            value=kin_read(g_esi+offset,2);
        }
        if (dx) g_edx=fc_frame_low16(g_edx,value);
        else g_ecx=fc_frame_low16(g_ecx,value);
    }
    kin_write(g_eax,value,2);
    socket_selector(sp,context);
}

static void socket_finish(uint32_t sp) {
    g_edi=MEM32(sp-100);
    g_esi=MEM32(sp-96);
    g_ebp=MEM32(sp-92);
    g_ebx=MEM32(sp-88);
    player_add(sp-84,84);
    g_esp=sp+4;
}

void fc_guest_socketrefresh(void) {
    uint32_t sp=g_esp;
    g_edx=MEM32(sp+8);
    MEM32(sp-88)=g_ebx;
    MEM32(sp-92)=g_ebp;
    MEM32(sp-96)=g_esi;
    g_esi=MEM32(sp+4);
    MEM32(sp-100)=g_edi;
    g_esp=sp-100;
    if (g_edx && (kin_read(g_esi+0x32,1)&8)) {
        socket_copy(g_edx+0x34,MEM32(sp+20),12);
        g_ecx=MEM32(sp+24);
        g_eax=fc_frame_low16(g_eax,kin_read(g_edx+18,2));
        kin_write(g_ecx,g_eax,2);
    } else {
        g_edi=MEM32(sp+16);
        if (g_edi && (kin_read(g_edi+0x49,1)&1)) {
            uint32_t raw=kin_read(g_edi,4);
            g_eax=MEM32(sp+24);
            g_ecx=fc_shift_signed(raw,4);
            kin_write(g_eax,g_ecx,2);
            socket_selector(sp,1);
        } else {
            uint32_t family=kin_read(g_esi+4,1);
            uint32_t index=family-0x57;
            if (index<=7) FC_SWITCH((g_edi?0x42cfe0:0x42d000)+4*index);
            int dx=!g_edi && (family==0x57 || family==0x5c || family==0x5e);
            socket_size(sp,g_edi!=0,fc_size_field(family),dx);
        }
    }
    socket_finish(sp);
}

/* A saved partial call has already established the 100-byte frame.
 * Resume from that stage with its live registers and pending outputs. */
#define SOCKET_RESUME(number,body) \
    void fc_guest_resume_socketrefresh_##number(void) { \
        uint32_t sp=g_esp+100; body; socket_finish(sp); \
    }
SOCKET_RESUME(0,socket_size(sp,1,FC_SIZE_WIDE,0))
SOCKET_RESUME(1,socket_size(sp,1,FC_SIZE_TALL,0))
SOCKET_RESUME(2,socket_size(sp,1,FC_SIZE_BYTE,0))
SOCKET_RESUME(3,socket_size(sp,1,FC_SIZE_BASE,0))
SOCKET_RESUME(4,socket_size(sp,1,FC_SIZE_NONE,0))
SOCKET_RESUME(5,socket_selector(sp,1))
SOCKET_RESUME(6,socket_size(sp,0,FC_SIZE_BASE,1))
SOCKET_RESUME(7,socket_size(sp,0,FC_SIZE_WIDE,1))
SOCKET_RESUME(8,socket_size(sp,0,FC_SIZE_TALL,0))
SOCKET_RESUME(9,socket_size(sp,0,FC_SIZE_BYTE,1))
SOCKET_RESUME(10,socket_size(sp,0,FC_SIZE_BASE,0))
SOCKET_RESUME(11,socket_size(sp,0,FC_SIZE_NONE,0))
SOCKET_RESUME(12,socket_selector(sp,0))
SOCKET_RESUME(13,socket_publish(sp))
SOCKET_RESUME(14,socket_adjust(sp))
SOCKET_RESUME(15,socket_anchor(sp))
SOCKET_RESUME(16,socket_model(sp,0,0))
SOCKET_RESUME(17,socket_model(sp,0,1))
SOCKET_RESUME(18,socket_axes(sp,FROM_MODEL,ROTATE))
SOCKET_RESUME(19,socket_axes(sp,FROM_MODEL,PUBLISH))
SOCKET_RESUME(20,socket_radial(sp,ABSOLUTE,READ_PITCH); attached_axes(sp))
SOCKET_RESUME(21,socket_radial(sp,ABSOLUTE,PLACE); attached_axes(sp))
SOCKET_RESUME(22,socket_radial(sp,ACTOR_OFFSET,PLACE); attached_axes(sp))
SOCKET_RESUME(23,attached_axes(sp))
SOCKET_RESUME(24,socket_axes(sp,FROM_ACTOR,ROTATE))
SOCKET_RESUME(25,socket_axes(sp,FROM_ACTOR,PUBLISH))
SOCKET_RESUME(26,socket_radial(sp,FREE_POINT,READ_PITCH); socket_axes(sp,FREE_AXES,READ_ANGLES))
SOCKET_RESUME(27,socket_radial(sp,FREE_POINT,PLACE); socket_axes(sp,FREE_AXES,READ_ANGLES))
SOCKET_RESUME(28,socket_axes(sp,FREE_AXES,READ_ANGLES))
SOCKET_RESUME(29,socket_axes(sp,FREE_AXES,ROTATE))
SOCKET_RESUME(30,socket_axes(sp,FREE_AXES,PUBLISH))
#undef SOCKET_RESUME

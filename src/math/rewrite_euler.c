/* The two Euler call families reuse their angle arguments as output
 * slots. Keep each real pair call and the order of the nine stores. */
#include "native_euler.h"
#include "native_vector.h"
#include "rewrite_euler.h"
#include "core/abi/rewrite_kinematics_frame.h"

typedef struct {uint32_t sine,cosine;} WaveSlots;
static FcSinCos sample_axis(uint32_t sp,unsigned local,unsigned site,
                            uint32_t phase,WaveSlots out,int live) {
    static const uint32_t calls[][7]={
        {0x43f4c9,0x43f50c,0x43f557,0x43f5d0,0x43f623,0x43f698,0x43f715},
        {0x43f849,0x43f88c,0x43f8d7,0x43f950,0x43f9a3,0x43fa1c,0x43fa95}
    };
    if (!live) {
        player_sub(phase,0);
        if (site==1 || (site==5 && !local) || (site==6 && local)) {
            g_edx=out.cosine;
            g_eax=out.sine;
        } else if (site==2 || site==3) {
            g_ecx=out.cosine;
            g_edx=out.sine;
        } else {
            g_eax=out.cosine;
            g_ecx=out.sine;
        }
        MEM32(sp-32)=out.cosine;
    }
    MEM32(sp-36)=live?g_eax:out.sine;
    MEM32(sp-40)=phase;
    kin_call(calls[local][site],FC_ENTRY(fc_guest_sincos),sp-44,3);
    return (FcSinCos){MEM32(out.sine),MEM32(out.cosine)};
}

static void euler_order(uint32_t out,const FcEulerMatrix *matrix,const char *order) {
    while (*order) {
        unsigned i=(unsigned)(*order++-'0');
        kin_write(out+4*i,matrix->v[i],4);
    }
}

static void build_euler(unsigned local,int live) {
    uint32_t sp=g_esp+(live?32:0);
    uint32_t phase_z;
    if (!live) {
        phase_z=g_eax=MEM32(sp+12)&4095;
        MEM32(sp-16)=g_ebx;
        MEM32(sp-20)=g_ebp;
        MEM32(sp-24)=g_esi;
        g_esi=MEM32(sp+8)&4095;
        MEM32(sp-28)=g_edi;
        g_edi=MEM32(sp+4)&4095;
        g_ebx=0;
        g_esp=sp-28;
    } else phase_z=0;
    uint32_t phase_y=g_edi,phase_x=g_esi;
    unsigned axes=(phase_y ? FC_EULER_Y : 0) |
                  (phase_x ? FC_EULER_X : 0) |
                  (phase_z ? FC_EULER_Z : 0);
    WaveSlots slots_y=local?(WaveSlots){sp+4,sp+8}:(WaveSlots){sp+8,sp+12};
    WaveSlots slots_x=local?(WaveSlots){sp+12,sp-12}:(WaveSlots){sp+4,sp-8};
    WaveSlots slots_z=local?(WaveSlots){sp-8,sp-4}:(WaveSlots){sp-12,sp-4};
    FcSinCos y={0,65536},x=y,z=y;
    if (axes<=1) {
        g_esi=MEM32(sp+16);
        g_eax=65536;
        kin_write(g_esi+16,65536,4);
        kin_write(g_esi+28,0,4);
        kin_write(g_esi+20,0,4);
        kin_write(g_esi+12,0,4);
        kin_write(g_esi+4,0,4);
    }
    /* Sample in reverse argument order because the calls reuse stack slots. */
    if (phase_z) z=sample_axis(sp,local,3,phase_z,slots_z,0);
    if (phase_x) x=sample_axis(sp,local,phase_z?5:1,phase_x,slots_x,live);
    if (phase_y) y=sample_axis(sp,local,axes-1,phase_y,slots_y,0);
    uint32_t dest=axes<=1?g_esi:MEM32(sp+16);
    FcEulerMatrix matrix=fc_euler_matrix(local,axes,y,x,z);
    /* One digit per column-major index written, indexed by the axis
       mask. Identity and Y alone have already published five entries.
       The attachment variants use a different order with two or more
       axes including Z. Preserve the order when the result overlaps
       the input slots. */
    static const char *const order[][8]={
        {"8062","8062","840563217","107245368","048176523","467182035","637082145","701245836"},
        {"8062","8062","840563217","107245368","048176523","352480167","128053467","201345867"}
    };
    euler_order(dest,&matrix,order[local][axes]);
    if (axes>=2) g_eax=dest;
    switch (axes) {
    case FC_EULER_Y:g_eax=0u-y.sine;break;
    case FC_EULER_X:g_ecx=0u-x.sine;break;
    case FC_EULER_Y | FC_EULER_X:g_ecx=matrix.v[8];g_edx=matrix.v[6];break;
    case FC_EULER_Z:g_ecx=0u-z.sine;break;
    case FC_EULER_Y | FC_EULER_Z:
        g_ecx=matrix.v[local?7:3];
        g_edx=matrix.v[local?6:5];
        break;
    case FC_EULER_X | FC_EULER_Z:
        g_ecx=matrix.v[local?7:5];
        g_edx=matrix.v[local?6:4];
        break;
    case FC_EULER_Y | FC_EULER_X | FC_EULER_Z:
        g_ecx=dest;
        if (local) {
            MEM32(slots_x.sine)=fc_shift_signed(x.sine,2);
            MEM32(slots_y.cosine)=fc_shift_signed(y.cosine,2);
            MEM32(slots_y.sine)=fc_shift_signed(y.sine,2);
            g_edx=fc_shift_signed(z.cosine,2)*fc_shift_signed(x.sine,2);
            g_eax=matrix.v[7];
        } else {
            MEM32(slots_z.sine)=fc_shift_signed(z.sine,2);
            MEM32(slots_x.sine)=fc_shift_signed(x.sine,2);
            MEM32(slots_y.cosine)=fc_shift_signed(y.cosine,2);
            g_edx=fc_shift_signed(z.sine,2)*fc_shift_signed(y.sine,2);
            g_eax=matrix.v[6];
        }
        break;
    }
    g_edi=MEM32(sp-28);
    g_esi=MEM32(sp-24);
    g_ebp=MEM32(sp-20);
    g_ebx=MEM32(sp-16);
    player_add(sp-12,12);
    g_esp=sp+4;
}

void fc_guest_worldbasis(void) {build_euler(0,0);}
void fc_guest_localbasis(void) {build_euler(1,0);}
void fc_guest_resume_localbasis_0(void) {build_euler(1,1);}

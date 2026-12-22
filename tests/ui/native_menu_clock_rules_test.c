#include <assert.h>
#include "ui/native_menu_clock.h"

static void check_pacing_boundaries(void) {
    /* A reset starts the picture interval at the opening sample. A change
       keeps the expiry guard active from the closing sample. Both wrap. */
    uint32_t first=UINT32_MAX-7u;
    FcMenuPacing pace={1,0,0};
    assert(!fc_menu_picture_wait(pace,66,first,1));
    assert(!fc_menu_picture_wait(pace,66,first,0x100));
    assert(fc_menu_picture_wait(pace,66,first,0));
    fc_menu_observe(&pace,66,first,first+5);
    for (unsigned elapsed=0;elapsed<=18;elapsed++) {
        assert(!fc_menu_picture_wait(pace,66,first+elapsed,0));
        assert(!fc_menu_picture_wait(pace,60,first+elapsed,1));
        assert(fc_menu_picture_wait(pace,60,first+elapsed,0)==(elapsed<16));
    }
    fc_menu_observe(&pace,60,first+12,first+15);
    assert(!fc_menu_picture_wait(pace,54,first+16,0));
    for (unsigned n=0;n<=66;n++) {
        FcMenuPacing p={67,0,0};
        fc_menu_observe(&p,n,first,first+6);
        for (unsigned age=0;age<10;age++) {
            uint32_t end=first+6+age;
            fc_menu_observe(&p,n,end,end);
            assert(fc_menu_expiring(p,end)==(n<12 && age<4));
        }
    }
}

/* Deliberately cross two millisecond boundaries on some host waits.
   The unchanged PC countdown must still visit each slot in order, even
   if four milliseconds of drawing occur while the update is open. */
static void check_equipment(unsigned rows,uint32_t initial) {
    uint32_t time=UINT32_MAX-17u, remaining=initial;
    FcMenuPacing pace={remaining,time,time};
    unsigned advances=0;
    for (unsigned i=0;i<2200 && advances<rows*16;i++) {
        uint32_t delta=fc_menu_expiring(pace,time)?1:1+i%2;
        uint32_t begin=time+delta;
        unsigned drew=0;
        for (unsigned slot=0;slot<rows;slot++) {
            FcMenuAnimation step=fc_menu_animation(remaining,fc_menu_elapsed(time,begin));
            if (step.advance) {
                assert(!drew && slot==(initial+advances)%rows);
                drew=1;
                advances++;
                remaining=FC_MENU_ROW_PERIOD_MS;
            } else remaining=step.remaining_ms;
        }
        int wait=fc_menu_picture_wait(pace,remaining,begin,0);
        time=begin+4*drew+(unsigned)wait;
        fc_menu_observe(&pace,remaining,begin,time);
    }
    assert(advances==rows*16);
}

static unsigned advances_in_one_poll(uint32_t remaining,uint32_t elapsed) {
    unsigned mask=0;
    for (unsigned slot=0;slot<3;slot++) {
        FcMenuAnimation step=fc_menu_animation(remaining,elapsed);
        if (step.advance) mask|=1u<<slot;
        remaining=step.advance?FC_MENU_ROW_PERIOD_MS:step.remaining_ms;
    }
    return mask;
}

int main(void) {
    check_pacing_boundaries();
    /* A late update can leave two or three pending pictures. Zero
       remaining after a row still keeps its previous picture. */
    assert(advances_in_one_poll(5,53)==5);
    assert(advances_in_one_poll(5,66)==5);
    assert(advances_in_one_poll(66,66)==2);
    assert(advances_in_one_poll(66,67)==7);
    for (uint32_t n=0;n<=66;n++) {
        check_equipment(3,n);
        check_equipment(6,n);
    }
    static const uint32_t stamps[]={0,1,2,65,66,67,500,0x7fffffffu,0x80000000u,0xfffffffeu,0xffffffffu};
    for (unsigned i=0;i<sizeof stamps/sizeof *stamps;i++) {
        uint32_t a=stamps[i];
        assert(fc_splash_showing(a)==(a<0x80000000u));
        for (unsigned j=0;j<sizeof stamps/sizeof *stamps;j++) {
            uint32_t b=stamps[j];
            assert(fc_menu_elapsed(a,b)+a==b);
            FcMenuAnimation row=fc_menu_animation(a,b);
            assert(row.remaining_ms+b==a);
            assert(row.advance==(int)(row.remaining_ms>>31));
            for (unsigned k=0;k<sizeof stamps/sizeof *stamps;k++) {
                uint32_t c=stamps[k];
                assert(fc_menu_idle(a,b,c,0)==(i==j && i==k));
                assert(!fc_menu_idle(a,b,c,1));
                assert(!fc_menu_idle(a,b,c,0x100));
            }
        }
    }
    assert(FC_FRONT_WAIT_MS==1);
    /* Observe 24 single steps across the same counter wrap as the host. */
    uint32_t last=UINT32_MAX-31u, remaining=FC_MENU_ROW_PERIOD_MS;
    unsigned advances=0;
    for (unsigned i=1;i<=24*67;i++) {
        uint32_t begin=last+1;
        FcMenuAnimation row=fc_menu_animation(remaining,fc_menu_elapsed(last,begin));
        assert(row.advance==(i%67==0));
        advances+=row.advance;
        remaining=row.advance?FC_MENU_ROW_PERIOD_MS:row.remaining_ms;
        last=begin;
    }
    assert(advances==24 && remaining==66);
    return 0;
}

#include "rendering/opengl/appearance.h"
#include <assert.h>
#include <stdio.h>

static void check_levels(void){
    for(int step=-FC_BRIGHT_STEPS;step<=FC_BRIGHT_STEPS;step++){
        int look=fc_with_brightness(FC_LOOK_ENHANCED|FC_LOOK_DIM_FLASH,step);
        assert(fc_valid_visuals(look&FC_LOOK_EXTRAS));
        assert(fc_brightness(look)==step);
        assert(fc_midtone_gain(look)==0.125f*step);
        assert((look&~FC_LOOK_BRIGHTNESS)==(FC_LOOK_ENHANCED|FC_LOOK_DIM_FLASH));
        for(int max=31;max<=63;max+=32){
            int previous=0;
            for(int i=0;i<=max;i++){
                int curved=fc_midtone_channel(i,max,step);
                assert(curved>=previous && curved<=max);
                if(i==0 || i==max || step==0)assert(curved==i);
                float hd=i+fc_midtone_gain(look)*i*(max-i)/max;
                assert(hd-curved>=-0.5f && hd-curved<=0.5f);
                previous=curved;
            }
        }
        assert(fc_midtone_565(0,step)==0);
        assert(fc_midtone_565(0xffff,step)==0xffff);
        for(int i=0;i<=0xffff;i++){
            uint16_t rgb=fc_midtone_565((uint16_t)i,step);
            assert((rgb>>11)==fc_midtone_channel(i>>11,31,step));
            assert(((rgb>>5)&63)==fc_midtone_channel((i>>5)&63,63,step));
            assert((rgb&31)==fc_midtone_channel(i&31,31,step));
        }
    }
    assert(!fc_valid_visuals(9u<<FC_BRIGHT_SHIFT));
    assert(fc_with_brightness(FC_LOOK_ENHANCED,5)==FC_LOOK_ENHANCED);
    assert(fc_with_brightness(FC_LOOK_CLASSIC,-5)==FC_LOOK_CLASSIC);
}

int main(void){
    check_levels();
    assert(!(FC_LOOK_CLASSIC&FC_LOOK_EXTRAS));
    assert((FC_LOOK_ENHANCED&FC_LOOK_EXTRAS)==FC_LOOK_EFFECTS);
    assert(fc_screen_flash(FC_LOOK_ENHANCED,0xff800300u)==0xff800300u);
    assert(fc_screen_flash(FC_LOOK_DIM_FLASH,0xff800300u)==0x3f200000u);
    assert(fc_screen_flash(FC_LOOK_DIM_FLASH,0x04fffc00u)==0x013f3f00u);
    int saved=fc_with_brightness(FC_LOOK_DIM_FLASH,-2);
    int look=FC_LOOK_CLASSIC|saved,texture=FC_TEXTURE_ORIGINAL;
    assert(fc_look_preset_index(look,texture)==FC_PRESET_CLASSIC);
    fc_look_switch(&look,&texture);
    assert(look==(FC_LOOK_ENHANCED|saved) && texture==FC_TEXTURE_4X);
    assert(fc_look_preset_index(look,texture)==FC_PRESET_ENHANCED);
    assert(fc_light_options(look,1)==7 && fc_surface_options(look)==3);
    const int actions[]={FC_EDIT_ACTORS,FC_EDIT_BARRIERS,FC_EDIT_FIRE};
    for(unsigned i=0;i<sizeof actions/sizeof actions[0];i++){
        fc_look_adjust(actions[i],1,0,&look,&texture);
        assert(fc_look_preset_index(look,texture)==FC_PRESET_CUSTOM);
        assert((look&FC_LOOK_COMFORT)==saved);
        fc_look_adjust(actions[i],1,0,&look,&texture);
        assert(fc_look_preset_index(look,texture)==FC_PRESET_ENHANCED);
    }
    fc_look_switch(&look,&texture);
    assert(look==(FC_LOOK_CLASSIC|saved) && texture==FC_TEXTURE_ORIGINAL);
    puts("picture options passed");
    return 0;
}

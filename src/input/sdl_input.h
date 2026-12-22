#include "platform/display_mode.h"

/* Exercise the normal SDL event path at logical menu coordinates. */
static void inject(unsigned vk, unsigned state, unsigned scan) {
    SDL_Window *window=window_probe?fc_game_window():NULL;
    SDL_WindowID id=window?SDL_GetWindowID(window):0;
    if(vk==0x10b && window_probe){
        SDL_Event wheel;
        SDL_zero(wheel);
        wheel.type=SDL_EVENT_MOUSE_WHEEL;
        wheel.wheel.windowID=id;
        wheel.wheel.integer_y=state?1:-1;
        wheel.wheel.y=(float)wheel.wheel.integer_y;
        if(!SDL_PushEvent(&wheel))exit(73);
        return;
    }
#ifdef FC_TEST_INPUT
    if(vk>0x100) { FC_TEST_INPUT(vk,state,scan); return; }
#endif
    if (!window_probe) {
        if(vk==0x100) hle_input_mouse(0x200,state,scan);
        else if(vk==1) {
            int x,y;
            hle_input_position(&x,&y);
            hle_input_mouse(state?0x201:0x202,x,y);
        } else hle_input_key(state,vk,scan);
        return;
    }
    static int x, y;
    SDL_Event e;
    SDL_zero(e);
    if(vk==0x100) {
        e.type=SDL_EVENT_MOUSE_MOTION;
        e.motion.windowID=id;
        int w=1280,h=960;
        if(window)SDL_GetWindowSize(window,&w,&h);
        /* Fit in output pixels, then send SDL events in window points. */
        int pw,ph;
        SDL_Renderer *renderer=window?SDL_GetRenderer(window):NULL;
        if(!renderer || !SDL_GetRenderOutputSize(renderer,&pw,&ph) || pw<1 || ph<1){
            pw=SDL_max(w,1);ph=SDL_max(h,1);
        }
        FcDisplayPixels fit=fc_classic_fit(pw,ph,!strcmp(hle_screen_settings(NULL,NULL),"integer"));
        int px=(pw-fit.w)/2+(int)state*fit.w/640;
        int py=(ph-fit.h)/2+(int)scan*fit.h/480;
        e.motion.x=x=(int)(((long long)px*w+pw/2)/pw);
        e.motion.y=y=(int)(((long long)py*h+ph/2)/ph);
        if(w!=1280 || h!=960)fprintf(stderr,"probe pointer window=%dx%d at=%d,%d\n",w,h,x,y);
    } else if(vk==1) {
        e.type=state ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
        e.button.windowID=id;
        e.button.button=SDL_BUTTON_LEFT;
        e.button.down=state!=0;
        e.button.x=x;
        e.button.y=y;
    } else {
        e.type=state ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.windowID=id;
        e.key.down=state!=0;
        switch (vk) {
        case 0x26: e.key.scancode=SDL_SCANCODE_UP; break;
        case 0x28: e.key.scancode=SDL_SCANCODE_DOWN; break;
        case 0x21: e.key.scancode=SDL_SCANCODE_PAGEUP; break;
        case 0x22: e.key.scancode=SDL_SCANCODE_PAGEDOWN; break;
        case 0x25: e.key.scancode=SDL_SCANCODE_LEFT; break;
        case 0x27: e.key.scancode=SDL_SCANCODE_RIGHT; break;
        case 0x1b: e.key.scancode=SDL_SCANCODE_ESCAPE; break;
        case 0x08: e.key.scancode=SDL_SCANCODE_BACKSPACE; break;
        case 0x2e: e.key.scancode=SDL_SCANCODE_DELETE; break;
        case 0x0d: e.key.scancode=SDL_SCANCODE_RETURN; break;
        case 0x09: e.key.scancode=SDL_SCANCODE_TAB; break;
        case 0x77: e.key.scancode=SDL_SCANCODE_F8; break;
        case 0x7a: e.key.scancode=SDL_SCANCODE_F11; break;
        case 0x7b: e.key.scancode=SDL_SCANCODE_F12; break;
        case 0x20: e.key.scancode=SDL_SCANCODE_SPACE; break;
        default:
            if (vk<65 || vk>90) exit(64);
            e.key.scancode=SDL_SCANCODE_A+vk-65;
        }
        e.key.key=SDL_GetKeyFromScancode(e.key.scancode,e.key.mod,false);
    }
    if(!SDL_PushEvent(&e)) exit(73);
}

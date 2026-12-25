#ifndef FC_PREVIEW_PAD_H
#define FC_PREVIEW_PAD_H
#include <SDL3/SDL.h>
#include "pad_layout.h"
#ifdef _WIN32
/* Call before the first SDL joystick initialization, including test
 * devices. Returns nonzero under Wine or Proton. Safe to repeat. */
#define FC_PAD_DRIVER_DEFAULTS 1
int fc_pad_prepare_drivers(void);
#endif
/* The SDL gamepad shares menus with the keyboard. Existing profiles keep
 * their preferences. OPENFC_CONTROLLER=1 forces it on for one launch.
 * Keyboard PLAY: left stick/d-pad arrows, LB/RB Q/W, A A (original action/tank request),
 * B Space, X or RT Z, Y Tab, Back E, Start Escape.
 * Direct PLAY: independent stick roles, classic D-pad move/turn and
 * ten remappable player-one actions in solo and split-screen play.
 * Escape remains a host key. Both stick clicks together send the report key only
 * when neither click is assigned to a gameplay action.
 * RESULTS: Map to continue, Camera to quit. Back can still exit unless
 * bound to Map. Legacy Keys sends Y as Tab and Back as E. Start/B escape
 * unless B has a result action.
 * MENU: stick pointer, d-pad focus, A click/confirm, B/Start Escape.
 * SETUP: main menu only, Start launches the selected playable mission.
 * LOADING: monitor the pad without sending menu keys or game actions.
 * PANEL: stick/d-pad arrows, A Return, B/Start Escape.
 * REMAP: the action list adds Y to clear the highlighted assignment.
 * Only navigation can switch pads in this list. Each capture stays pinned.
 * Keyboard stick and both triggers press at 8192 and release at 6144.
 * The Direct dead zone applies to both movement sticks and to left-stick
 * navigation. The old unsigned tilt gesture retains its 50% threshold.
 * Auto follows deliberate activity on a neutral, connected pad while
 * the current one is idle. TEST observes these changes without sending
 * keyboard events or gameplay actions. A session selection stays pinned.
 * Every mode/focus/device transition releases adapter-owned input. Rearming
 * requires neutral controls except for movement on an explicit mission start
 * (see fc_pad_begin_play). During rearm the press thresholds
 * define neutral, as in Test Gamepad. Call on the SDL main thread only. */
#include "pad_policy.h"
/* SDL assigns nonzero IDs for the lifetime of an attachment. */
enum { FC_PAD_AUTO=0 };
#define FC_PAD_ACTIVE_AUTO 1
/* Applying a changed layout requires neutral input. Invalid layouts do nothing. */
int fc_pad_set_layout(const fc_pad_layout *layout);
void fc_pad_get_layout(fc_pad_layout *layout);
/* Apply saved preferences only. An explicit device is a session instance ID,
 * never a device index. Fresh installations use Auto and Direct.
 * The choices survive adapter restarts. IDs are only valid for a device's
 * current attachment, including while a settings scan keeps SDL alive. */
void fc_pad_configure(int direct,SDL_JoystickID device);
int fc_pad_direct(void);
/* Frame reports use both clicks only if neither has a gameplay binding. */
int fc_pad_report_shortcut(void);
/* F8 can be assigned in controls.txt. F9 is outside the PC key table.
 * The keyboard and the virtual keys from the pad share this choice. */
void fc_pad_reserve_f8(int gameplay);
SDL_Scancode fc_pad_report_key(void);
SDL_JoystickID fc_pad_choice(void);
/* Held player-one actions to add at live input publication. Zero while
 * disabled, unfocused, disconnected, unarmed or using keyboard emulation. */
Uint32 fc_pad_actions(void);
/* At publication, require the same mode as the latest pump. This also
 * protects the interval before the next SDL poll on a new screen. */
Uint32 fc_pad_actions_for(fc_pad_mode mode);
/* Temporary device inspection for a settings draft. Keep the scan open
 * across Apply so devices retain their instance IDs during initialization.
 * End it on save, discard or cancellation. The scan never routes input. */
/* Test Gamepad shows physical motion even on a disabled axis. The
 * action label only lights when an axis is in use by that role. */
enum { FC_PAD_MOVED_X=1, FC_PAD_MOVED_Y=2 };
typedef struct {
    SDL_JoystickID instance;
    int ordinal,count,connected,start_held;
    unsigned held; /* one bit per control in fc_pad_layout order */
    Uint32 buttons; /* physical buttons for the illustrated tester */
    int horizontal,vertical,stick_active,right_stick_active;
    int percent[SDL_GAMEPAD_AXIS_COUNT];
    char name[32],input[56];
} fc_pad_info;
int fc_pad_scan_begin(void); /* Idempotent. Returns 1 on success. */
void fc_pad_scan_end(void);
int fc_pad_count(void);
SDL_JoystickID fc_pad_device(int ordinal); /* One-based, FC_PAD_AUTO if absent. */
SDL_JoystickID fc_pad_cycle(SDL_JoystickID device,int dir);
void fc_pad_describe(SDL_JoystickID device,fc_pad_info *info);
void fc_pad_preview(SDL_JoystickID device,int deadzone,fc_pad_info *info);
/* Keep press and release thresholds consistent across successive tester
 * samples. Start a meter at zero. A new connection starts unpressed. */
typedef struct { SDL_JoystickID instance; int zone,right_role,axis[SDL_GAMEPAD_AXIS_COUNT]; } fc_pad_meter;
void fc_pad_monitor(SDL_JoystickID device,int deadzone,int right_role,fc_pad_meter *meter,fc_pad_info *info);
/* Pin the device observed when selecting an action. Arm only fresh
 * presses, including taps shorter than the settings meter interval. */
typedef struct { SDL_JoystickID instance; unsigned held; int start_held; } fc_pad_capture;
enum { FC_PAD_CANCEL=-1, FC_PAD_WAIT=-2 };
int fc_pad_capture_begin(fc_pad_capture *capture,SDL_JoystickID device);
int fc_pad_capture_event(fc_pad_capture *capture,const SDL_Event *event);
void fc_pad_request(int on);
int fc_pad_enabled(void);
/* Returns 0 disabled, 1 enabled (controller may arrive later), -1 SDL error. */
int fc_pad_init(SDL_Window *window);
/* Before the existing SDL poll, and while modal panels run. Enter PANEL before
 * reading its queue. On panel exit call OFF, then the destination mode, before
 * the guest consumes input again. Never consume events in this module. */
void fc_pad_pump(fc_pad_mode mode);
/* Pump the first Direct sample of a new mission once. A pad
 * already active in setup or play can carry D-pad and assigned stick movement
 * through loading. Menu buttons must still be released. Use fc_pad_pump
 * for ordinary PLAY polls and for resuming after a pause. */
void fc_pad_begin_play(void);
/* Keep A attached to the focused item after keyboard navigation. The
 * frontend owns focus and calls this on its event thread only. */
void fc_pad_menu_focus(int navigate);
void fc_pad_shutdown(void);
int fc_pad_connected(void);
/* Both edges of a virtual key carry the adapter tag. */
int fc_pad_sent_key(const SDL_KeyboardEvent *key);
/* True only for a press generated by the controller adapter. */
int fc_pad_sent_press(const SDL_Event *event);
/* Consume the extra mouse/pad edges of one setup drag. */
int fc_pad_shared_click(const SDL_MouseButtonEvent *button,int held);
/* At dispatch, consume only a release whose key is still held by the
 * other source. The virtual key state is authoritative after a reset. */
int fc_pad_shared_release(const SDL_KeyboardEvent *key,int held);
#endif

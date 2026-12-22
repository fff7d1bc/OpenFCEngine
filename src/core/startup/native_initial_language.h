#ifndef FC_NATIVE_INITIAL_LANGUAGE_H
#define FC_NATIVE_INITIAL_LANGUAGE_H

#include <string.h>
#include "native_initial_labels.h"

/* Menus and game results share writable guest strings. Keep each label at
   the address used by the control, even when two labels read the same.
   The buffer starts cleared. Reserve space for the NUL in every slot. */
#define FC_LANG(address, capacity, literal) do {                            \
    _Static_assert(sizeof("" literal) <= (capacity), "caption " #address);  \
    memcpy(image + ((address) - 0x400000u), "" literal, sizeof("" literal));\
} while (0)

/* The three racks are ordered by weapon ID. Keep the display names used
   for the game equipment, including the short names on the heavy rack. */
static inline void fc_lang_equipment(unsigned char *image) {
    FC_LANG(0x4863b4,12,"Mini Gun");
    FC_LANG(0x4863ac, 8,"Laser");
    FC_LANG(0x48639c,16,"Flame Thrower");
    FC_LANG(0x48638c,16,"Electric Gun");
    FC_LANG(0x486380,12,"Riot Shield");

    FC_LANG(0x486378, 8,"HF 2000");
    FC_LANG(0x48636c,12,"Beam Cannon");
    FC_LANG(0x486360,12,"HV Rocket");
    FC_LANG(0x486350,16,"Fusion Torpedo");
    FC_LANG(0x486344,12,"K9 Drone");

    FC_LANG(0x48633c, 8,"Mortar");
    FC_LANG(0x48632c,16,"Plasma Flare");
    FC_LANG(0x486324, 8,"Mine");
    FC_LANG(0x486318,12,"Shockwave");
    FC_LANG(0x486310, 8,"Grenade");
}

static inline void fc_lang_settings(unsigned char *image) {
    FC_LANG(0x48666c, 4,"OK");
    FC_LANG(0x486664, 8,"Cancel");
    FC_LANG(0x486488,12,"Resume");
    FC_LANG(0x48647c,12,"End game");
    FC_LANG(0x4864c8, 8,"Audio");
    FC_LANG(0x486698,24,"Effects volume");
    FC_LANG(0x486680,16,"Music");
    FC_LANG(0x486670,16,"Movies");
    FC_LANG(0x486694, 4,"Off");
    FC_LANG(0x486494, 4,"Min");
    FC_LANG(0x486690, 4,"Max");

    FC_LANG(0x486540,16,"Display");
    FC_LANG(0x486520,32,"Windowed mode only");
    FC_LANG(0x486514,12,"Fullscreen");
    FC_LANG(0x486500,20,"Texture tint");
    FC_LANG(0x4864b8,16,"3dfx setup");
    FC_LANG(0x4864ac,12,"Filtering");
    FC_LANG(0x486498,20,"Gamma");
    FC_LANG(0x4864ec,20,"Processor");
    FC_LANG(0x4863d4,12,"Automatic");
    FC_LANG(0x4863cc, 8,"Pentium");
    FC_LANG(0x4863c0,12,"Pentium II");
    FC_LANG(0x4863e0, 4,"D3D");
    FC_LANG(0x4863e4, 8,"Glide");
}

static inline void fc_lang_controls(unsigned char *image) {
    FC_LANG(0x4864d0,28,"Set up controls");
    FC_LANG(0x486470,12,"Controller");
    FC_LANG(0x486658,12,"Player 1");
    FC_LANG(0x48664c,12,"Player 2");
    FC_LANG(0x486634,24,"Default layout");
    FC_LANG(0x486774,28,"Choose an input layout");
    FC_LANG(0x486790, 4,": ");

    /* Input profiles also use these names outside the dialogs. */
    FC_LANG(0x486574,12,"Keyboard");
    FC_LANG(0x486560,20,"Sidewinder Gamepad");
    FC_LANG(0x486550,16,"Gravis Gamepad");
    FC_LANG(0x48676c, 8,"Unknown");

    FC_LANG(0x486624,16,"Forward");
    FC_LANG(0x486614,16,"Reverse");
    FC_LANG(0x486608,12,"Turn left");
    FC_LANG(0x4865fc,12,"Turn right");
    FC_LANG(0x486594,12,"Jink left");
    FC_LANG(0x4865a0,12,"Jink right");
    FC_LANG(0x4865f0,12,"Fire gun");
    FC_LANG(0x4865e0,16,"Fire heavy");
    FC_LANG(0x4865d0,16,"Fire special");
    FC_LANG(0x4865c8, 8,"Jump");
    FC_LANG(0x4865bc,12,"Action");
    FC_LANG(0x4865ac,16,"Next target");
    FC_LANG(0x48658c, 8,"Map");
    FC_LANG(0x486580,12,"Camera");
}

static inline void fc_lang_profile(unsigned char *image) {
    /* The profile reader copies two words and one byte including NUL. */
    FC_LANG(0x4875bc,12,"X1-Alpha");
    FC_LANG(0x4867cc, 8,"-EMPTY-");
    FC_LANG(0x4867b4,12,"Save");
    FC_LANG(0x486798,28,"Progress saved.");
    FC_LANG(0x4867c0,12,"Load");
    FC_LANG(0x486810,28,"Progress loaded.");
    FC_LANG(0x4867e8,20,"Invalid save.");
    FC_LANG(0x4867fc,20,"Enter a name.");

    /* The front end routes confirmation actions by title. */
    FC_LANG(0x488bfc,12,"New Game");
    FC_LANG(0x488bd0,44,"Start a new game from the beginning?");
    FC_LANG(0x488c30,16,"Quit FutureCop");
    FC_LANG(0x488c14,28,"Exit Future Cop?");
    FC_LANG(0x488c78, 8,"Help");
    FC_LANG(0x488c64,20,"Mission missing.");
    FC_LANG(0x488ccc,16,"Display");
    FC_LANG(0x488c8c,64,"Display failed. Try a smaller size or windowed mode.");
    FC_LANG(0x488d18,20,"3D display");
    FC_LANG(0x488cdc,60,"3D mode failed. Try a lower resolution.");
}

static inline void fc_lang_network(unsigned char *image) {
    FC_LANG(0x486418,20,"Split screen");
    /* The local session copies a pair of fixed eight-byte names in
       reverse seat order. The spaces on the control labels don't apply. */
    FC_LANG(0x48706c, 8,"Player2");
    FC_LANG(0x487074, 8,"Player1");
    FC_LANG(0x4866ec, 8,"Network");
    FC_LANG(0x486434,20,"Link status");
    FC_LANG(0x486448,12,"Your name");
    FC_LANG(0x486454,12,"Game name");
    FC_LANG(0x486460,16,"Connection");
    FC_LANG(0x48690c,24,"Choose a connection");
    FC_LANG(0x486924,28,"<Choose a provider>");
    FC_LANG(0x486940,36,"Requires DirectX 5 or newer.");
    FC_LANG(0x486878,28,"Try a different connection.");
    FC_LANG(0x486894,52,"Could not select the network provider.");
    FC_LANG(0x4868c8,32,"Provider unavailable.");
    FC_LANG(0x486870, 8,"Session");
    FC_LANG(0x486ae4,28,"Network error");

    FC_LANG(0x48642c, 8,"Host");
    FC_LANG(0x486964,20,"Host a game");
    FC_LANG(0x4868e8,24,"Select Host to begin.");
    FC_LANG(0x48682c,28,"Waiting for a player...");
    FC_LANG(0x486848,40,"Could not start a hosted game.");

    FC_LANG(0x4863f8, 8,"Join");
    FC_LANG(0x486a90,20,"Join a game");
    FC_LANG(0x486978,24,"Select Join to enter.");
    FC_LANG(0x486400,24,"Games found");
    FC_LANG(0x4866b0,24,"Pick a game to join.");
    FC_LANG(0x486990,16,"Choose game");
    FC_LANG(0x4869a0,24,"Finding games...");
    FC_LANG(0x486a58,36,"Could not list games.");
    FC_LANG(0x486a30,28,"Search for games again?");
    FC_LANG(0x486a4c,12,"Go on?");
    FC_LANG(0x4869b8,28,"Waiting for approval...");
    FC_LANG(0x486a7c,20,"Join refused");
    FC_LANG(0x4869d4,40,"Could not join this game.");
    FC_LANG(0x486a04,44,"Join failed. %s");

    /* The peer name is drawn separately from its heading. Notices use
       a single name substitution, followed by a Windows line ending. */
    FC_LANG(0x488c40,14,FC_MENU_CONNECTION);
    FC_LANG(0x4869fc, 8,"unknown");
    FC_LANG(0x486aa4,28,"You are now the host.\r\n");
    FC_LANG(0x486ac0,20,"\"%s\" joined\r\n");
    FC_LANG(0x486ad4,16,"\"%s\" left\r\n");
    FC_LANG(0x4866c8,36,"The other player disconnected.");
    FC_LANG(0x4873f0,20,"Link lost");
    FC_LANG(0x487404,28,"Players out of sync");
}

/* Compact explanations for the old DirectPlay status slots. The session
   service acts on result codes. These strings are display text only. */
static inline void fc_lang_provider_status(unsigned char *image) {
    FC_LANG(0x486b28, 8,"OK");
    FC_LANG(0x486b00,20,"Not signed in");
    FC_LANG(0x486b14,20,"Sign-in refused");
    FC_LANG(0x486b38,20,"CAPI missing");
    FC_LANG(0x486b4c,32,"No encryption support");
    FC_LANG(0x486b6c,32,"Security package missing");
    FC_LANG(0x486b8c,20,"Signing failed");
    FC_LANG(0x486ba0,24,"Encryption failed");
    FC_LANG(0x486bb8,20,"SSPI missing");
    FC_LANG(0x486bcc,28,"Authentication failed");

    FC_LANG(0x486be8,20,"Not registered");
    FC_LANG(0x486bfc,24,"Already registered");
    FC_LANG(0x486c14,28,"Provider already loaded");
    FC_LANG(0x486c30,20,"No lobby");
    FC_LANG(0x486c44,28,"Unknown application");
    FC_LANG(0x486c60,24,"No provider");
    FC_LANG(0x486c78,24,"Invalid interface");
    FC_LANG(0x486c90,20,"Game not running");
    FC_LANG(0x486ca4,24,"Launch failed");
}

static inline void fc_lang_session_status(unsigned char *image) {
    FC_LANG(0x486cbc,24,"Buffer too large");
    FC_LANG(0x486cd4,16,"Aborted");
    FC_LANG(0x486ce4,16,"Canceled");
    FC_LANG(0x486cf4,20,"Unhandled event");
    FC_LANG(0x486d08,24,"Invalid priority");
    FC_LANG(0x486d20,20,"Cancel failed");
    FC_LANG(0x486d34,24,"Unknown message");
    FC_LANG(0x486d4c,24,"Connection lost");
    FC_LANG(0x486d64,20,"Connecting");
    FC_LANG(0x486d78,24,"Wrong password");
    FC_LANG(0x486d90,20,"Closed to joins");
    FC_LANG(0x486da4,20,"Not initialized");
    FC_LANG(0x486db8,20,"Session lost");
    FC_LANG(0x486dcc,20,"Player lost");
    FC_LANG(0x486de0,28,"Server start failed");
    FC_LANG(0x486dfc,20,"User canceled");
    FC_LANG(0x486e10,12,"Busy");
    FC_LANG(0x486e1c,20,"Unavailable");
    FC_LANG(0x486e30,16,"Timed out");
    FC_LANG(0x486e40,20,"Send too large");
    FC_LANG(0x486e54,20,"No games");
    FC_LANG(0x486e68,16,"No players");
    FC_LANG(0x486e78,24,"No name server");
    FC_LANG(0x486e90,20,"No messages");
    FC_LANG(0x486ea4,20,"No connection");
}

static inline void fc_lang_request_status(unsigned char *image) {
    FC_LANG(0x486eb8,16,"No features");
    FC_LANG(0x486ec8,20,"Invalid group");
    FC_LANG(0x486edc,20,"Invalid player");
    FC_LANG(0x486ef0,20,"Invalid object");
    FC_LANG(0x486f04,20,"Invalid flags");
    FC_LANG(0x486f18,16,"Exception");
    FC_LANG(0x486f28,28,"Capabilities pending");
    FC_LANG(0x486f44,24,"Session setup failed");
    FC_LANG(0x486f5c,24,"Player setup failed");
    FC_LANG(0x486f74,24,"Group setup failed");
    FC_LANG(0x486f8c,20,"Cannot add player");
    FC_LANG(0x486fa0,24,"Buffer too small");
    FC_LANG(0x486fb8,20,"Players active");
    FC_LANG(0x486fcc,20,"Access denied");
    FC_LANG(0x486fe0,28,"Already initialized");

    FC_LANG(0x486ffc,20,"Invalid arguments");
    FC_LANG(0x487010,20,"Out of memory");
    FC_LANG(0x487024,16,"General error");
    FC_LANG(0x487034,20,"No interface");
    FC_LANG(0x487048,20,"Unsupported");
    FC_LANG(0x48705c,16,"Pending");
}

/* These are game-font rows. The two ink commands mark a control name
   independently of the player's current button assignments. */
#define FC_LANG_ACTION(name) "\023" name "\022"
#define FC_LANG_QUIT FC_LANG_ACTION("CAMERA") " to quit"
static inline void fc_lang_results(unsigned char *image) {
    FC_LANG(0x4873e4,12,"W I N N E R");
    FC_LANG(0x4873d8,12,"L O S E R");
    /* The board replaces bytes six and seven with the level number. */
    FC_LANG(0x4873cc,12,"LEVEL 10");
    FC_LANG(0x4873c4, 8,"Created");
    FC_LANG(0x4873b8,12,"Destroyed");
    FC_LANG(0x4873b0, 8,"Claimed");
    FC_LANG(0x4873a8, 8,"Deaths");
    FC_LANG(0x4873a0, 8,"Kills");
    FC_LANG(0x487398, 8,"Tanks");
    FC_LANG(0x487390, 8,"Jets");
    FC_LANG(0x487380,16,"Dreadnoughts");
    FC_LANG(0x48736c,20,"Flying Fortresses");
    FC_LANG(0x487364, 8,"Turrets");
    FC_LANG(0x487350,20,"Outposts Claimed");
    FC_LANG(0x487348, 8,"Walkers");
    FC_LANG(0x487338,16,"Current Points");
    FC_LANG(0x487328,16,"Points Scored");
    FC_LANG(0x48731c,12,"Total Time");
    FC_LANG(0x487310,12,"First Death");
    FC_LANG(0x487300,16,"First Outpost");
    FC_LANG(0x4872f0,16,"Time as Walker");
    FC_LANG(0x4872dc,20,"Time as Hovercraft");
    FC_LANG(0x487234,32,FC_LANG_QUIT);
    FC_LANG(0x487254,72,FC_LANG_ACTION("MAP") " to continue or " FC_LANG_QUIT);
    FC_LANG(0x48729c,64,FC_LANG_ACTION("MAP") " to replay or " FC_LANG_QUIT);
}
#undef FC_LANG_QUIT
#undef FC_LANG_ACTION
#undef FC_LANG

static inline void fc_init_language(unsigned char *image) {
    fc_lang_equipment(image);
    fc_lang_settings(image);
    fc_lang_controls(image);
    fc_lang_profile(image);
    fc_lang_network(image);
    fc_lang_provider_status(image);
    fc_lang_session_status(image);
    fc_lang_request_status(image);
    fc_lang_results(image);
}

#endif

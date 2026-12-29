/* Speech clips can supply a picture to both the HUD and a screen in
   the world. The loader owns the clip. The radio update publishes a
   pointer to a single frame and the stream ID for the two consumers. */
#ifndef FC_REWRITE_RADIO_LAYOUT_H
#define FC_REWRITE_RADIO_LAYOUT_H
#include <stdint.h>

enum {
    PC_RADIO_FRAME=0x50e8ec, PC_RADIO_STREAM=0x50e8f0
};

/* Each accepted world-screen request increments a 32-bit count. Expiry
   releases one request. Any nonzero count suppresses the HUD portrait.
   The class 34 actor keeps a state byte and the signed 16-bit stream ID. */
enum {
    PC_RADIO_SCREEN_COUNT=0x511c10,
    VIDEO_FLAGS=160, VIDEO_STREAM=164
};

/* The stream image is a handle. Its data begins with a frame count
   and 256 two-byte palette entries, followed by 64x48 indexed frames. */
enum {
    PC_RADIO_STORAGE_BYTES=0x34a54, PC_RADIO_RESOURCE_BYTES=48,
    PC_RADIO_HEADER_BYTES=4+256*2,
    PC_RADIO_FRAME_BYTES=64*48,
    PC_RADIO_ROW_BYTES=256, PC_RADIO_ROWS=PC_RADIO_FRAME_BYTES/PC_RADIO_ROW_BYTES,
    PC_RADIO_CAPACITY=(PC_RADIO_STORAGE_BYTES-PC_RADIO_RESOURCE_BYTES-PC_RADIO_HEADER_BYTES)/PC_RADIO_FRAME_BYTES
};

#endif

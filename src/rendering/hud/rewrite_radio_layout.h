/* Speech clips can supply a picture to both the HUD and a screen in
   the world. The loader owns the clip. The radio update publishes a
   pointer to a single frame and the stream ID for the two consumers. */
#ifndef FC_REWRITE_RADIO_LAYOUT_H
#define FC_REWRITE_RADIO_LAYOUT_H

enum {
    STREAM_FRAME_START=0x4a0210, STREAM_IMAGE=0x4a0368, STREAM_STATE=0x4a0404,
    PC_RADIO_FRAME=0x50e8ec, PC_RADIO_STREAM=0x50e8f0
};

/* *STREAM_IMAGE points to a handle. Its data begins with a frame count
   and 256 two-byte palette entries, followed by 64x48 indexed frames. */
enum {
    PC_RADIO_HEADER_BYTES=4+256*2,
    PC_RADIO_FRAME_BYTES=64*48
};
#endif

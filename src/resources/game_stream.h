#ifndef FC_GAME_STREAM_H
#define FC_GAME_STREAM_H
#include <stdint.h>

/* Each music packet keeps its source block alive during upload. */
typedef struct {
    const uint8_t *data;
    uint32_t bytes,packet;
} FcMusicPacket;

FcMusicPacket fc_stream_take_packet(void);
void fc_stream_return_packet(uint32_t packet);
void fc_stream_release_music(void);
void fc_stream_resume(int check_volume);
void fc_stream_watch(void);
uint32_t fc_stream_speech_key(void);
void fc_stream_release_speech(void);

void fc_stream_open(const char *mission);
void fc_stream_close(void);
void fc_stream_set_resources(uint32_t table);
uint32_t fc_stream_progress(void);
uint32_t fc_poll_resource(int parse);
void fc_stream_colours(void);
void fc_register_bitmap(uint32_t resource);

uint32_t fc_stream_append(uint32_t key);
uint32_t fc_stream_first(uint32_t key);
int fc_stream_request(uint32_t key,uint32_t actor,int force);
void fc_stream_service(void);
void fc_stream_interrupt(void);
uint32_t fc_stream_radio_frame(void);
uint32_t fc_stream_palette(void);
uint32_t fc_stream_frame_start(void);
uint8_t fc_stream_flags(void);
uint32_t fc_stream_image(void);
#endif

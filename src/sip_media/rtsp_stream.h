#ifndef RTSP_STREAM_H
#define RTSP_STREAM_H

#include <stddef.h>

typedef void (*rtsp_stream_client_callback_t)(int video_clients,
                                              int audio_clients,
                                              void *user_data);

int rtsp_stream_start(int port, const char *local_ip, int video_enabled,
                      const char *auth_user, const char *auth_pass);
void rtsp_stream_stop(void);
void rtsp_stream_set_video_enabled(int enabled);
/* Six hex digits; invalid values are ignored. */
void rtsp_stream_set_h264_profile_level_id(const char *profile_level_id);
int rtsp_stream_get_video_pipe_fd(void);
int rtsp_stream_get_video_client_count(void);
int rtsp_stream_get_audio_client_count(void);
void rtsp_stream_set_client_callback(rtsp_stream_client_callback_t callback,
                                     void *user_data);
void rtsp_stream_send_audio_rtp(const unsigned char *rtp_packet, size_t len);

/*
 * ONVIF audio backchannel (sendonly PCMA, trackID=2). Offered only to clients
 * that ask for it (ONVIF Require header or go2rtc) while enabled. The gate is
 * asked before each 20 ms frame is played; returning 0 drops the frame. The
 * backchannel itself never sends any intercom command.
 */
typedef int (*rtsp_stream_backchannel_gate_t)(void *user_data);
void rtsp_stream_set_backchannel_enabled(int enabled);
void rtsp_stream_set_backchannel_gate(rtsp_stream_backchannel_gate_t gate,
                                      void *user_data);

#endif

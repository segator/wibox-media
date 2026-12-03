#ifndef WIBOX_RUNTIME_CONFIG_H
#define WIBOX_RUNTIME_CONFIG_H

#include <stddef.h>

int clamp_video_bitrate(int bitrate_kbps);
int clamp_video_gop_n(int gop_n);
int clamp_video_idr_interval(int idr_interval);
int clamp_video_brc_mode(int brc_mode);
int clamp_video_rtsp_periodic_idr_ms(int interval_ms);
int clamp_outgoing_call_timeout(int timeout_seconds);
int clamp_ring_snapshot_delay(int delay_ms);
int clamp_recording_max_seconds(int seconds);
int clamp_sip_incoming_requires_ring_ms(int value_ms);
int clamp_sip_incoming_block_after_hangup_ms(int value_ms);
int clamp_hangup_on_door_unlock_delay_ms(int value_ms);
/*
 * Effective secondary-camera duration for one request. max_ms is first clamped
 * to the configured hard limits; requested_ms <= 0 selects max_ms, otherwise
 * the request is clamped to [VIDEO_SECONDARY_MIN_MS, max_ms].
 */
int clamp_secondary_camera_duration_ms(int requested_ms, int max_ms);
int normalize_sip_target_uri(const char *input, char *out, size_t out_size);

#endif

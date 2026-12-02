#ifndef CONFIG_H
#define CONFIG_H

#include <stddef.h>

// Configuration structure
typedef struct {
    // SIP Configuration
    int sip_outgoing_call_enabled;
    int hangup_on_door_unlock;
    char outgoing_call_target[256];
    int outgoing_call_timeout;
    int sip_port;
    int rtp_port;
    int sip_incoming_calls_enabled;
    char sip_allowed_peers[256];
    int sip_incoming_requires_ring_ms;
    int sip_incoming_block_after_hangup_ms;
    int hangup_on_door_unlock_delay_ms;
    int developer_simulated_ding_opens_panel;
    int video_enabled;
    int video_rtp_port;
    int video_payload_type;
    int video_bitrate_kbps;
    int video_gop_n;
    int video_idr_interval;
    int video_brc_mode;
    int video_rtsp_periodic_idr_ms;
    char video_h264_profile_level_id[8];
    // Secondary (hall) camera via the F1 auxiliary output while the line is
    // open. Off by default; installation-specific (see docs/sip_media.md).
    int video_secondary_enabled;
    int video_secondary_max_ms;
    // Hardware OSD status band on the main stream (see video_osd.h).
    int video_osd_status_enabled;
    int video_osd_connecting_ms;
    char video_osd_text_idle[128];       // UTF-8, at most 32 characters
    char video_osd_text_connecting[128]; // UTF-8, at most 32 characters
    // Street camera on demand ("monitor"): opens the idle line with
    // START_CALL for monitor_max_seconds. Off by default (shared bus).
    int monitor_enabled;
    int monitor_max_seconds;
    int ring_snapshot_delay_ms;
    int video_recording_enabled;
    char video_recording_path[256];
    int video_recording_max_seconds;
    int rtsp_enabled;
    int rtsp_port;
    char rtsp_auth_user[64];
    char rtsp_auth_pass[64];
    int rtsp_intercom_line_enabled;
    int rtsp_intercom_line_max_seconds;
    // ONVIF audio backchannel (trackID=2). Never opens the building line.
    int rtsp_backchannel_enabled;
    int rtsp_backchannel_requires_line;
    // Audio capture silence detection (health).
    int audio_silence_recovery_enabled;
    int audio_silence_reboot_enabled;

    // Pipe Configuration
    char sip_listen_pipe[256];

    // Message Configuration
    char ding_message[32];

    // Intercom serial listener
    int serial_listener_enabled;
    char intercom_device[256];
    int intercom_reopen_guard_ms;

    // MQTT/Home Assistant
    int mqtt_enabled;
    char mqtt_host[128];
    char mqtt_user[128];
    char mqtt_pass[128];
    char mqtt_homeassistant_prefix[128];
    char mqtt_base_topic[128];
    char mqtt_device_id[128];
    char mqtt_device_name[128];
    int firmware_update_enabled;
    char firmware_update_repo[128];

    // Prometheus metrics exporter
    int prometheus_enabled;
    int prometheus_port;

    // Hardware watchdog
    int hardware_watchdog_enabled;
    char hardware_watchdog_device[256];
    int hardware_watchdog_timeout_seconds;
    int hardware_watchdog_feed_interval_seconds;

    // Audio Configuration
    int audio_buffer_size;
    int audio_chip_gpio;
    int audio_input_gain_percent;
    int audio_output_volume_percent;
    int audio_line_mute_ms;
} wibox_config_t;

/**
 * Load configuration from file
 * @param config_file Path to configuration file
 * @param config Pointer to configuration structure to fill
 * @return 0 on success, -1 on error
 */
#define VIDEO_SECONDARY_MIN_MS 1000
#define VIDEO_SECONDARY_MAX_MS 15000
#define VIDEO_SECONDARY_DEFAULT_MS 5000

/**
 * Clamp the secondary-camera maximum duration to
 * [VIDEO_SECONDARY_MIN_MS, VIDEO_SECONDARY_MAX_MS].
 */
int config_clamp_video_secondary_max_ms(int value_ms);

/* Street camera on demand: hold time in seconds. */
#define MONITOR_MIN_SECONDS 5
#define MONITOR_MAX_SECONDS 60
#define MONITOR_DEFAULT_SECONDS 20

/** Clamp monitor_max_seconds to [MONITOR_MIN_SECONDS, MONITOR_MAX_SECONDS]. */
int config_clamp_monitor_max_seconds(int value_seconds);

int config_load(const char* config_file, wibox_config_t* config);

/**
 * Initialize configuration with default values
 * @param config Pointer to configuration structure to initialize
 */
void config_init_defaults(wibox_config_t* config);

/**
 * Print current configuration (for debugging)
 * @param config Pointer to configuration structure
 */
void config_print(const wibox_config_t* config);

/**
 * Validate a GitHub "owner/repo" for firmware_update_repo. Surrounding
 * whitespace is trimmed. owner: 1-39 of [A-Za-z0-9-], not starting or ending
 * with '-'; repo: 1-100 of [A-Za-z0-9._-], not "." or "..", no "..". No
 * scheme, URL, spaces or extra slashes. On success the trimmed value is
 * copied to out. Returns 0 if valid, -1 otherwise (out is then untouched).
 */
int config_validate_github_repo(const char* input, char* out, size_t out_size);

/**
 * Set key=value in a sip_media.conf file: replaces the first line for key or
 * appends one, keeping every other line. Written to a temporary file next to
 * it and renamed into place. Returns 0 on success, -1 on error.
 */
int config_set_value(const char* config_file, const char* key, const char* value);

#endif // CONFIG_H

#include "config.h"
#include "video_osd.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>

#define THIS_FILE "config"

// Helper function to trim whitespace
static char* trim_whitespace(char* str) {
    char* end;

    // Trim leading space
    while (isspace((unsigned char)*str)) str++;

    if (*str == 0) return str;

    // Trim trailing space
    end = str + strlen(str) - 1;
    while (end > str && isspace((unsigned char)*end)) end--;

    // Write new null terminator
    end[1] = '\0';

    return str;
}

/* RFC 6184 profile-level-id: exactly six hex digits. */
static int config_is_profile_level_id(const char* value) {
    int i;

    if (!value) return 0;
    for (i = 0; i < 6; i++) {
        if (!isxdigit((unsigned char)value[i])) return 0;
    }
    return value[6] == '\0';
}

void config_init_defaults(wibox_config_t* config) {
    if (!config) return;

    // SIP Configuration
    config->sip_outgoing_call_enabled = 1;
    config->hangup_on_door_unlock = 1;
    strcpy(config->outgoing_call_target, "sip:1000@192.168.0.31:5060");
    config->outgoing_call_timeout = 60;
    config->sip_port = 5060;
    config->rtp_port = 8000;
    config->sip_incoming_calls_enabled = 1;
    strcpy(config->sip_allowed_peers, "auto");
    config->sip_incoming_requires_ring_ms = 0;
    config->sip_incoming_block_after_hangup_ms = 0;
    config->hangup_on_door_unlock_delay_ms = 0;
    config->developer_simulated_ding_opens_panel = 0;
    config->video_enabled = 0;
    config->video_rtp_port = 8002;
    config->video_payload_type = 96;
    config->video_bitrate_kbps = 4096;
    config->video_gop_n = 25;
    config->video_idr_interval = 1;
    config->video_brc_mode = 0;
    config->video_rtsp_periodic_idr_ms = 0;
    snprintf(config->video_h264_profile_level_id,
             sizeof(config->video_h264_profile_level_id), "%s", "42e01e");
    config->video_secondary_enabled = 0;
    config->video_secondary_max_ms = VIDEO_SECONDARY_DEFAULT_MS;
    config->video_osd_status_enabled = 0;
    config->video_osd_connecting_ms = VIDEO_OSD_CONNECTING_MS_DEFAULT;
    snprintf(config->video_osd_text_idle, sizeof(config->video_osd_text_idle), "%s",
             VIDEO_OSD_TEXT_IDLE_DEFAULT);
    snprintf(config->video_osd_text_connecting, sizeof(config->video_osd_text_connecting),
             "%s", VIDEO_OSD_TEXT_CONNECTING_DEFAULT);
    config->monitor_enabled = 0;
    config->monitor_max_seconds = MONITOR_DEFAULT_SECONDS;
    config->ring_snapshot_delay_ms = 2000;
    config->video_recording_enabled = 0;
    strcpy(config->video_recording_path, "/tmp/wibox-last-call.h264");
    config->video_recording_max_seconds = 30;
    config->rtsp_enabled = 0;
    config->rtsp_port = 8554;
    config->rtsp_auth_user[0] = '\0';
    config->rtsp_auth_pass[0] = '\0';
    config->rtsp_intercom_line_enabled = 0;  /* off: never occupy the shared bus by default */
    config->rtsp_intercom_line_max_seconds = 180;
    config->rtsp_backchannel_enabled = 1;
    config->rtsp_backchannel_requires_line = 1;
    config->audio_silence_recovery_enabled = 1;
    config->audio_silence_reboot_enabled = 0;

    // Pipe Configuration
    strcpy(config->sip_listen_pipe, "/tmp/pipe_sip");

    // Message Configuration
    strcpy(config->ding_message, "DING");

    // Intercom serial listener
    config->serial_listener_enabled = 1;
    strcpy(config->intercom_device, "/dev/ttySGK1");
    config->intercom_reopen_guard_ms = 0;

    // MQTT/Home Assistant
    config->mqtt_enabled = 1;
    strcpy(config->mqtt_host, "127.0.0.1");
    config->mqtt_user[0] = '\0';
    config->mqtt_pass[0] = '\0';
    strcpy(config->mqtt_homeassistant_prefix, "homeassistant");
    config->mqtt_base_topic[0] = '\0';
    config->mqtt_device_id[0] = '\0';
    config->mqtt_device_name[0] = '\0';
    config->firmware_update_enabled = 1;
    strcpy(config->firmware_update_repo, "segator/wibox-media");

    // Prometheus metrics exporter
    config->prometheus_enabled = 1;
    config->prometheus_port = 9617;

    // Hardware watchdog
    config->hardware_watchdog_enabled = 1;
    strcpy(config->hardware_watchdog_device, "/dev/watchdog");
    config->hardware_watchdog_timeout_seconds = 30;
    config->hardware_watchdog_feed_interval_seconds = 5;

    // Audio Configuration
    config->audio_buffer_size = 160;
    config->audio_chip_gpio = 18;
    config->audio_input_gain_percent = 35;
    config->audio_output_volume_percent = 50;
    config->audio_line_mute_ms = 900;
}

int config_clamp_video_secondary_max_ms(int value_ms) {
    if (value_ms < VIDEO_SECONDARY_MIN_MS) return VIDEO_SECONDARY_MIN_MS;
    if (value_ms > VIDEO_SECONDARY_MAX_MS) return VIDEO_SECONDARY_MAX_MS;
    return value_ms;
}

/* Bounded copy that never ends inside a UTF-8 multi-byte sequence. The
 * 32-character limit is applied by video_osd_text_normalize() at runtime. */
static void config_copy_utf8(char* out, size_t out_size, const char* value) {
    size_t len = strlen(value);

    if (len >= out_size) {
        len = out_size - 1;
        while (len > 0 && ((unsigned char)value[len] & 0xC0) == 0x80) {
            len--;
        }
    }
    memcpy(out, value, len);
    out[len] = '\0';
}

int config_clamp_monitor_max_seconds(int value_seconds) {
    if (value_seconds < MONITOR_MIN_SECONDS) return MONITOR_MIN_SECONDS;
    if (value_seconds > MONITOR_MAX_SECONDS) return MONITOR_MAX_SECONDS;
    return value_seconds;
}

static int parse_config_line(const char* line, wibox_config_t* config) {
    char key[256], value[256];
    char* equals_pos;
    char line_copy[512];

    // Make a copy of the line for processing
    strncpy(line_copy, line, sizeof(line_copy) - 1);
    line_copy[sizeof(line_copy) - 1] = '\0';

    // Skip comments and empty lines
    char* trimmed = trim_whitespace(line_copy);
    if (trimmed[0] == '#' || trimmed[0] == '\0') {
        return 0; // Skip this line
    }

    // Find the equals sign
    equals_pos = strchr(trimmed, '=');
    if (!equals_pos) {
        printf("Invalid config line (no '='): %s\n", line);
        return -1;
    }

    // Split key and value. Bounded copies: a long line (line_copy is 512) could
    // otherwise strcpy more than key/value hold (256 each) and smash the stack.
    *equals_pos = '\0';
    strncpy(key, trim_whitespace(trimmed), sizeof(key) - 1);
    key[sizeof(key) - 1] = '\0';
    strncpy(value, trim_whitespace(equals_pos + 1), sizeof(value) - 1);
    value[sizeof(value) - 1] = '\0';

    // Remove quotes from value if present
    if ((value[0] == '"' && value[strlen(value)-1] == '"') ||
        (value[0] == '\'' && value[strlen(value)-1] == '\'')) {
        value[strlen(value)-1] = '\0';
        memmove(value, value + 1, strlen(value));
    }

    // Parse configuration values
    if (strcmp(key, "sip_outgoing_call_enabled") == 0) {
        config->sip_outgoing_call_enabled = atoi(value) ? 1 : 0;
    } else if (strcmp(key, "hangup_on_door_unlock") == 0) {
        config->hangup_on_door_unlock = atoi(value) ? 1 : 0;
    } else if (strcmp(key, "outgoing_call_target") == 0) {
        strncpy(config->outgoing_call_target, value, sizeof(config->outgoing_call_target) - 1);
        config->outgoing_call_target[sizeof(config->outgoing_call_target) - 1] = '\0';
    } else if (strcmp(key, "outgoing_call_timeout") == 0) {
        config->outgoing_call_timeout = atoi(value);
    } else if (strcmp(key, "sip_port") == 0) {
        config->sip_port = atoi(value);
    } else if (strcmp(key, "rtp_port") == 0) {
        config->rtp_port = atoi(value);
    } else if (strcmp(key, "sip_incoming_calls_enabled") == 0) {
        config->sip_incoming_calls_enabled = atoi(value) ? 1 : 0;
    } else if (strcmp(key, "sip_incoming_requires_ring_ms") == 0) {
        config->sip_incoming_requires_ring_ms = atoi(value);
    } else if (strcmp(key, "sip_incoming_block_after_hangup_ms") == 0) {
        config->sip_incoming_block_after_hangup_ms = atoi(value);
    } else if (strcmp(key, "hangup_on_door_unlock_delay_ms") == 0) {
        config->hangup_on_door_unlock_delay_ms = atoi(value);
    } else if (strcmp(key, "developer_simulated_ding_opens_panel") == 0) {
        config->developer_simulated_ding_opens_panel = atoi(value) ? 1 : 0;
    } else if (strcmp(key, "sip_allowed_peers") == 0) {
        strncpy(config->sip_allowed_peers, value, sizeof(config->sip_allowed_peers) - 1);
        config->sip_allowed_peers[sizeof(config->sip_allowed_peers) - 1] = '\0';
    } else if (strcmp(key, "video_enabled") == 0) {
        config->video_enabled = atoi(value);
    } else if (strcmp(key, "video_rtp_port") == 0) {
        config->video_rtp_port = atoi(value);
    } else if (strcmp(key, "video_payload_type") == 0) {
        config->video_payload_type = atoi(value);
    } else if (strcmp(key, "video_bitrate_kbps") == 0) {
        config->video_bitrate_kbps = atoi(value);
    } else if (strcmp(key, "video_gop_n") == 0) {
        config->video_gop_n = atoi(value);
    } else if (strcmp(key, "video_idr_interval") == 0) {
        config->video_idr_interval = atoi(value);
    } else if (strcmp(key, "video_brc_mode") == 0) {
        config->video_brc_mode = atoi(value);
    } else if (strcmp(key, "video_rtsp_periodic_idr_ms") == 0) {
        config->video_rtsp_periodic_idr_ms = atoi(value);
    } else if (strcmp(key, "video_h264_profile_level_id") == 0) {
        if (config_is_profile_level_id(value)) {
            snprintf(config->video_h264_profile_level_id,
                     sizeof(config->video_h264_profile_level_id), "%.6s", value);
        }
    } else if (strcmp(key, "video_secondary_enabled") == 0) {
        config->video_secondary_enabled = atoi(value) ? 1 : 0;
    } else if (strcmp(key, "video_secondary_max_ms") == 0) {
        config->video_secondary_max_ms =
            config_clamp_video_secondary_max_ms(atoi(value));
    } else if (strcmp(key, "video_osd_status_enabled") == 0) {
        config->video_osd_status_enabled = atoi(value) ? 1 : 0;
    } else if (strcmp(key, "video_osd_connecting_ms") == 0) {
        config->video_osd_connecting_ms = atoi(value);
        if (config->video_osd_connecting_ms < 0) {
            config->video_osd_connecting_ms = 0;
        } else if (config->video_osd_connecting_ms > VIDEO_OSD_CONNECTING_MS_MAX) {
            config->video_osd_connecting_ms = VIDEO_OSD_CONNECTING_MS_MAX;
        }
    } else if (strcmp(key, "video_osd_text_idle") == 0) {
        config_copy_utf8(config->video_osd_text_idle,
                         sizeof(config->video_osd_text_idle), value);
    } else if (strcmp(key, "video_osd_text_connecting") == 0) {
        config_copy_utf8(config->video_osd_text_connecting,
                         sizeof(config->video_osd_text_connecting), value);
    } else if (strcmp(key, "monitor_enabled") == 0) {
        config->monitor_enabled = atoi(value) ? 1 : 0;
    } else if (strcmp(key, "monitor_max_seconds") == 0) {
        config->monitor_max_seconds =
            config_clamp_monitor_max_seconds(atoi(value));
    } else if (strcmp(key, "ring_snapshot_delay_ms") == 0) {
        config->ring_snapshot_delay_ms = atoi(value);
    } else if (strcmp(key, "video_recording_enabled") == 0) {
        config->video_recording_enabled = atoi(value);
    } else if (strcmp(key, "video_recording_path") == 0) {
        strncpy(config->video_recording_path, value, sizeof(config->video_recording_path) - 1);
        config->video_recording_path[sizeof(config->video_recording_path) - 1] = '\0';
    } else if (strcmp(key, "video_recording_max_seconds") == 0) {
        config->video_recording_max_seconds = atoi(value);
    } else if (strcmp(key, "rtsp_enabled") == 0) {
        config->rtsp_enabled = atoi(value);
    } else if (strcmp(key, "rtsp_port") == 0) {
        config->rtsp_port = atoi(value);
    } else if (strcmp(key, "rtsp_auth_user") == 0) {
        strncpy(config->rtsp_auth_user, value, sizeof(config->rtsp_auth_user) - 1);
        config->rtsp_auth_user[sizeof(config->rtsp_auth_user) - 1] = '\0';
    } else if (strcmp(key, "rtsp_auth_pass") == 0) {
        strncpy(config->rtsp_auth_pass, value, sizeof(config->rtsp_auth_pass) - 1);
        config->rtsp_auth_pass[sizeof(config->rtsp_auth_pass) - 1] = '\0';
    } else if (strcmp(key, "rtsp_intercom_line_enabled") == 0) {
        config->rtsp_intercom_line_enabled = atoi(value) ? 1 : 0;
    } else if (strcmp(key, "rtsp_intercom_line_max_seconds") == 0) {
        config->rtsp_intercom_line_max_seconds = atoi(value);
        if (config->rtsp_intercom_line_max_seconds < 0) {
            config->rtsp_intercom_line_max_seconds = 0;
        } else if (config->rtsp_intercom_line_max_seconds > 3600) {
            config->rtsp_intercom_line_max_seconds = 3600;
        }
    } else if (strcmp(key, "rtsp_backchannel_enabled") == 0) {
        config->rtsp_backchannel_enabled = atoi(value) ? 1 : 0;
    } else if (strcmp(key, "rtsp_backchannel_requires_line") == 0) {
        config->rtsp_backchannel_requires_line = atoi(value) ? 1 : 0;
    } else if (strcmp(key, "audio_silence_recovery_enabled") == 0) {
        config->audio_silence_recovery_enabled = atoi(value) ? 1 : 0;
    } else if (strcmp(key, "audio_silence_reboot_enabled") == 0) {
        config->audio_silence_reboot_enabled = atoi(value) ? 1 : 0;
    } else if (strcmp(key, "video_bridge_path") == 0) {
        return 0; /* legacy standalone video bridge config, ignored */
    } else if (strcmp(key, "audio_ai_pipe") == 0) {
        return 0; /* legacy named-pipe config, ignored */
    } else if (strcmp(key, "audio_ao_pipe") == 0) {
        return 0; /* legacy named-pipe config, ignored */
    } else if (strcmp(key, "sip_listen_pipe") == 0) {
        strncpy(config->sip_listen_pipe, value, sizeof(config->sip_listen_pipe) - 1);
        config->sip_listen_pipe[sizeof(config->sip_listen_pipe) - 1] = '\0';
    } else if (strcmp(key, "audio_bridge_pipe") == 0) {
        return 0; /* legacy named-pipe config, ignored */
    } else if (strcmp(key, "ding_message") == 0) {
        strncpy(config->ding_message, value, sizeof(config->ding_message) - 1);
        config->ding_message[sizeof(config->ding_message) - 1] = '\0';
    } else if (strcmp(key, "serial_listener_enabled") == 0) {
        config->serial_listener_enabled = atoi(value);
    } else if (strcmp(key, "intercom_device") == 0) {
        strncpy(config->intercom_device, value, sizeof(config->intercom_device) - 1);
        config->intercom_device[sizeof(config->intercom_device) - 1] = '\0';
    } else if (strcmp(key, "intercom_reopen_guard_ms") == 0) {
        config->intercom_reopen_guard_ms = atoi(value);
    } else if (strcmp(key, "mqtt_enabled") == 0) {
        config->mqtt_enabled = atoi(value);
    } else if (strcmp(key, "mqtt_host") == 0) {
        strncpy(config->mqtt_host, value, sizeof(config->mqtt_host) - 1);
        config->mqtt_host[sizeof(config->mqtt_host) - 1] = '\0';
    } else if (strcmp(key, "mqtt_user") == 0) {
        strncpy(config->mqtt_user, value, sizeof(config->mqtt_user) - 1);
        config->mqtt_user[sizeof(config->mqtt_user) - 1] = '\0';
    } else if (strcmp(key, "mqtt_pass") == 0) {
        strncpy(config->mqtt_pass, value, sizeof(config->mqtt_pass) - 1);
        config->mqtt_pass[sizeof(config->mqtt_pass) - 1] = '\0';
    } else if (strcmp(key, "mqtt_homeassistant_prefix") == 0) {
        strncpy(config->mqtt_homeassistant_prefix, value, sizeof(config->mqtt_homeassistant_prefix) - 1);
        config->mqtt_homeassistant_prefix[sizeof(config->mqtt_homeassistant_prefix) - 1] = '\0';
    } else if (strcmp(key, "mqtt_base_topic") == 0) {
        strncpy(config->mqtt_base_topic, value, sizeof(config->mqtt_base_topic) - 1);
        config->mqtt_base_topic[sizeof(config->mqtt_base_topic) - 1] = '\0';
    } else if (strcmp(key, "mqtt_device_id") == 0) {
        strncpy(config->mqtt_device_id, value, sizeof(config->mqtt_device_id) - 1);
        config->mqtt_device_id[sizeof(config->mqtt_device_id) - 1] = '\0';
    } else if (strcmp(key, "mqtt_device_name") == 0) {
        strncpy(config->mqtt_device_name, value, sizeof(config->mqtt_device_name) - 1);
        config->mqtt_device_name[sizeof(config->mqtt_device_name) - 1] = '\0';
    } else if (strcmp(key, "firmware_update_enabled") == 0) {
        config->firmware_update_enabled = atoi(value);
    } else if (strcmp(key, "firmware_update_repo") == 0) {
        strncpy(config->firmware_update_repo, value, sizeof(config->firmware_update_repo) - 1);
        config->firmware_update_repo[sizeof(config->firmware_update_repo) - 1] = '\0';
        if (strcmp(config->firmware_update_repo, "aymerici/wibox-media") == 0) {
            strcpy(config->firmware_update_repo, "segator/wibox-media");
        }
    } else if (strcmp(key, "prometheus_enabled") == 0) {
        config->prometheus_enabled = atoi(value);
    } else if (strcmp(key, "prometheus_port") == 0) {
        config->prometheus_port = atoi(value);
    } else if (strcmp(key, "hardware_watchdog_enabled") == 0) {
        config->hardware_watchdog_enabled = atoi(value);
    } else if (strcmp(key, "hardware_watchdog_device") == 0) {
        strncpy(config->hardware_watchdog_device, value,
                sizeof(config->hardware_watchdog_device) - 1);
        config->hardware_watchdog_device[
            sizeof(config->hardware_watchdog_device) - 1] = '\0';
    } else if (strcmp(key, "hardware_watchdog_timeout_seconds") == 0) {
        config->hardware_watchdog_timeout_seconds = atoi(value);
    } else if (strcmp(key, "hardware_watchdog_feed_interval_seconds") == 0) {
        config->hardware_watchdog_feed_interval_seconds = atoi(value);
    } else if (strcmp(key, "mqtt_pub_path") == 0) {
        return 0; /* legacy shell-client config, ignored */
    } else if (strcmp(key, "mqtt_sub_path") == 0) {
        return 0; /* legacy shell-client config, ignored */
    } else if (strcmp(key, "audio_buffer_size") == 0) {
        config->audio_buffer_size = atoi(value);
    } else if (strcmp(key, "audio_chip_gpio") == 0) {
        config->audio_chip_gpio = atoi(value);
    } else if (strcmp(key, "audio_input_gain_percent") == 0) {
        config->audio_input_gain_percent = atoi(value);
    } else if (strcmp(key, "audio_output_volume_percent") == 0) {
        config->audio_output_volume_percent = atoi(value);
    } else if (strcmp(key, "audio_line_mute_ms") == 0) {
        config->audio_line_mute_ms = atoi(value);
    } else if (strcmp(key, "pipe_retry_interval_ms") == 0) {
        return 0; /* legacy named-pipe config, ignored */
    } else if (strcmp(key, "pipe_retry_max_attempts") == 0) {
        return 0; /* legacy named-pipe config, ignored */
    } else {
        printf("Warning: ignoring unknown configuration key: %s\n", key);
        return 0;
    }

    return 0;
}

int config_load(const char* config_file, wibox_config_t* config) {
    FILE* fp;
    char line[512];
    int line_num = 0;
    int errors = 0;

    if (!config_file || !config) {
        printf("Invalid parameters to config_load\n");
        return -1;
    }

    // Initialize with defaults first
    config_init_defaults(config);

    // Try to open config file
    fp = fopen(config_file, "r");
    if (!fp) {
        printf("Warning: Could not open config file %s, using defaults\n", config_file);
        return 0; // Not an error, just use defaults
    }

    printf("Loading configuration from %s\n", config_file);

    // Read line by line
    while (fgets(line, sizeof(line), fp)) {
        line_num++;

        // Remove newline
        line[strcspn(line, "\r\n")] = '\0';

        if (parse_config_line(line, config) < 0) {
            printf("Error parsing line %d: %s\n", line_num, line);
            errors++;
        }
    }

    fclose(fp);

    if (errors > 0) {
        printf("Configuration loaded with %d errors\n", errors);
        return -1;
    }

    printf("Configuration loaded successfully\n");
    return 0;
}

void config_print(const wibox_config_t* config) {
    if (!config) return;

    printf("=== Current Configuration ===\n");
    printf("sip_outgoing_call_enabled = %d\n", config->sip_outgoing_call_enabled);
    printf("hangup_on_door_unlock = %d\n", config->hangup_on_door_unlock);
    printf("outgoing_call_target = %s\n", config->outgoing_call_target);
    printf("outgoing_call_timeout = %d\n", config->outgoing_call_timeout);
    printf("sip_port = %d\n", config->sip_port);
    printf("rtp_port = %d\n", config->rtp_port);
    printf("sip_incoming_calls_enabled = %d\n", config->sip_incoming_calls_enabled);
    printf("sip_allowed_peers = %s\n", config->sip_allowed_peers);
    printf("sip_incoming_requires_ring_ms = %d\n", config->sip_incoming_requires_ring_ms);
    printf("sip_incoming_block_after_hangup_ms = %d\n",
           config->sip_incoming_block_after_hangup_ms);
    printf("hangup_on_door_unlock_delay_ms = %d\n", config->hangup_on_door_unlock_delay_ms);
    printf("developer_simulated_ding_opens_panel = %d\n",
           config->developer_simulated_ding_opens_panel);
    printf("video_enabled = %d\n", config->video_enabled);
    printf("video_rtp_port = %d\n", config->video_rtp_port);
    printf("video_payload_type = %d\n", config->video_payload_type);
    printf("video_bitrate_kbps = %d\n", config->video_bitrate_kbps);
    printf("video_gop_n = %d\n", config->video_gop_n);
    printf("video_idr_interval = %d\n", config->video_idr_interval);
    printf("video_brc_mode = %d\n", config->video_brc_mode);
    printf("video_rtsp_periodic_idr_ms = %d\n", config->video_rtsp_periodic_idr_ms);
    printf("video_h264_profile_level_id = %s\n", config->video_h264_profile_level_id);
    printf("video_secondary_enabled = %d\n", config->video_secondary_enabled);
    printf("video_secondary_max_ms = %d\n", config->video_secondary_max_ms);
    printf("video_osd_status_enabled = %d\n", config->video_osd_status_enabled);
    printf("video_osd_connecting_ms = %d\n", config->video_osd_connecting_ms);
    printf("video_osd_text_idle = %s\n", config->video_osd_text_idle);
    printf("video_osd_text_connecting = %s\n", config->video_osd_text_connecting);
    printf("monitor_enabled = %d\n", config->monitor_enabled);
    printf("monitor_max_seconds = %d\n", config->monitor_max_seconds);
    printf("ring_snapshot_delay_ms = %d\n", config->ring_snapshot_delay_ms);
    printf("video_recording_enabled = %d\n", config->video_recording_enabled);
    printf("video_recording_path = %s\n", config->video_recording_path);
    printf("video_recording_max_seconds = %d\n", config->video_recording_max_seconds);
    printf("rtsp_enabled = %d\n", config->rtsp_enabled);
    printf("rtsp_port = %d\n", config->rtsp_port);
    printf("rtsp_auth_user = %s\n", config->rtsp_auth_user);
    printf("rtsp_auth_pass = %s\n", config->rtsp_auth_pass[0] ? "[set]" : "");
    printf("rtsp_intercom_line_enabled = %d\n", config->rtsp_intercom_line_enabled);
    printf("rtsp_intercom_line_max_seconds = %d\n", config->rtsp_intercom_line_max_seconds);
    printf("rtsp_backchannel_enabled = %d\n", config->rtsp_backchannel_enabled);
    printf("rtsp_backchannel_requires_line = %d\n", config->rtsp_backchannel_requires_line);
    printf("audio_silence_recovery_enabled = %d\n", config->audio_silence_recovery_enabled);
    printf("audio_silence_reboot_enabled = %d\n", config->audio_silence_reboot_enabled);
    printf("sip_listen_pipe = %s\n", config->sip_listen_pipe);
    printf("ding_message = %s\n", config->ding_message);
    printf("serial_listener_enabled = %d\n", config->serial_listener_enabled);
    printf("intercom_device = %s\n", config->intercom_device);
    printf("intercom_reopen_guard_ms = %d\n", config->intercom_reopen_guard_ms);
    printf("mqtt_enabled = %d\n", config->mqtt_enabled);
    printf("mqtt_host = %s\n", config->mqtt_host);
    printf("mqtt_user = %s\n", config->mqtt_user);
    printf("mqtt_homeassistant_prefix = %s\n", config->mqtt_homeassistant_prefix);
    printf("mqtt_base_topic = %s\n", config->mqtt_base_topic);
    printf("mqtt_device_id = %s\n", config->mqtt_device_id);
    printf("mqtt_device_name = %s\n", config->mqtt_device_name);
    printf("firmware_update_enabled = %d\n", config->firmware_update_enabled);
    printf("firmware_update_repo = %s\n", config->firmware_update_repo);
    printf("prometheus_enabled = %d\n", config->prometheus_enabled);
    printf("prometheus_port = %d\n", config->prometheus_port);
    printf("hardware_watchdog_enabled = %d\n", config->hardware_watchdog_enabled);
    printf("hardware_watchdog_device = %s\n", config->hardware_watchdog_device);
    printf("hardware_watchdog_timeout_seconds = %d\n",
           config->hardware_watchdog_timeout_seconds);
    printf("hardware_watchdog_feed_interval_seconds = %d\n",
           config->hardware_watchdog_feed_interval_seconds);
    printf("audio_buffer_size = %d\n", config->audio_buffer_size);
    printf("audio_chip_gpio = %d\n", config->audio_chip_gpio);
    printf("audio_input_gain_percent = %d\n", config->audio_input_gain_percent);
    printf("audio_output_volume_percent = %d\n", config->audio_output_volume_percent);
    printf("audio_line_mute_ms = %d\n", config->audio_line_mute_ms);
    printf("============================\n");
}

int config_validate_github_repo(const char* input, char* out, size_t out_size) {
    const char* start;
    const char* end;
    const char* slash = NULL;
    const char* p;
    size_t owner_len;
    size_t repo_len;

    if (!input || !out || out_size == 0) {
        return -1;
    }
    start = input;
    while (isspace((unsigned char)*start)) start++;
    end = start + strlen(start);
    while (end > start && isspace((unsigned char)end[-1])) end--;

    for (p = start; p < end; p++) {
        if (*p == '/') {
            if (slash) return -1;              /* extra slash */
            slash = p;
        } else if (!isalnum((unsigned char)*p) && *p != '-' &&
                   *p != '.' && *p != '_') {
            return -1;                         /* space, ':', '@', ... */
        }
    }
    if (!slash) {
        return -1;
    }
    owner_len = (size_t)(slash - start);
    repo_len = (size_t)(end - slash - 1);
    if (owner_len < 1 || owner_len > 39 || start[0] == '-' || slash[-1] == '-') {
        return -1;
    }
    for (p = start; p < slash; p++) {
        if (!isalnum((unsigned char)*p) && *p != '-') return -1;
    }
    if (repo_len < 1 || repo_len > 100) {
        return -1;
    }
    for (p = slash + 1; p + 1 < end; p++) {
        if (p[0] == '.' && p[1] == '.') return -1;
    }
    if (repo_len == 1 && slash[1] == '.') {
        return -1;
    }
    if ((size_t)(end - start) + 1 > out_size) {
        return -1;
    }
    memcpy(out, start, (size_t)(end - start));
    out[end - start] = '\0';
    return 0;
}

static int config_line_has_key(const char* line, const char* key) {
    size_t key_len = strlen(key);

    while (isspace((unsigned char)*line)) line++;
    if (strncmp(line, key, key_len) != 0) {
        return 0;
    }
    line += key_len;
    while (*line == ' ' || *line == '\t') line++;
    return *line == '=';
}

int config_set_value(const char* config_file, const char* key, const char* value) {
    char tmp_path[512];
    char line[512];
    FILE* in;
    FILE* out;
    int replaced = 0;
    int ok = 1;

    if (!config_file || !key || !key[0] || !value ||
        strpbrk(value, "\r\n") || strpbrk(key, "=\r\n")) {
        return -1;
    }
    if (snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", config_file) >= (int)sizeof(tmp_path)) {
        return -1;
    }
    out = fopen(tmp_path, "w");
    if (!out) {
        printf("%s: cannot write %s\n", THIS_FILE, tmp_path);
        return -1;
    }
    in = fopen(config_file, "r");
    while (in && fgets(line, sizeof(line), in)) {
        if (!replaced && config_line_has_key(line, key)) {
            ok &= fprintf(out, "%s=%s\n", key, value) > 0;
            replaced = 1;
            continue;
        }
        ok &= fputs(line, out) >= 0;
        if (!strchr(line, '\n') && feof(in)) {   /* last line had no newline */
            ok &= fputc('\n', out) != EOF;
        }
    }
    if (in) {
        fclose(in);
    }
    if (!replaced) {
        ok &= fprintf(out, "%s=%s\n", key, value) > 0;
    }
    ok &= fflush(out) == 0;
    ok &= fsync(fileno(out)) == 0;
    ok &= fclose(out) == 0;
    if (!ok || rename(tmp_path, config_file) != 0) {
        unlink(tmp_path);
        printf("%s: failed to save %s to %s\n", THIS_FILE, key, config_file);
        return -1;
    }
    return 0;
}

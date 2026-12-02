#include "config.h"
#include "mqtt.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

typedef struct {
    int open_count;
    int f1_count;
    int snapshot_count;
    int video_value;
    int rtsp_value;
    int video_bitrate;
    int call_timeout;
    int ring_snapshot_delay;
    int call_forward_value;
    int reboot_count;
    int simulate_ding_count;
    int simulate_handset_count;
    int sip_outgoing_enabled;
    int secondary_count;
    int secondary_last_ms;
    int secondary_enabled;
    int secondary_max_ms;
    int hangup_on_unlock;
    char outgoing_target[256];
    char allowed_peers[256];
    int incoming_enabled;
    int requires_ring_ms;
    int block_after_hangup_ms;
    int door_hangup_delay_ms;
    int sim_ding_opens_panel;
    int int_setting_count;
    int vds_write_count;
    int vds_last_write;
} harness_state_t;

static void on_secondary_enabled(int enabled, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->secondary_enabled = enabled;
    mqtt_publish_video_secondary_enabled(enabled);
    printf("CALLBACK secondary_enabled=%d\n", enabled);
}

static void on_secondary_max_ms(int max_ms, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->secondary_max_ms = max_ms;
    mqtt_publish_video_secondary_max_ms(max_ms);
    printf("CALLBACK secondary_max_ms=%d\n", max_ms);
}

static void on_hangup_on_unlock(int enabled, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->hangup_on_unlock = enabled;
    mqtt_publish_hangup_on_door_unlock(enabled);
    printf("CALLBACK hangup_on_door_unlock=%d\n", enabled);
}

static void on_allowed_peers(const char* peers, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    snprintf(state->allowed_peers, sizeof(state->allowed_peers), "%s", peers ? peers : "");
    mqtt_publish_sip_allowed_peers(state->allowed_peers);
    printf("CALLBACK sip_allowed_peers=%s\n", state->allowed_peers);
}

static void on_incoming_enabled(int enabled, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->incoming_enabled = enabled;
    mqtt_publish_sip_incoming_calls_enabled(enabled);
    printf("CALLBACK sip_incoming_calls_enabled=%d\n", enabled);
}

static void on_requires_ring(int value, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->requires_ring_ms = value;
    mqtt_publish_sip_incoming_requires_ring_ms(value);
    printf("CALLBACK sip_incoming_requires_ring_ms=%d\n", value);
}

static void on_block_after_hangup(int value, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->block_after_hangup_ms = value;
    mqtt_publish_sip_incoming_block_after_hangup_ms(value);
    printf("CALLBACK sip_incoming_block_after_hangup_ms=%d\n", value);
}

static void on_door_hangup_delay(int value, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->door_hangup_delay_ms = value;
    mqtt_publish_hangup_on_door_unlock_delay_ms(value);
    printf("CALLBACK hangup_on_door_unlock_delay_ms=%d\n", value);
}

static void on_sim_ding_opens_panel(int enabled, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->sim_ding_opens_panel = enabled;
    mqtt_publish_developer_simulated_ding_opens_panel(enabled);
    printf("CALLBACK developer_simulated_ding_opens_panel=%d\n", enabled);
}

static void on_int_setting(const char* key, int value, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->int_setting_count++;
    mqtt_publish_int_setting(key, value);
    printf("CALLBACK int_setting %s=%d\n", key, value);
}

static void on_text_setting(const char* key, const char* value, void* user_data) {
    (void)user_data;
    mqtt_publish_text_setting(key, value);
    printf("CALLBACK text_setting %s=%s\n", key, value);
}

static int on_firmware_update_repo(const char* repo, void* user_data) {
    (void)user_data;
    printf("CALLBACK firmware_update_repo=%s\n", repo);
    /* Simulates a failed save for this one value. */
    return strcmp(repo, "unsaved/repo") == 0 ? -1 : 0;
}

static void on_vds_address(int address, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->vds_write_count++;
    state->vds_last_write = address;
    printf("CALLBACK vds_address=%d\n", address);
}

static int settings_ok(const harness_state_t* state) {
    return state->hangup_on_unlock == 0 &&
           strcmp(state->allowed_peers, "198.51.100.13") == 0 &&
           state->incoming_enabled == 0 &&
           state->requires_ring_ms == 90000 &&
           state->block_after_hangup_ms == 10000 &&
           state->door_hangup_delay_ms == 5000 &&
           state->sim_ding_opens_panel == 1;
}

static void on_request_secondary_camera(int duration_ms, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->secondary_count++;
    state->secondary_last_ms = duration_ms;
    /* Mirror the daemon: publish the resulting state. */
    mqtt_publish_secondary_camera(1, "active");
    printf("CALLBACK secondary_camera=%d duration_ms=%d\n",
           state->secondary_count, duration_ms);
}

static void on_open_door(void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->open_count++;
    printf("CALLBACK open_door=%d\n", state->open_count);
}

static void on_trigger_f1(void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->f1_count++;
    printf("CALLBACK trigger_f1=%d\n", state->f1_count);
}

static void on_take_snapshot(void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->snapshot_count++;
    printf("CALLBACK take_snapshot=%d\n", state->snapshot_count);
}

static void on_video_enabled(int enabled, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->video_value = enabled;
    printf("CALLBACK video_enabled=%d\n", enabled);
}

static void on_rtsp_enabled(int enabled, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->rtsp_value = enabled;
    mqtt_publish_rtsp_enabled(enabled);
    printf("CALLBACK rtsp_enabled=%d\n", enabled);
}

static void on_video_bitrate(int bitrate_kbps, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->video_bitrate = bitrate_kbps;
    printf("CALLBACK video_bitrate=%d\n", bitrate_kbps);
}

static void on_call_timeout(int timeout_seconds, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->call_timeout = timeout_seconds;
    printf("CALLBACK call_timeout=%d\n", timeout_seconds);
}

static void on_ring_snapshot_delay(int delay_ms, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->ring_snapshot_delay = delay_ms;
    printf("CALLBACK ring_snapshot_delay=%d\n", delay_ms);
}

static void on_call_forward_enabled(int enabled, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->call_forward_value = enabled;
    printf("CALLBACK call_forward_enabled=%d\n", enabled);
}

static void on_reboot(void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->reboot_count++;
    printf("CALLBACK reboot=%d\n", state->reboot_count);
}

static void on_simulate_ding(void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->simulate_ding_count++;
    printf("CALLBACK simulate_ding=%d\n", state->simulate_ding_count);
}

static void on_simulate_handset(void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->simulate_handset_count++;
    printf("CALLBACK simulate_handset=%d\n", state->simulate_handset_count);
}

static void on_sip_outgoing_enabled(int enabled, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    state->sip_outgoing_enabled = enabled;
    mqtt_publish_sip_outgoing_call_enabled(enabled);
    printf("CALLBACK sip_outgoing_enabled=%d\n", enabled);
}

static void on_outgoing_target(const char* target, void* user_data) {
    harness_state_t* state = (harness_state_t*)user_data;
    snprintf(state->outgoing_target, sizeof(state->outgoing_target), "%s",
             target ? target : "");
    mqtt_publish_outgoing_call_target(state->outgoing_target);
    printf("CALLBACK outgoing_target=%s\n", state->outgoing_target);
}

int main(void) {
    wibox_config_t config;
    mqtt_callbacks_t callbacks;
    harness_state_t state;
    call_session_event_t call_event;
    int i;

    memset(&callbacks, 0, sizeof(callbacks));
    memset(&state, 0, sizeof(state));
    state.video_value = -1;
    state.rtsp_value = -1;
    state.video_bitrate = -1;
    state.call_timeout = -1;
    state.ring_snapshot_delay = -1;
    state.call_forward_value = -1;
    state.sip_outgoing_enabled = -1;
    state.hangup_on_unlock = -1;
    state.incoming_enabled = -1;
    state.requires_ring_ms = -1;
    state.block_after_hangup_ms = -1;
    state.door_hangup_delay_ms = -1;
    state.sim_ding_opens_panel = -1;
    state.secondary_last_ms = -1;
    state.secondary_enabled = -1;
    state.secondary_max_ms = -1;

    config_init_defaults(&config);
    if (config.audio_input_gain_percent != 35 ||
        config.audio_output_volume_percent != 50 ||
        config.audio_line_mute_ms != 900) {
        fprintf(stderr, "unexpected audio defaults: input=%d output=%d mute=%d\n",
                config.audio_input_gain_percent,
                config.audio_output_volume_percent,
                config.audio_line_mute_ms);
        return 4;
    }
    config.mqtt_enabled = 1;
    strcpy(config.mqtt_host, "127.0.0.1:18883");
    strcpy(config.mqtt_user, "wibox");
    strcpy(config.mqtt_pass, "test");
    strcpy(config.mqtt_base_topic, "wibox/test");
    strcpy(config.mqtt_device_id, "test");
    strcpy(config.mqtt_device_name, "WiBox Test");
    strcpy(config.mqtt_homeassistant_prefix, "homeassistant");
    config.firmware_update_enabled = 0;
    config.video_secondary_enabled = 1;

    callbacks.open_door = on_open_door;
    callbacks.trigger_f1 = on_trigger_f1;
    callbacks.take_snapshot = on_take_snapshot;
    callbacks.reboot_device = on_reboot;
    callbacks.simulate_ding = on_simulate_ding;
    callbacks.simulate_handset_answered = on_simulate_handset;
    callbacks.set_video_enabled = on_video_enabled;
    callbacks.set_rtsp_enabled = on_rtsp_enabled;
    callbacks.set_video_bitrate = on_video_bitrate;
    callbacks.set_sip_outgoing_call_enabled = on_sip_outgoing_enabled;
    callbacks.set_outgoing_call_target = on_outgoing_target;
    callbacks.set_outgoing_call_timeout = on_call_timeout;
    callbacks.set_ring_snapshot_delay = on_ring_snapshot_delay;
    callbacks.set_call_forward_enabled = on_call_forward_enabled;
    callbacks.set_hangup_on_door_unlock = on_hangup_on_unlock;
    callbacks.set_sip_allowed_peers = on_allowed_peers;
    callbacks.set_sip_incoming_calls_enabled = on_incoming_enabled;
    callbacks.set_sip_incoming_requires_ring_ms = on_requires_ring;
    callbacks.set_sip_incoming_block_after_hangup_ms = on_block_after_hangup;
    callbacks.set_hangup_on_door_unlock_delay_ms = on_door_hangup_delay;
    callbacks.set_developer_simulated_ding_opens_panel = on_sim_ding_opens_panel;
    callbacks.request_secondary_camera = on_request_secondary_camera;
    callbacks.set_video_secondary_enabled = on_secondary_enabled;
    callbacks.set_video_secondary_max_ms = on_secondary_max_ms;
    callbacks.set_int_setting = on_int_setting;
    callbacks.set_text_setting = on_text_setting;
    callbacks.set_firmware_update_repo = on_firmware_update_repo;
    callbacks.set_vds_address = on_vds_address;

    if (mqtt_init(&config, "127.0.0.1", &callbacks, &state) != 0) {
        return 2;
    }
    if (mqtt_start() != 0) {
        return 3;
    }

    for (i = 0; i < 80 && (state.open_count == 0 || state.f1_count == 0 ||
                           state.snapshot_count == 0 ||
                           state.video_value != 0 ||
                           state.rtsp_value != 1 ||
                           state.video_bitrate != 2048 ||
                           state.call_timeout != 45 ||
                           state.ring_snapshot_delay != 1500 ||
                           state.call_forward_value != 0 ||
                           state.reboot_count != 1 ||
                           state.simulate_ding_count != 1 ||
                           state.simulate_handset_count != 1 ||
                           state.sip_outgoing_enabled != 0 ||
                           !settings_ok(&state) ||
                           state.int_setting_count < 2 ||
                           state.vds_write_count < 1 ||
                           state.secondary_count != 2 ||
                           state.secondary_enabled != 0 ||
                           state.secondary_max_ms != 7000 ||
                           state.hangup_on_unlock != 0 ||
                           strcmp(state.outgoing_target, "sip:3000@example.test") != 0); i++) {
        usleep(100000);
    }

    mqtt_publish_ringing(1);
    mqtt_publish_call_active(1);
    mqtt_publish_sip_call_active(1);
    mqtt_publish_video_active(1);
    mqtt_publish_snapshot_available(1);
    mqtt_publish_media_state("ringing");
    mqtt_publish_door_unlocked_pulse();
    mqtt_publish_call_id("1a2b3c4d-00000001");

    /* The broker deliberately drops the first connection after seeing the
     * active call ID. A command delivered on the second connection proves
     * that reconnect completed before the active state is cleared. */
    for (i = 0; i < 100 && state.video_bitrate != 3072; i++) {
        usleep(100000);
    }

    memset(&call_event, 0, sizeof(call_event));
    strcpy(call_event.call_id, "1a2b3c4d-00000001");
    strcpy(call_event.event_type, "established");
    strcpy(call_event.source, "physical_panel");
    strcpy(call_event.route, "sip");
    strcpy(call_event.media_state, "established");
    strcpy(call_event.reason, "mqtt-e2e");
    call_event.sequence = 3;
    call_event.started_at = 1000;
    call_event.timestamp = 1002;
    mqtt_publish_call_event(&call_event);
    mqtt_publish_call_event(NULL);
    {
        static const unsigned char uart_frame[] = {0xfb, 0x10, 0x01, 0x1c};
        static const unsigned char jpeg[] = {0xff, 0xd8, 1, 2, 3, 4, 0xff, 0xd9};
        FILE* snapshot = fopen("/tmp/wibox-mqtt-test.jpg", "wb");
        if (!snapshot || fwrite(jpeg, 1, sizeof(jpeg), snapshot) != sizeof(jpeg)) {
            if (snapshot) fclose(snapshot);
            return 5;
        }
        fclose(snapshot);
        mqtt_publish_uart_event("alarm_report", "ALARM_REPORT", uart_frame,
                                sizeof(uart_frame), 1, 1);
        mqtt_publish_uart_event_ex("start_call", "START_CALL", "tx", uart_frame,
                                   sizeof(uart_frame), 1, 1);
        mqtt_publish_uart_event(NULL, NULL, NULL, 0, -1, 0);
        if (mqtt_publish_snapshot_file("/tmp/wibox-mqtt-test.jpg") != 0 ||
            mqtt_publish_snapshot_file("/tmp/does-not-exist.jpg") == 0) {
            unlink("/tmp/wibox-mqtt-test.jpg");
            return 6;
        }
        unlink("/tmp/wibox-mqtt-test.jpg");
    }
    mqtt_publish_secondary_camera(0, "refused:line_not_open");
    mqtt_publish_call_id(NULL);
    mqtt_publish_ringing(0);
    mqtt_publish_call_active(0);
    mqtt_publish_sip_call_active(0);
    mqtt_publish_video_active(0);
    mqtt_publish_media_state("idle");
    mqtt_stop();
    printf("SETTINGS hangup_on_unlock=%d peers=%s incoming=%d requires_ring=%d block=%d delay=%d sim_opens=%d\n",
           state.hangup_on_unlock, state.allowed_peers, state.incoming_enabled,
           state.requires_ring_ms, state.block_after_hangup_ms,
           state.door_hangup_delay_ms, state.sim_ding_opens_panel);
    printf("RESULT secondary=%d secondary_last_ms=%d secondary_enabled=%d "
           "secondary_max_ms=%d hangup_on_unlock=%d\n",
           state.secondary_count, state.secondary_last_ms,
           state.secondary_enabled, state.secondary_max_ms, state.hangup_on_unlock);
    printf("RESULT open=%d f1=%d snapshot=%d video=%d rtsp=%d bitrate=%d timeout=%d ring_snapshot_delay=%d call_forward=%d reboot=%d ding=%d handset=%d sip_outgoing=%d target=%s\n",
           state.open_count, state.f1_count, state.snapshot_count,
           state.video_value, state.rtsp_value, state.video_bitrate, state.call_timeout,
           state.ring_snapshot_delay, state.call_forward_value, state.reboot_count,
           state.simulate_ding_count, state.simulate_handset_count,
           state.sip_outgoing_enabled, state.outgoing_target);
    return (state.open_count == 1 && state.f1_count == 1 && state.snapshot_count == 1 &&
            state.video_value == 0 && state.rtsp_value == 1 && state.video_bitrate == 3072 &&
            state.call_timeout == 45 && state.ring_snapshot_delay == 1500 &&
            state.call_forward_value == 0 && state.reboot_count == 1 &&
            state.simulate_ding_count == 1 && state.simulate_handset_count == 1 &&
            state.sip_outgoing_enabled == 0 && settings_ok(&state) &&
            state.sip_outgoing_enabled == 0 &&
            state.secondary_count == 2 && state.secondary_last_ms == 2500 &&
            state.secondary_enabled == 0 && state.secondary_max_ms == 7000 &&
            state.hangup_on_unlock == 0 &&
            strcmp(state.outgoing_target, "sip:3000@example.test") == 0) ? 0 : 1;
}

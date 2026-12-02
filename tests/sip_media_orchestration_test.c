#include "fakes/fake_pjsip.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/reboot.h>

static int test_system(const char *command);
static int test_reboot(int command);
static void test_sync(void);

#define WIFI_AP_REQUEST_PATH "/tmp/wibox-orchestration-ap-request"
#define MONITOR_LINE_MARKER_PATH "/tmp/wibox-orchestration-monitor-line"
#define system test_system
#define reboot test_reboot
#define sync test_sync
#define main sip_media_daemon_main
#include "../src/sip_media/sip_media.c"
#undef main
#undef sync
#undef reboot
#undef system

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "CHECK failed at %s:%d: %s\n", \
                __FILE__, __LINE__, #condition); \
        exit(1); \
    } \
} while (0)

static pj_pool_t media_pool;
static sip_call_state_t fake_sip_state;
static sip_call_session_t fake_sip_session;
static pj_status_t fake_make_call_status;
static pj_status_t fake_set_target_status;
static pj_status_t fake_invite_status;
static int fake_make_call_count;
static int fake_terminate_count;
static int fake_invite_count;
static int fake_ack_count;
static int fake_bye_count;
static int fake_cancel_count;
static int fake_response_handled_count;
static char mqtt_last_allowed_peers[256];
static pj_bool_t fake_in_dialog;
static int fake_incoming_enabled = -1;
static int audio_frames_played;
static int intercom_counts[INTERCOM_CMD_F1_OFF + 1];
static int intercom_log[64];
static int intercom_log_len;
static pthread_mutex_t intercom_record_mutex = PTHREAD_MUTEX_INITIALIZER;
static int mqtt_secondary_state;
static int mqtt_vds_armed_state = -1;
static char mqtt_last_int_setting_key[64];
static int mqtt_last_int_setting_value = -1;
static int mqtt_health_state = -1;
static char mqtt_text_setting_last[192];
static char mqtt_health_detail[96];
static int rtsp_backchannel_enabled_state = -1;
static rtsp_stream_backchannel_gate_t rtsp_backchannel_gate_fn;
static unsigned char vds_frames[16][2];
static int vds_frame_count;
static char mqtt_secondary_reason[64];
static int prometheus_secondary_switch_count;
static int mqtt_secondary_enabled_state = -1;
static int mqtt_secondary_max_ms_state = -1;
static int prometheus_secondary_refused_count;
static int mqtt_main_state = -1;
static char mqtt_main_reason[64];
static int prometheus_main_request_count;
static int prometheus_main_refused_count;
static int intercom_fail_command;
static int mqtt_ring_state;
static int mqtt_call_state;
static int mqtt_sip_state;
static int mqtt_video_state;
static int mqtt_snapshot_available;
static int mqtt_unlock_count;
static int mqtt_uart_count;
static int mqtt_call_event_count;
static int mqtt_media_state_count;
static char mqtt_last_media_state[32];
static int prometheus_ring_count;
static int prometheus_unlock_count;
static int prometheus_call_count;
static int prometheus_uart_unknown_count;
static int prometheus_uart_frame_count;
static int audio_start_count;
static int audio_stop_count;
static int rtsp_audio_clients;
static int rtsp_video_clients;
static int rtsp_start_count;
static int rtsp_stop_count;
static int reboot_count;
static int sync_count;
static int system_count;
static int system_result;           /* wait status returned by system() */
static char system_last_command[256];

static void reset_records(void) {
    if (call_session_ready) {
        call_session_destroy(&current_call_session);
        call_session_ready = 0;
    }
    memset(&app_config, 0, sizeof(app_config));
    app_config.sip_outgoing_call_enabled = 0;
    snprintf(app_config.outgoing_call_target,
             sizeof(app_config.outgoing_call_target),
             "sip:portal@example.test");
    app_config.outgoing_call_timeout = 10;
    app_config.sip_port = 5060;
    app_config.rtp_port = 8000;
    app_config.video_enabled = 0;
    app_config.video_rtp_port = 8002;
    app_config.video_payload_type = 96;
    app_config.video_bitrate_kbps = 2048;
    app_config.video_gop_n = 30;
    app_config.video_idr_interval = 2;
    app_config.video_brc_mode = 1;
    app_config.video_rtsp_periodic_idr_ms = 1000;
    app_config.ring_snapshot_delay_ms = 0;
    app_config.rtsp_port = 8554;
    app_config.audio_buffer_size = 160;
    app_config.audio_chip_gpio = 18;
    app_config.audio_input_gain_percent = 35;
    app_config.audio_output_volume_percent = 50;
    app_config.audio_line_mute_ms = 0;
    snprintf(app_config.ding_message, sizeof(app_config.ding_message), "DING");
    snprintf(app_config.sip_listen_pipe, sizeof(app_config.sip_listen_pipe),
             "/tmp/wibox-orchestration-test.pipe");
    snprintf(local_ip_addr, sizeof(local_ip_addr), "192.0.2.10");
    /* Tests that are not about the SIP ACL accept every peer. */
    snprintf(app_config.sip_allowed_peers, sizeof(app_config.sip_allowed_peers), "any");
    app_config.sip_incoming_calls_enabled = 1;
    pthread_mutex_lock(&ring_state_mutex);
    ring_in_progress = 0;
    last_ring_ms = 0;
    last_local_hangup_ms = 0;
    door_hangup_generation++;
    pthread_mutex_unlock(&ring_state_mutex);

    if (!call_active_mutex) {
        CHECK(pj_mutex_create_simple(&media_pool, "test-call", &call_active_mutex) == PJ_SUCCESS);
    }
    pool = &media_pool;
    set_call_active_status(PJ_FALSE);
    set_audio_engine_running(0);
    clear_audio_sip_target();
    audio_input_thread = NULL;
    audio_output_thread = NULL;
    audio_input_mute_until_ms = 0;
    video_bridge_pid = -1;
    video_bridge_control_fd = -1;
    video_bridge_has_sip_rtp = 0;
    snapshot_active = 0;
    simulated_ding_panel_context_active = 0;
    intercom_last_close_ms = 0;
    snprintf(intercom_last_close_reason, sizeof(intercom_last_close_reason), "none");
    reboot_requested = 0;
    ringing_timeout_generation++;  /* never reuse: stale timeout threads stay stale */
    quit_flag = PJ_FALSE;
    last_dtmf_event = 255;
    last_dtmf_timestamp = 0;
    last_dtmf_time = 0;
    current_dtmf_payload_type = RTP_PAYLOAD_DTMF;
    CHECK(call_session_init(&current_call_session, 0x12345678U) == 0);
    call_session_ready = 1;

    memset(&fake_sip_session, 0, sizeof(fake_sip_session));
    fake_sip_session.state = SIP_CALL_STATE_IDLE;
    fake_sip_session.direction = SIP_CALL_DIRECTION_NONE;
    fake_sip_session.remote_dtmf_payload_type = RTP_PAYLOAD_DTMF;
    fake_sip_session.remote_video_payload_type = 96;
    fake_sip_state = SIP_CALL_STATE_IDLE;
    fake_make_call_status = PJ_SUCCESS;
    fake_set_target_status = PJ_SUCCESS;
    fake_invite_status = PJ_SUCCESS;
    fake_make_call_count = 0;
    fake_terminate_count = 0;
    fake_invite_count = 0;
    fake_ack_count = 0;
    fake_bye_count = 0;
    fake_cancel_count = 0;
    fake_response_handled_count = 0;
    fake_in_dialog = PJ_TRUE;
    fake_incoming_enabled = -1;
    audio_frames_played = 0;
    last_video_keyframe_request_ms = 0;
    sip_acl_denied_count = 0;
    sip_acl_auto_warned = 0;
    pthread_mutex_lock(&intercom_record_mutex);
    memset(intercom_counts, 0, sizeof(intercom_counts));
    intercom_log_len = 0;
    mqtt_secondary_state = -1;
    mqtt_secondary_reason[0] = '\0';
    prometheus_secondary_switch_count = 0;
    prometheus_secondary_refused_count = 0;
    mqtt_main_state = -1;
    mqtt_main_reason[0] = '\0';
    prometheus_main_request_count = 0;
    prometheus_main_refused_count = 0;
    pthread_mutex_unlock(&intercom_record_mutex);
    pthread_mutex_lock(&monitor_mutex);
    monitor_active = 0;
    monitor_generation++; /* invalidate timers from earlier tests */
    pthread_mutex_unlock(&monitor_mutex);
    pthread_mutex_lock(&secondary_camera_mutex);
    secondary_camera_active = 0;
    secondary_camera_generation++; /* invalidate reverts from earlier tests */
    pthread_mutex_unlock(&secondary_camera_mutex);
    intercom_fail_command = -1;
    mqtt_ring_state = -1;
    mqtt_call_state = -1;
    mqtt_sip_state = -1;
    mqtt_video_state = -1;
    mqtt_snapshot_available = -1;
    mqtt_unlock_count = 0;
    mqtt_uart_count = 0;
    mqtt_call_event_count = 0;
    mqtt_media_state_count = 0;
    mqtt_last_media_state[0] = '\0';
    prometheus_ring_count = 0;
    prometheus_unlock_count = 0;
    prometheus_call_count = 0;
    prometheus_uart_unknown_count = 0;
    prometheus_uart_frame_count = 0;
    audio_start_count = 0;
    audio_stop_count = 0;
    rtsp_audio_clients = 0;
    rtsp_video_clients = 0;
    rtsp_start_count = 0;
    rtsp_stop_count = 0;
    reboot_count = 0;
    sync_count = 0;
    system_count = 0;
    system_result = 0;
    system_last_command[0] = '\0';
    fake_pjsip_reset();
}

static void set_message_body(pjsip_msg *message, pjsip_msg_body *body,
                             const char *text) {
    memset(message, 0, sizeof(*message));
    memset(body, 0, sizeof(*body));
    if (text) {
        body->data = (void *)text;
        body->len = (unsigned int)strlen(text);
        message->body = body;
    }
}

static void test_dtmf_paths(void) {
    pjsip_msg message;
    pjsip_msg_body body;
    pjsip_rx_data request;
    unsigned char packet[32];
    int event;

    reset_records();
    app_config.hangup_on_door_unlock = 1;
    fake_sip_state = SIP_CALL_STATE_ESTABLISHED;
    for (event = DTMF_EVENT_0; event <= DTMF_EVENT_STAR; event++) {
        handle_dtmf_event((unsigned char)event, 3, 10);
    }
    handle_dtmf_event(99, 0, 0);
    CHECK(mqtt_unlock_count == 0);
    handle_dtmf_event(DTMF_EVENT_HASH, 2, 20);
    CHECK(intercom_counts[INTERCOM_CMD_UNLOCK_DOOR] == 1);
    CHECK(mqtt_unlock_count == 1 && prometheus_unlock_count == 1);
    CHECK(fake_terminate_count == 0);
    CHECK(fake_sip_state == SIP_CALL_STATE_ESTABLISHED);

    memset(&request, 0, sizeof(request));
    request.msg_info.msg = &message;
    set_message_body(&message, &body, NULL);
    CHECK(handle_sip_info_dtmf(&request));
    set_message_body(&message, &body, "Signal=5\r\nDuration=100");
    CHECK(handle_sip_info_dtmf(&request));
    set_message_body(&message, &body, "digit=#");
    CHECK(handle_sip_info_dtmf(&request));
    CHECK(mqtt_unlock_count == 2);
    set_message_body(&message, &body, "no tone here");
    CHECK(handle_sip_info_dtmf(&request));
    CHECK(fake_stateless_response_count == 4);

    memset(packet, 0, sizeof(packet));
    CHECK(!parse_rtp_dtmf_event(packet, 15));
    packet[0] = 0x80;
    packet[1] = 8;
    CHECK(!parse_rtp_dtmf_event(packet, 16));
    packet[1] = RTP_PAYLOAD_DTMF;
    packet[4] = 0x12;
    packet[7] = 0x34;
    packet[12] = DTMF_EVENT_HASH;
    packet[13] = 0x85;
    packet[14] = 0;
    packet[15] = 40;
    CHECK(parse_rtp_dtmf_event(packet, 16));
    CHECK(mqtt_unlock_count == 3);
    CHECK(parse_rtp_dtmf_event(packet, 16));
    CHECK(mqtt_unlock_count == 3);
    packet[0] = 0x90;
    CHECK(parse_rtp_dtmf_event(packet, 16));
    packet[0] = 0x8f;
    CHECK(parse_rtp_dtmf_event(packet, 16));
}

static void test_intercom_and_call_transitions(void) {
    reset_records();
    CHECK(ensure_intercom_call_open("test") == 1);
    CHECK(get_call_active_status());
    CHECK(ensure_intercom_call_open("duplicate") == 0);
    CHECK(intercom_counts[INTERCOM_CMD_START_CALL] == 1);
    CHECK(close_intercom_call("test-close") == 0);
    CHECK(!get_call_active_status());
    CHECK(intercom_counts[INTERCOM_CMD_STOP_CALL] == 1);

    intercom_fail_command = INTERCOM_CMD_START_CALL;
    CHECK(ensure_intercom_call_open("failure") == -1);
    CHECK(!get_call_active_status());
    intercom_fail_command = INTERCOM_CMD_STOP_CALL;
    set_call_active_status(PJ_TRUE);
    CHECK(close_intercom_call("stop-failure") == -1);
    CHECK(!get_call_active_status());

    intercom_fail_command = -1;
    on_call_state_change(SIP_CALL_STATE_RINGING, SIP_CALL_STATE_ESTABLISHED, NULL);
    CHECK(get_call_active_status());
    CHECK(intercom_counts[INTERCOM_CMD_START_CALL] == 3);
    CHECK(mqtt_sip_state == 1);
    CHECK(strcmp(mqtt_last_media_state, "established") == 0);
    CHECK(prometheus_call_count == 1);
    on_call_state_change(SIP_CALL_STATE_ESTABLISHED, SIP_CALL_STATE_IDLE, NULL);
    CHECK(!get_call_active_status());
    CHECK(mqtt_sip_state == 0);
    CHECK(strcmp(mqtt_last_media_state, "idle") == 0);

    simulated_ding_panel_context_active = 1;
    set_call_active_status(PJ_TRUE);
    on_call_state_change(SIP_CALL_STATE_CALLING, SIP_CALL_STATE_IDLE, NULL);
    CHECK(!simulated_ding_panel_context_active);
    CHECK(!get_call_active_status());
    on_call_state_change(SIP_CALL_STATE_RINGING, SIP_CALL_STATE_FAILED, NULL);
    CHECK(mqtt_sip_state == 0);
}

static void test_audio_ownership(void) {
    reset_records();
    fake_sip_session.state = SIP_CALL_STATE_ESTABLISHED;
    fake_sip_session.remote_dtmf_payload_type = 110;
    app_config.hangup_on_door_unlock = 1;
    fake_sip_state = SIP_CALL_STATE_ESTABLISHED;
    on_audio_ready("198.51.100.9", 9000, 0, NULL);
    CHECK(get_audio_sip_rtp_active());
    CHECK(get_audio_engine_running());
    CHECK(audio_start_count == 1);
    CHECK(current_dtmf_payload_type == 110);
    on_audio_ready("198.51.100.10", 9002, 0, NULL);
    CHECK(audio_start_count == 1);
    stop_audio_session();
    CHECK(!get_audio_sip_rtp_active());
    CHECK(!get_audio_engine_running());
    CHECK(audio_stop_count == 1);

    start_audio_session(NULL, 9000);
    start_audio_session("bad-ip", 9000);
    start_audio_session("198.51.100.9", 0);
    CHECK(audio_start_count == 1);
}

static void test_uart_and_control_paths(void) {
    static const unsigned char unknown[4] = {0xfb, 0xff, 0, 0};
    static const unsigned char start_call[4] = {0xfb, 0x14, 0x01, 0x20};
    static const unsigned char hangup0[4] = {0xfb, 0x13, 0x00, 0x1e};
    static const unsigned char handset[4] = {0xfb, 0x23, 0x00, 0x2e};
    static const unsigned char push0[4] = {0xfb, 0x19, 0x00, 0x24};
    static const unsigned char push1[4] = {0xfb, 0x19, 0x01, 0x25};
    static const unsigned char sta_to_ap[4] = {0xfb, 0x21, 0x00, 0x2c};
    static const unsigned char long_press_1[4] = {0xfb, 0x24, 0x01, 0x30};
    static const unsigned char long_press_2[4] = {0xfb, 0x24, 0x02, 0x31};
    FILE *ap_marker;

    reset_records();
    handle_uart_frame(unknown);
    CHECK(prometheus_uart_unknown_count == 1 && mqtt_uart_count == 1);
    handle_uart_frame(start_call);
    CHECK(get_call_active_status());
    handle_uart_frame(push0);
    handle_uart_frame(push1);
    fake_sip_state = SIP_CALL_STATE_RINGING;
    handle_uart_frame(hangup0);
    CHECK(!get_call_active_status());
    CHECK(fake_terminate_count == 1);
    fake_sip_state = SIP_CALL_STATE_RINGING;
    handle_uart_frame(handset);
    CHECK(fake_terminate_count == 2);
    CHECK(prometheus_uart_frame_count >= 5);

    unlink(WIFI_AP_REQUEST_PATH);
    handle_uart_frame(sta_to_ap);
    ap_marker = fopen(WIFI_AP_REQUEST_PATH, "r");
    CHECK(ap_marker != NULL);
    fclose(ap_marker);
    CHECK(reboot_count == 1 && sync_count == 1);
    unlink(WIFI_AP_REQUEST_PATH);

    /* The observed GK7102S button emits a two-frame long-press sequence. A
     * stage-2 frame alone must never force provisioning. */
    handle_uart_frame(long_press_2);
    CHECK(access(WIFI_AP_REQUEST_PATH, F_OK) != 0);
    CHECK(reboot_count == 1);
    handle_uart_frame(long_press_1);
    handle_uart_frame(long_press_2);
    ap_marker = fopen(WIFI_AP_REQUEST_PATH, "r");
    CHECK(ap_marker != NULL);
    fclose(ap_marker);
    CHECK(reboot_count == 2 && sync_count == 2);
    unlink(WIFI_AP_REQUEST_PATH);

    handle_control_message("UART FB 19 01 25");
    handle_control_message("not-a-command");

    app_config.sip_outgoing_call_enabled = 0;
    app_config.developer_simulated_ding_opens_panel = 1;
    handle_control_message("DING");
    CHECK(simulated_ding_panel_context_active);
    CHECK(mqtt_ring_state == 1);
    mqtt_simulate_handset_answered_callback(NULL);
    CHECK(!simulated_ding_panel_context_active);
    CHECK(!get_call_active_status());
}

static void test_mqtt_callbacks_and_runtime_config(void) {
    video_encoder_tuning_t tuning;

    reset_records();
    mqtt_set_video_enabled_callback(1, NULL);
    CHECK(app_config.video_enabled == 1);
    mqtt_set_video_enabled_callback(0, NULL);
    CHECK(app_config.video_enabled == 0);
    mqtt_set_video_bitrate_callback(1, NULL);
    CHECK(app_config.video_bitrate_kbps >= 128);
    mqtt_set_video_bitrate_callback(20000, NULL);
    CHECK(app_config.video_bitrate_kbps <= 8192);
    mqtt_set_sip_outgoing_call_enabled_callback(1, NULL);
    CHECK(app_config.sip_outgoing_call_enabled == 1);
    mqtt_set_sip_outgoing_call_enabled_callback(0, NULL);
    CHECK(app_config.sip_outgoing_call_enabled == 0);

    mqtt_set_outgoing_call_target_callback("sip:portal@example.test", NULL);
    CHECK(strcmp(app_config.outgoing_call_target,
                 "sip:portal@example.test") == 0);
    fake_set_target_status = PJ_EBUSY;
    mqtt_set_outgoing_call_target_callback("sip:busy@example.test", NULL);
    CHECK(strstr(app_config.outgoing_call_target, "portal@example.test") != NULL);
    mqtt_set_outgoing_call_target_callback("invalid target", NULL);

    mqtt_set_outgoing_call_timeout_callback(1, NULL);
    CHECK(app_config.outgoing_call_timeout == 10);
    mqtt_set_ring_snapshot_delay_callback(-1, NULL);
    CHECK(app_config.ring_snapshot_delay_ms == 0);
    mqtt_set_call_forward_enabled_callback(1, NULL);
    mqtt_set_call_forward_enabled_callback(0, NULL);
    CHECK(intercom_counts[INTERCOM_CMD_ENABLE_PUSH_STATE] == 1);
    CHECK(intercom_counts[INTERCOM_CMD_DISABLE_PUSH_STATE] == 1);

    mqtt_set_rtsp_enabled_callback(1, NULL);
    mqtt_set_rtsp_enabled_callback(0, NULL);
    CHECK(rtsp_start_count == 1 && rtsp_stop_count == 1);
    populate_video_encoder_tuning(&tuning);
    CHECK(tuning.gop_n >= 1 && tuning.idr_interval >= 1);
    publish_snapshot_button_availability();
    CHECK(mqtt_snapshot_available == 0);

    app_config.hangup_on_door_unlock = 1;
    fake_sip_state = SIP_CALL_STATE_ESTABLISHED;
    mqtt_open_door_callback(NULL);
    CHECK(mqtt_unlock_count == 1);
    CHECK(fake_terminate_count == 1);
    CHECK(fake_sip_state == SIP_CALL_STATE_IDLE);
    app_config.hangup_on_door_unlock = 0;
    fake_sip_state = SIP_CALL_STATE_ESTABLISHED;
    mqtt_open_door_callback(NULL);
    CHECK(mqtt_unlock_count == 2);
    CHECK(fake_sip_state == SIP_CALL_STATE_ESTABLISHED);
    mqtt_reboot_device_callback(NULL);
    mqtt_reboot_device_callback(NULL);
    CHECK(reboot_count == 1 && sync_count == 1);
}

static int intercom_count(intercom_cmd_t command) {
    int count;

    pthread_mutex_lock(&intercom_record_mutex);
    count = intercom_counts[command];
    pthread_mutex_unlock(&intercom_record_mutex);
    return count;
}

static int intercom_log_matches(const int *expected, int expected_len) {
    int matches;

    pthread_mutex_lock(&intercom_record_mutex);
    matches = intercom_log_len == expected_len &&
              memcmp(intercom_log, expected, sizeof(int) * (size_t)expected_len) == 0;
    pthread_mutex_unlock(&intercom_record_mutex);
    return matches;
}

static int secondary_reason_is(const char *reason) {
    int matches;

    pthread_mutex_lock(&intercom_record_mutex);
    matches = strcmp(mqtt_secondary_reason, reason) == 0;
    pthread_mutex_unlock(&intercom_record_mutex);
    return matches;
}

static unsigned int current_secondary_generation(void) {
    unsigned int generation;

    pthread_mutex_lock(&secondary_camera_mutex);
    generation = secondary_camera_generation;
    pthread_mutex_unlock(&secondary_camera_mutex);
    return generation;
}

static void test_secondary_camera_guards(void) {
    static const unsigned char panel2_frame[4] = {0xfb, 0x14, 0x11, 0x30};
    unsigned int generation;

    /* Off by default: refused even with the line open, nothing on the wire. */
    reset_records();
    CHECK(ensure_intercom_call_open("test") == 1);
    CHECK(request_secondary_camera(0, "test") == 0);
    CHECK(intercom_count(INTERCOM_CMD_F1_ON) == 0);
    CHECK(mqtt_secondary_state == 0);
    CHECK(secondary_reason_is("refused:disabled"));
    CHECK(prometheus_secondary_refused_count == 1);
    CHECK(close_intercom_call("test") == 0);
    CHECK(intercom_count(INTERCOM_CMD_F1_OFF) == 0);

    /* Enabled but the panel line is not open: refuse, never open the line. */
    reset_records();
    app_config.video_secondary_enabled = 1;
    app_config.video_secondary_max_ms = 5000;
    CHECK(request_secondary_camera(0, "test") == 0);
    mqtt_request_secondary_camera_callback(3000, NULL);
    CHECK(intercom_count(INTERCOM_CMD_F1_ON) == 0);
    CHECK(intercom_count(INTERCOM_CMD_START_CALL) == 0);
    CHECK(!get_call_active_status());
    CHECK(secondary_reason_is("refused:line_not_open"));
    CHECK(prometheus_secondary_refused_count == 2);

    /* Line open: F1 ON only (the call is untouched), duplicates are refused. */
    CHECK(ensure_intercom_call_open("test") == 1);
    CHECK(request_secondary_camera(0, "test") == 1);
    CHECK(secondary_camera_is_active());
    CHECK(intercom_count(INTERCOM_CMD_F1_ON) == 1);
    CHECK(intercom_count(INTERCOM_CMD_START_CALL) == 1);
    CHECK(intercom_count(INTERCOM_CMD_STOP_CALL) == 0);
    CHECK(mqtt_secondary_state == 1 && secondary_reason_is("active"));
    CHECK(prometheus_secondary_switch_count == 1);
    CHECK(request_secondary_camera(0, "test") == 0);
    CHECK(intercom_count(INTERCOM_CMD_F1_ON) == 1);
    CHECK(mqtt_secondary_state == 1 && secondary_reason_is("refused:already_active"));

    /* The revert sends F1 OFF exactly once and never START/STOP. */
    generation = current_secondary_generation();
    CHECK(secondary_camera_revert(generation, "test") == 1);
    CHECK(!secondary_camera_is_active());
    CHECK(intercom_count(INTERCOM_CMD_F1_OFF) == 1);
    CHECK(intercom_count(INTERCOM_CMD_START_CALL) == 1);
    CHECK(intercom_count(INTERCOM_CMD_STOP_CALL) == 0);
    CHECK(mqtt_secondary_state == 0 && secondary_reason_is("reverted"));
    CHECK(secondary_camera_revert(generation, "stale") == 0);
    CHECK(intercom_count(INTERCOM_CMD_F1_OFF) == 1);
    CHECK(get_call_active_status());

    /* An incoming channel-2 frame is only logged: no line state change. */
    handle_uart_frame(panel2_frame);
    CHECK(get_call_active_status());
    CHECK(prometheus_uart_unknown_count == 0);
    CHECK(intercom_count(INTERCOM_CMD_F1_ON) == 1);

    /* UART write failure leaves the feature inactive. */
    intercom_fail_command = INTERCOM_CMD_F1_ON;
    CHECK(request_secondary_camera(0, "test") == -1);
    CHECK(!secondary_camera_is_active());
    CHECK(secondary_reason_is("refused:uart_error"));
    intercom_fail_command = -1;

    /* A panel hang-up frame while active: F1 OFF, pending revert cancelled. */
    CHECK(request_secondary_camera(2000, "test") == 1);
    generation = current_secondary_generation();
    {
        static const unsigned char hangup0[4] = {0xfb, 0x13, 0x00, 0x1e};
        handle_uart_frame(hangup0);
    }
    CHECK(!get_call_active_status());
    CHECK(!secondary_camera_is_active());
    CHECK(secondary_reason_is("line_closed"));
    CHECK(intercom_count(INTERCOM_CMD_F1_OFF) == 2);
    CHECK(secondary_camera_revert(generation, "after-hangup") == 0);
    CHECK(intercom_count(INTERCOM_CMD_F1_OFF) == 2);
    CHECK(intercom_count(INTERCOM_CMD_START_CALL) == 1);
}

static void test_secondary_camera_line_close_sends_f1_off(void) {
    const int expected_stop[] = {
        INTERCOM_CMD_START_CALL,
        INTERCOM_CMD_F1_ON,
        INTERCOM_CMD_STOP_CALL,
        INTERCOM_CMD_F1_OFF
    };

    /* Daemon-initiated STOP_CALL while active switches F1 off once. */
    reset_records();
    app_config.video_secondary_enabled = 1;
    app_config.video_secondary_max_ms = 5000;
    CHECK(ensure_intercom_call_open("test") == 1);
    CHECK(request_secondary_camera(0, "test") == 1);
    CHECK(close_intercom_call("test") == 0);
    CHECK(!secondary_camera_is_active());
    CHECK(secondary_reason_is("line_closed"));
    usleep(200000); /* the revert thread must not send a second F1 OFF */
    CHECK(intercom_log_matches(expected_stop,
                               (int)(sizeof(expected_stop) / sizeof(expected_stop[0]))));

    /* F1 OFF failure on revert keeps the switch active; line close retries. */
    reset_records();
    app_config.video_secondary_enabled = 1;
    CHECK(ensure_intercom_call_open("test") == 1);
    CHECK(request_secondary_camera(0, "test") == 1);
    intercom_fail_command = INTERCOM_CMD_F1_OFF;
    CHECK(secondary_camera_revert(current_secondary_generation(), "test") == -1);
    intercom_fail_command = -1;
    CHECK(secondary_camera_is_active());
    CHECK(mqtt_secondary_state == 1 && secondary_reason_is("revert_failed"));
    CHECK(close_intercom_call("test") == 0);
    CHECK(!secondary_camera_is_active());
    CHECK(intercom_count(INTERCOM_CMD_F1_OFF) == 2);
    CHECK(secondary_reason_is("line_closed"));

    /* Cancel when idle (e.g. shutdown with nothing active) sends nothing. */
    reset_records();
    app_config.video_secondary_enabled = 1;
    secondary_camera_cancel("shutdown");
    CHECK(intercom_count(INTERCOM_CMD_F1_OFF) == 0);

    /* Shutdown while active switches F1 off. */
    CHECK(ensure_intercom_call_open("test") == 1);
    CHECK(request_secondary_camera(0, "test") == 1);
    secondary_camera_cancel("shutdown");
    CHECK(!secondary_camera_is_active());
    CHECK(intercom_count(INTERCOM_CMD_F1_OFF) == 1);
    CHECK(close_intercom_call("test") == 0);
    CHECK(intercom_count(INTERCOM_CMD_F1_OFF) == 1);

    /* The F1 Function button pulse does not cut an active hall camera short;
     * the hall camera revert sends the final F1 OFF. */
    reset_records();
    app_config.video_secondary_enabled = 1;
    CHECK(ensure_intercom_call_open("test") == 1);
    CHECK(request_secondary_camera(0, "test") == 1);
    mqtt_trigger_f1_callback(NULL);
    CHECK(intercom_count(INTERCOM_CMD_F1_ON) == 2);
    CHECK(intercom_count(INTERCOM_CMD_F1_OFF) == 0);
    CHECK(secondary_camera_is_active());
    CHECK(secondary_camera_revert(current_secondary_generation(), "test") == 1);
    CHECK(intercom_count(INTERCOM_CMD_F1_OFF) == 1);
    /* Without the hall camera the button is a normal ON/OFF pulse. */
    mqtt_trigger_f1_callback(NULL);
    CHECK(intercom_count(INTERCOM_CMD_F1_ON) == 3);
    CHECK(intercom_count(INTERCOM_CMD_F1_OFF) == 2);
    CHECK(close_intercom_call("test") == 0);
}

static void test_secondary_camera_call_flow(void) {
    const int expected_flow[] = {
        INTERCOM_CMD_START_CALL,         /* SIP call established */
        INTERCOM_CMD_UNLOCK_DOOR,        /* door opened, call kept */
        INTERCOM_CMD_F1_ON,              /* hall camera */
        INTERCOM_CMD_STOP_CALL,          /* caller hangs up first */
        INTERCOM_CMD_F1_OFF              /* relay never left on */
    };
    unsigned int generation;
    int i;

    reset_records();
    app_config.video_secondary_enabled = 1;
    app_config.video_secondary_max_ms = 5000;
    app_config.hangup_on_door_unlock = 0;
    fake_sip_state = SIP_CALL_STATE_ESTABLISHED;
    on_call_state_change(SIP_CALL_STATE_RINGING, SIP_CALL_STATE_ESTABLISHED, NULL);
    mqtt_open_door_callback(NULL);
    CHECK(fake_sip_state == SIP_CALL_STATE_ESTABLISHED);
    CHECK(request_secondary_camera(0, "mqtt") == 1);
    generation = current_secondary_generation();

    /* Hang-up before the revert: STOP_CALL, F1 OFF, revert cancelled. */
    fake_sip_state = SIP_CALL_STATE_IDLE;
    on_call_state_change(SIP_CALL_STATE_ESTABLISHED, SIP_CALL_STATE_IDLE, NULL);
    CHECK(!secondary_camera_is_active());
    CHECK(secondary_camera_revert(generation, "late-timer") == 0);
    usleep(200000); /* let the revert thread observe the cancellation */
    CHECK(intercom_log_matches(expected_flow,
                               (int)(sizeof(expected_flow) / sizeof(expected_flow[0]))));

    /* Timer path: the scheduled revert sends F1 OFF after the duration. */
    reset_records();
    app_config.video_secondary_enabled = 1;
    app_config.video_secondary_max_ms = 1000;
    CHECK(ensure_intercom_call_open("test") == 1);
    CHECK(request_secondary_camera(9000, "test") == 1); /* clamped to 1000 ms */
    for (i = 0; i < 60 && secondary_camera_is_active(); i++) {
        usleep(50000);
    }
    CHECK(!secondary_camera_is_active());
    CHECK(intercom_count(INTERCOM_CMD_F1_ON) == 1);
    CHECK(intercom_count(INTERCOM_CMD_F1_OFF) == 1);
    CHECK(intercom_count(INTERCOM_CMD_START_CALL) == 1);
    CHECK(intercom_count(INTERCOM_CMD_STOP_CALL) == 0);
    CHECK(secondary_reason_is("reverted"));
    CHECK(get_call_active_status());
    CHECK(close_intercom_call("test") == 0);
    CHECK(intercom_count(INTERCOM_CMD_F1_OFF) == 1);
}

static void test_secondary_camera_mqtt_settings(void) {
    reset_records();

    /* The HA switch enables the feature at runtime (no file edit needed). */
    mqtt_set_video_secondary_enabled_callback(1, NULL);
    CHECK(app_config.video_secondary_enabled == 1);
    CHECK(mqtt_secondary_enabled_state == 1);
    mqtt_set_video_secondary_max_ms_callback(500, NULL);
    CHECK(app_config.video_secondary_max_ms == 1000);
    CHECK(mqtt_secondary_max_ms_state == 1000);
    mqtt_set_video_secondary_max_ms_callback(60000, NULL);
    CHECK(app_config.video_secondary_max_ms == 15000);
    mqtt_set_video_secondary_max_ms_callback(4000, NULL);
    CHECK(app_config.video_secondary_max_ms == 4000);

    /* Turning the switch off while shown switches F1 off right away. */
    CHECK(ensure_intercom_call_open("test") == 1);
    CHECK(request_secondary_camera(0, "test") == 1);
    mqtt_set_video_secondary_enabled_callback(0, NULL);
    CHECK(app_config.video_secondary_enabled == 0);
    CHECK(mqtt_secondary_enabled_state == 0);
    CHECK(!secondary_camera_is_active());
    CHECK(intercom_count(INTERCOM_CMD_F1_OFF) == 1);
    CHECK(intercom_count(INTERCOM_CMD_START_CALL) == 1);
    CHECK(secondary_reason_is("reverted"));
    CHECK(request_secondary_camera(0, "test") == 0);
    CHECK(secondary_reason_is("refused:disabled"));
    CHECK(intercom_count(INTERCOM_CMD_F1_ON) == 1);
    CHECK(close_intercom_call("test") == 0);
}

static void set_request_method(pjsip_rx_data *request, pjsip_msg *message,
                               int id, char *name) {
    memset(request, 0, sizeof(*request));
    memset(message, 0, sizeof(*message));
    request->msg_info.msg = message;
    message->line.req.method.id = id;
    message->line.req.method.name = pj_str(name);
}

static void test_sip_dispatch(void) {
    pjsip_rx_data request;
    pjsip_msg message;
    pjsip_msg_body body;

    reset_records();
    set_request_method(&request, &message, 0, "OPTIONS");
    CHECK(on_rx_request(&request));
    CHECK(fake_last_stateless_status == 200);
    set_request_method(&request, &message, FAKE_METHOD_INVITE, "INVITE");
    CHECK(on_rx_request(&request));
    CHECK(fake_invite_count == 1);
    fake_invite_status = -1;
    CHECK(on_rx_request(&request));
    CHECK(fake_last_stateless_status == 500);
    fake_invite_status = PJ_EBUSY;
    CHECK(on_rx_request(&request));
    set_request_method(&request, &message, FAKE_METHOD_BYE, "BYE");
    CHECK(on_rx_request(&request));
    set_request_method(&request, &message, FAKE_METHOD_ACK, "ACK");
    CHECK(on_rx_request(&request));
    set_request_method(&request, &message, FAKE_METHOD_CANCEL, "CANCEL");
    CHECK(on_rx_request(&request));
    set_request_method(&request, &message, 0, "INFO");
    set_message_body(&message, &body, "Signal=#");
    CHECK(on_rx_request(&request));
    set_request_method(&request, &message, 0, "MESSAGE");
    CHECK(on_rx_request(&request));
    CHECK(fake_last_stateless_status == 405);
    CHECK(on_rx_response(&request));
}

static void set_source(pjsip_rx_data *request, const char *ip) {
    CHECK(inet_pton(AF_INET, ip, &request->pkt_info.src_addr.ipv4.sin_addr) == 1);
}

static void test_sip_info_scoping_and_acl(void) {
    pjsip_rx_data request;
    pjsip_msg message;
    pjsip_msg_body body;

    reset_records();
    snprintf(app_config.outgoing_call_target, sizeof(app_config.outgoing_call_target),
             "sip:1000@192.0.2.31:5060");
    snprintf(app_config.sip_allowed_peers, sizeof(app_config.sip_allowed_peers), "auto");
    app_config.sip_outgoing_call_enabled = 1;

    /* Out-of-dialog INFO with '#' from the PBX itself: no call, no unlock. */
    set_request_method(&request, &message, 0, "INFO");
    set_source(&request, "192.0.2.31");
    memset(&body, 0, sizeof(body));
    body.data = (void *)"Signal=#\r\nDuration=160";
    body.len = (unsigned int)strlen((const char *)body.data);
    message.body = &body;
    fake_sip_state = SIP_CALL_STATE_IDLE;
    CHECK(on_rx_request(&request));
    CHECK(fake_last_stateless_status == 481);
    CHECK(intercom_counts[INTERCOM_CMD_UNLOCK_DOOR] == 0 && mqtt_unlock_count == 0);

    /* Call established but INFO is not part of the dialog. */
    fake_sip_state = SIP_CALL_STATE_ESTABLISHED;
    fake_in_dialog = PJ_FALSE;
    CHECK(on_rx_request(&request));
    CHECK(fake_last_stateless_status == 481);
    CHECK(mqtt_unlock_count == 0);

    /* Ringing (not established) in-dialog INFO is still ignored. */
    fake_in_dialog = PJ_TRUE;
    fake_sip_state = SIP_CALL_STATE_RINGING;
    CHECK(on_rx_request(&request));
    CHECK(mqtt_unlock_count == 0);

    /* In-dialog INFO during an established call unlocks. */
    fake_sip_state = SIP_CALL_STATE_ESTABLISHED;
    CHECK(on_rx_request(&request));
    CHECK(fake_last_stateless_status == 200);
    CHECK(intercom_counts[INTERCOM_CMD_UNLOCK_DOOR] == 1 && mqtt_unlock_count == 1);

    /* Same INFO from a host outside sip_allowed_peers is forbidden. */
    set_source(&request, "192.0.2.99");
    CHECK(on_rx_request(&request));
    CHECK(fake_last_stateless_status == 403);
    CHECK(mqtt_unlock_count == 1);

    /* INVITE from an unknown host never reaches the call module. */
    set_request_method(&request, &message, FAKE_METHOD_INVITE, "INVITE");
    set_source(&request, "203.0.113.5");
    CHECK(on_rx_request(&request));
    CHECK(fake_invite_count == 0 && fake_last_stateless_status == 403);

    /* ACK from an unknown host is dropped silently. */
    set_request_method(&request, &message, FAKE_METHOD_ACK, "ACK");
    set_source(&request, "203.0.113.5");
    fake_last_stateless_status = 0;
    CHECK(on_rx_request(&request));
    CHECK(fake_ack_count == 0 && fake_last_stateless_status == 0);

    /* Responses from unknown hosts are consumed but ignored. */
    CHECK(on_rx_response(&request));
    CHECK(fake_response_handled_count == 0);
    set_source(&request, "192.0.2.31");
    CHECK(on_rx_response(&request));
    CHECK(fake_response_handled_count == 1);

    /* Widened list admits a LAN softphone. */
    snprintf(app_config.sip_allowed_peers, sizeof(app_config.sip_allowed_peers),
             "auto, 198.51.100.0/24");
    set_request_method(&request, &message, FAKE_METHOD_INVITE, "INVITE");
    set_source(&request, "198.51.100.20");
    CHECK(on_rx_request(&request));
    CHECK(fake_invite_count == 1);
    CHECK(sip_acl_denied_count == 4);
}

static void test_keyframe_requests(void) {
    int control[2];
    char buffer[64];
    ssize_t got;
    pjsip_rx_data request;
    pjsip_msg message;
    pjsip_msg_body body;
    struct sockaddr_in from;
    const unsigned char pli[] = {
        0x81, 206, 0x00, 0x02, 0, 0, 0, 1, 0, 0, 0, 2
    };
    const char *xml =
        "<?xml version=\"1.0\"?><media_control><vc_primitive><to_encoder>"
        "<picture_fast_update/></to_encoder></vc_primitive></media_control>";

    reset_records();
    CHECK(request_video_keyframe("no-worker") == -1);
    CHECK(pipe(control) == 0);
    CHECK(fcntl(control[0], F_SETFL, O_NONBLOCK) == 0);
    video_bridge_pid = 4242;
    video_bridge_control_fd = control[1];
    video_bridge_has_sip_rtp = 1;
    fake_sip_state = SIP_CALL_STATE_ESTABLISHED;
    snprintf(fake_sip_session.remote_ip, sizeof(fake_sip_session.remote_ip),
             "198.51.100.9");

    /* SIP INFO picture_fast_update forces an IDR and is answered 200. */
    set_request_method(&request, &message, 0, "INFO");
    set_message_body(&message, &body, xml);
    CHECK(handle_sip_info_dtmf(&request));
    CHECK(fake_last_stateless_status == 200);
    got = read(control[0], buffer, sizeof(buffer) - 1);
    CHECK(got == 10 && memcmp(buffer, "FORCE_IDR\n", 10) == 0);
    CHECK(mqtt_unlock_count == 0);

    /* A burst of requests is rate-limited. */
    CHECK(request_video_keyframe("burst") == 0);
    CHECK(read(control[0], buffer, sizeof(buffer)) < 0);

    /* RTCP PLI from the call peer forces an IDR. */
    last_video_keyframe_request_ms = 0;
    memset(&from, 0, sizeof(from));
    from.sin_family = AF_INET;
    CHECK(inet_pton(AF_INET, "198.51.100.9", &from.sin_addr) == 1);
    handle_video_rtcp_packet(pli, sizeof(pli), &from);
    got = read(control[0], buffer, sizeof(buffer) - 1);
    CHECK(got == 10);

    /* PLI from another host or without a SIP video sink is ignored. */
    last_video_keyframe_request_ms = 0;
    CHECK(inet_pton(AF_INET, "198.51.100.10", &from.sin_addr) == 1);
    handle_video_rtcp_packet(pli, sizeof(pli), &from);
    CHECK(read(control[0], buffer, sizeof(buffer)) < 0);
    CHECK(inet_pton(AF_INET, "198.51.100.9", &from.sin_addr) == 1);
    video_bridge_has_sip_rtp = 0;
    handle_video_rtcp_packet(pli, sizeof(pli), &from);
    CHECK(read(control[0], buffer, sizeof(buffer)) < 0);

    /* The RTCP socket binds video_rtp_port + 1 and is polled safely. */
    app_config.video_rtp_port = 0;
    CHECK(setup_video_rtcp_socket() == -1);
    video_rtcp_socket = -1;
    poll_video_rtcp();

    video_bridge_pid = -1;
    video_bridge_control_fd = -1;
    close(control[0]);
    close(control[1]);
}

static const unsigned char alarm_frame[4] = {0xfb, 0x11, 0x00, 0x1c};
static const unsigned char handset_frame[4] = {0xfb, 0x23, 0x00, 0x2e};

static void send_invite_from(const char *ip) {
    pjsip_rx_data request;
    pjsip_msg message;

    set_request_method(&request, &message, FAKE_METHOD_INVITE, "INVITE");
    set_source(&request, ip);
    fake_last_stateless_status = 0;
    CHECK(on_rx_request(&request));
}

static void test_acl_auto_with_outgoing_disabled(void) {
    reset_records();
    snprintf(app_config.outgoing_call_target, sizeof(app_config.outgoing_call_target),
             "sip:100@192.0.2.31:5060");
    snprintf(app_config.sip_allowed_peers, sizeof(app_config.sip_allowed_peers), "auto");
    app_config.sip_outgoing_call_enabled = 0;

    /* auto follows the outgoing target only while outgoing SIP is enabled. */
    send_invite_from("192.0.2.31");
    CHECK(fake_invite_count == 0 && fake_last_stateless_status == 403);
    send_invite_from("198.51.100.13");
    CHECK(fake_invite_count == 0 && fake_last_stateless_status == 403);

    /* The talk-back host is configured from Home Assistant. */
    mqtt_set_sip_allowed_peers_callback(" 198.51.100.13 ", NULL);
    CHECK(strcmp(app_config.sip_allowed_peers, "198.51.100.13") == 0);
    CHECK(strcmp(mqtt_last_allowed_peers, "198.51.100.13") == 0);
    send_invite_from("198.51.100.13");
    CHECK(fake_invite_count == 1);
    send_invite_from("192.0.2.31");
    CHECK(fake_invite_count == 1 && fake_last_stateless_status == 403);

    /* Invalid input is rejected and the previous value re-published. */
    mqtt_set_sip_allowed_peers_callback("not-an-ip", NULL);
    CHECK(strcmp(app_config.sip_allowed_peers, "198.51.100.13") == 0);
    CHECK(strcmp(mqtt_last_allowed_peers, "198.51.100.13") == 0);
    /* Clearing the text field restores auto. */
    mqtt_set_sip_allowed_peers_callback("", NULL);
    CHECK(strcmp(app_config.sip_allowed_peers, "auto") == 0);
    mqtt_set_sip_outgoing_call_enabled_callback(1, NULL);
    send_invite_from("192.0.2.31");
    CHECK(fake_invite_count == 2);

    mqtt_set_sip_incoming_calls_enabled_callback(0, NULL);
    CHECK(app_config.sip_incoming_calls_enabled == 0 && fake_incoming_enabled == 0);
    mqtt_set_sip_incoming_calls_enabled_callback(1, NULL);
    CHECK(fake_incoming_enabled == 1);
}

static void test_ring_survives_sip_failure(void) {
    pthread_t thread;
    ringing_timeout_request_t *request;

    /* Real panel ring, outgoing SIP answered 404: ringing must continue. */
    reset_records();
    app_config.sip_outgoing_call_enabled = 1;
    handle_uart_frame(alarm_frame);
    CHECK(fake_make_call_count == 1 && fake_sip_state == SIP_CALL_STATE_CALLING);
    CHECK(strcmp(mqtt_last_media_state, "ringing") == 0);
    fake_sip_state = SIP_CALL_STATE_IDLE;
    on_call_state_change(SIP_CALL_STATE_CALLING, SIP_CALL_STATE_IDLE, NULL);
    CHECK(strcmp(mqtt_last_media_state, "ringing") == 0);
    CHECK(get_ring_in_progress());
    /* The handset ends the ring. */
    handle_uart_frame(handset_frame);
    CHECK(strcmp(mqtt_last_media_state, "idle") == 0);
    CHECK(!get_ring_in_progress());

    /* Outgoing disabled: a cancelled incoming attempt keeps ringing, an
     * established and ended talk-back call returns to idle. */
    reset_records();
    handle_uart_frame(alarm_frame);
    CHECK(fake_make_call_count == 0);
    CHECK(strcmp(mqtt_last_media_state, "ringing") == 0);
    on_call_state_change(SIP_CALL_STATE_INCOMING, SIP_CALL_STATE_IDLE, NULL);
    CHECK(strcmp(mqtt_last_media_state, "ringing") == 0);
    on_call_state_change(SIP_CALL_STATE_INCOMING, SIP_CALL_STATE_ESTABLISHED, NULL);
    CHECK(strcmp(mqtt_last_media_state, "established") == 0);
    CHECK(!get_ring_in_progress());
    on_call_state_change(SIP_CALL_STATE_ESTABLISHED, SIP_CALL_STATE_IDLE, NULL);
    CHECK(strcmp(mqtt_last_media_state, "idle") == 0);

    /* No ring pending: a failed SIP attempt still returns to idle. */
    reset_records();
    mqtt_publish_media_state("ringing");
    on_call_state_change(SIP_CALL_STATE_CALLING, SIP_CALL_STATE_FAILED, NULL);
    CHECK(strcmp(mqtt_last_media_state, "idle") == 0);

    /* Ring timeout while the SIP attempt is still active: the ring ends and
     * the later SIP failure publishes idle. */
    reset_records();
    app_config.sip_outgoing_call_enabled = 1;
    handle_uart_frame(alarm_frame);
    request = calloc(1, sizeof(*request));
    CHECK(request != NULL);
    pthread_mutex_lock(&ringing_timeout_mutex);
    request->generation = ringing_timeout_generation;
    pthread_mutex_unlock(&ringing_timeout_mutex);
    request->timeout_seconds = 1;
    CHECK(pthread_create(&thread, NULL, ringing_timeout_thread_func, request) == 0);
    CHECK(pthread_join(thread, NULL) == 0);
    CHECK(!get_ring_in_progress());
    CHECK(strcmp(mqtt_last_media_state, "ringing") == 0);
    fake_sip_state = SIP_CALL_STATE_IDLE;
    on_call_state_change(SIP_CALL_STATE_RINGING, SIP_CALL_STATE_IDLE, NULL);
    CHECK(strcmp(mqtt_last_media_state, "idle") == 0);
    invalidate_ringing_timeout("test-end");
}

static void test_incoming_ring_guard(void) {
    unsigned long long now;

    reset_records();
    app_config.sip_incoming_requires_ring_ms = 90000;

    /* No ring yet: the building line must not be opened. */
    send_invite_from("198.51.100.13");
    CHECK(fake_invite_count == 0 && fake_last_stateless_status == 486);

    /* A panel ring opens the window. */
    handle_uart_frame(alarm_frame);
    send_invite_from("198.51.100.13");
    CHECK(fake_invite_count == 1);

    /* The handset answered: the ring is consumed. */
    handle_uart_frame(handset_frame);
    send_invite_from("198.51.100.13");
    CHECK(fake_invite_count == 1 && fake_last_stateless_status == 486);

    /* An expired ring does not count. */
    now = now_ms();
    last_ring_ms = now - 90001ULL;
    CHECK(strcmp(incoming_invite_rejection(now), "no-recent-ring") == 0);
    last_ring_ms = now - 1000ULL;
    CHECK(incoming_invite_rejection(now) == NULL);

    /* re-INVITEs inside the current call are never blocked. */
    last_ring_ms = 0;
    fake_sip_state = SIP_CALL_STATE_ESTABLISHED;
    fake_in_dialog = PJ_TRUE;
    send_invite_from("198.51.100.13");
    CHECK(fake_invite_count == 2);

    /* Re-dial right after the WiBox hung up is refused. */
    reset_records();
    app_config.sip_incoming_block_after_hangup_ms = 10000;
    handle_uart_frame(alarm_frame);
    fake_sip_state = SIP_CALL_STATE_ESTABLISHED;
    terminate_call_from_serial("test-panel-hangup");
    CHECK(fake_terminate_count == 1 && fake_sip_state == SIP_CALL_STATE_IDLE);
    CHECK(last_local_hangup_ms != 0 && last_ring_ms == 0);
    send_invite_from("198.51.100.13");
    CHECK(fake_invite_count == 0 && fake_last_stateless_status == 486);
    now = now_ms();
    last_local_hangup_ms = now - 10001ULL;
    CHECK(incoming_invite_rejection(now) == NULL);
    send_invite_from("198.51.100.13");
    CHECK(fake_invite_count == 1);

    /* Both guards off (defaults): behaviour unchanged. */
    reset_records();
    send_invite_from("198.51.100.13");
    CHECK(fake_invite_count == 1);
}

static void test_door_unlock_delayed_hangup(void) {
    reset_records();
    app_config.hangup_on_door_unlock = 1;
    app_config.hangup_on_door_unlock_delay_ms = 100;
    fake_sip_state = SIP_CALL_STATE_ESTABLISHED;
    snprintf(fake_sip_session.call_id_buf, sizeof(fake_sip_session.call_id_buf), "call-1");
    mqtt_open_door_callback(NULL);
    CHECK(mqtt_unlock_count == 1);
    CHECK(fake_terminate_count == 0);
    usleep(400000);
    CHECK(fake_terminate_count == 1 && fake_sip_state == SIP_CALL_STATE_IDLE);
    CHECK(last_local_hangup_ms != 0);

    /* The call that was unlocked ended and another one started: keep it. */
    reset_records();
    app_config.hangup_on_door_unlock = 1;
    app_config.hangup_on_door_unlock_delay_ms = 100;
    fake_sip_state = SIP_CALL_STATE_ESTABLISHED;
    snprintf(fake_sip_session.call_id_buf, sizeof(fake_sip_session.call_id_buf), "call-2");
    mqtt_open_door_callback(NULL);
    snprintf(fake_sip_session.call_id_buf, sizeof(fake_sip_session.call_id_buf), "call-3");
    usleep(400000);
    CHECK(fake_terminate_count == 0 && fake_sip_state == SIP_CALL_STATE_ESTABLISHED);

    /* Delay 0 keeps the immediate hang-up. */
    reset_records();
    app_config.hangup_on_door_unlock = 1;
    fake_sip_state = SIP_CALL_STATE_ESTABLISHED;
    mqtt_open_door_callback(NULL);
    CHECK(fake_terminate_count == 1 && last_local_hangup_ms != 0);

    mqtt_set_hangup_on_door_unlock_delay_ms_callback(99999, NULL);
    CHECK(app_config.hangup_on_door_unlock_delay_ms == 30000);
    mqtt_set_sip_incoming_requires_ring_ms_callback(90000, NULL);
    CHECK(app_config.sip_incoming_requires_ring_ms == 90000);
    mqtt_set_sip_incoming_block_after_hangup_ms_callback(-5, NULL);
    CHECK(app_config.sip_incoming_block_after_hangup_ms == 0);
}

static void test_simulated_ding_keeps_line_closed(void) {
    reset_records();
    CHECK(app_config.developer_simulated_ding_opens_panel == 0);
    handle_control_message("DING");
    CHECK(intercom_counts[INTERCOM_CMD_START_CALL] == 0);
    CHECK(!simulated_ding_panel_context_active && !get_call_active_status());
    CHECK(strcmp(mqtt_last_media_state, "ringing") == 0);
    mqtt_simulate_handset_answered_callback(NULL);
    CHECK(intercom_counts[INTERCOM_CMD_STOP_CALL] == 0);
    CHECK(strcmp(mqtt_last_media_state, "idle") == 0);

    mqtt_set_developer_simulated_ding_opens_panel_callback(1, NULL);
    handle_control_message("DING");
    CHECK(intercom_counts[INTERCOM_CMD_START_CALL] == 1);
    mqtt_simulate_handset_answered_callback(NULL);
    CHECK(intercom_counts[INTERCOM_CMD_STOP_CALL] == 1);
}

static void* run_audio_output(void* arg) {
    (void)arg;
    return audio_output_handler(NULL);
}

static void send_rtp_burst(int sender, const struct sockaddr_in *to, int count) {
    unsigned char packet[172];
    int i;

    memset(packet, 0xd5, sizeof(packet));
    packet[0] = 0x80;
    packet[1] = 8;
    for (i = 0; i < count; i++) {
        packet[3] = (unsigned char)i;
        CHECK(sendto(sender, packet, sizeof(packet), 0,
                     (const struct sockaddr *)to, sizeof(*to)) == (ssize_t)sizeof(packet));
    }
}

static void wait_for_frames(int expected) {
    int waited;
    for (waited = 0; waited < 100 && audio_frames_played < expected; waited++) {
        usleep(10000);
    }
}

static void test_audio_rx_source_filter(void) {
    struct sockaddr_in local;
    socklen_t local_len = sizeof(local);
    int sender;
    pthread_t thread;

    reset_records();
    rtp_socket = socket(AF_INET, SOCK_DGRAM, 0);
    sender = socket(AF_INET, SOCK_DGRAM, 0);
    CHECK(rtp_socket >= 0 && sender >= 0);
    memset(&local, 0, sizeof(local));
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(bind(rtp_socket, (struct sockaddr *)&local, sizeof(local)) == 0);
    CHECK(getsockname(rtp_socket, (struct sockaddr *)&local, &local_len) == 0);

    set_audio_engine_running(1);
    CHECK(pthread_create(&thread, NULL, run_audio_output, NULL) == 0);

    /* No SIP target: packets are drained and never played. */
    send_rtp_burst(sender, &local, 3);
    usleep(100000);
    CHECK(audio_frames_played == 0);

    /* Target is another host: our 127.0.0.1 packets are rejected. */
    start_audio_session("127.0.0.2", 9000);
    send_rtp_burst(sender, &local, 3);
    usleep(100000);
    CHECK(audio_frames_played == 0);

    /* Target is the real sender: packets reach the speaker. */
    clear_audio_sip_target();
    start_audio_session("127.0.0.1", 9000);
    send_rtp_burst(sender, &local, 3);
    wait_for_frames(3);
    CHECK(audio_frames_played == 3);

    set_audio_engine_running(0);
    CHECK(pthread_join(thread, NULL) == 0);
    clear_audio_sip_target();
    close(sender);
    close(rtp_socket);
    rtp_socket = -1;
}

static void test_vds_address_write_guard(void) {
    unsigned char addr_250[4] = {0xFB, 0x18, 0xFA, 0x2D};
    unsigned char addr_2[4] = {0xFB, 0x18, 0x02, 0x25};
    unsigned char reset[4] = {0xFB, 0x20, 0x00, 0x2B};
    int reboots;

    reset_records();
    vds_frame_count = 0;
    vds_last_reported_address = -1;

    /* Not armed: a write sends nothing. */
    mqtt_set_vds_address_callback(1, NULL);
    CHECK(vds_frame_count == 0);
    CHECK(mqtt_vds_armed_state == 0);

    /* Read with an unknown address sends the FB 10 04 query. */
    mqtt_read_vds_address_callback(NULL);
    CHECK(vds_frame_count == 1 && vds_frames[0][0] == 0x10 && vds_frames[0][1] == 0x04);

    /* The MCU reports "unprogrammed": a read would store 4, so it is refused. */
    handle_uart_frame(addr_250);
    CHECK(vds_last_reported_address == 250);
    mqtt_read_vds_address_callback(NULL);
    CHECK(vds_frame_count == 1);

    /* CMD_RESET reboots unless a write is armed. */
    reboots = system_count;
    handle_uart_frame(reset);
    CHECK(system_count == reboots + 1);
    mqtt_set_vds_write_armed_callback(1, NULL);
    CHECK(mqtt_vds_armed_state == 1 && vds_write_is_armed());
    handle_uart_frame(reset);
    CHECK(system_count == reboots + 1);

    /* Armed: one write (plus a read-back), then disarmed. */
    vds_frame_count = 0;
    mqtt_set_vds_address_callback(2, NULL);
    CHECK(vds_frame_count == 2);
    CHECK(vds_frames[0][0] == 0x10 && vds_frames[0][1] == 2);
    CHECK(vds_frames[1][1] == 0x04);
    CHECK(!vds_write_is_armed() && mqtt_vds_armed_state == 0);
    handle_uart_frame(addr_2);
    CHECK(vds_last_reported_address == 2);

    /* A second write needs a new arm; out of range is refused but disarms. */
    mqtt_set_vds_address_callback(3, NULL);
    CHECK(vds_frame_count == 2);
    mqtt_set_vds_write_armed_callback(1, NULL);
    mqtt_set_vds_address_callback(250, NULL);
    CHECK(vds_frame_count == 2 && !vds_write_is_armed());

    /* An arm lapses on its own. */
    mqtt_set_vds_write_armed_callback(1, NULL);
    vds_write_armed_until_ms = monotonic_ms() - 1;
    vds_expire_write_arm();
    CHECK(mqtt_vds_armed_state == 0 && !vds_write_is_armed());
}

static void test_backchannel_gate(void) {
    reset_records();
    app_config.rtsp_backchannel_requires_line = 1;
    clear_audio_sip_target();
    set_call_active_status(PJ_FALSE);

    /* Line closed: client audio is dropped, and nothing opens the line. */
    CHECK(!backchannel_playback_allowed(NULL));
    CHECK(intercom_counts[INTERCOM_CMD_START_CALL] == 0);

    /* Line open (call / ring answered): audible. */
    set_call_active_status(PJ_TRUE);
    CHECK(backchannel_playback_allowed(NULL));

    /* A SIP call's media owns the speaker. */
    start_audio_session("198.51.100.9", 9000);
    CHECK(!backchannel_playback_allowed(NULL));
    stop_audio_session();

    /* Explicit opt-out of the line requirement. */
    set_call_active_status(PJ_FALSE);
    mqtt_set_int_setting_callback("rtsp_backchannel_requires_line", 0, NULL);
    CHECK(strcmp(mqtt_last_int_setting_key, "rtsp_backchannel_requires_line") == 0);
    CHECK(mqtt_last_int_setting_value == 0);
    CHECK(backchannel_playback_allowed(NULL));
    CHECK(intercom_counts[INTERCOM_CMD_START_CALL] == 0);
    mqtt_set_int_setting_callback("rtsp_backchannel_requires_line", 1, NULL);

    mqtt_set_int_setting_callback("rtsp_backchannel_enabled", 0, NULL);
    CHECK(rtsp_backchannel_enabled_state == 0 && app_config.rtsp_backchannel_enabled == 0);
    mqtt_set_int_setting_callback("rtsp_backchannel_enabled", 1, NULL);
    CHECK(rtsp_backchannel_enabled_state == 1);
}

static void test_rtsp_line_hold_settings(void) {
    reset_records();
    set_call_active_status(PJ_FALSE);
    fake_sip_state = SIP_CALL_STATE_IDLE;

    /* Default off: viewers never open the building line. */
    CHECK(app_config.rtsp_intercom_line_enabled == 0);
    rtsp_intercom_line_sync(1, "test");
    CHECK(intercom_counts[INTERCOM_CMD_START_CALL] == 0);

    /* Opt-in from HA: the line follows viewers, and disabling releases it. */
    mqtt_set_int_setting_callback("rtsp_intercom_line_enabled", 1, NULL);
    CHECK(mqtt_last_int_setting_value == 1);
    rtsp_intercom_line_sync(1, "test");
    CHECK(intercom_counts[INTERCOM_CMD_START_CALL] == 1);
    CHECK(rtsp_line_opened_by_us);
    mqtt_set_int_setting_callback("rtsp_intercom_line_enabled", 0, NULL);
    CHECK(intercom_counts[INTERCOM_CMD_STOP_CALL] == 1);
    CHECK(!rtsp_line_opened_by_us && !get_call_active_status());
    rtsp_intercom_line_sync(1, "test");
    CHECK(intercom_counts[INTERCOM_CMD_START_CALL] == 1);

    mqtt_set_int_setting_callback("rtsp_intercom_line_max_seconds", 99999, NULL);
    CHECK(app_config.rtsp_intercom_line_max_seconds == 3600);
    mqtt_set_int_setting_callback("rtsp_intercom_line_max_seconds", -5, NULL);
    CHECK(app_config.rtsp_intercom_line_max_seconds == 0);
    mqtt_set_int_setting_callback("rtsp_intercom_line_max_seconds", 180, NULL);
}

static void test_audio_silence_health(void) {
    unsigned long long t = 1000000ULL;

    reset_records();
    set_call_active_status(PJ_FALSE);
    fake_sip_state = SIP_CALL_STATE_IDLE;
    app_config.audio_silence_recovery_enabled = 0;
    app_config.audio_silence_reboot_enabled = 0;
    set_audio_engine_running(1);
    rtsp_audio_clients = 1;
    audio_health_ok = 1;
    audio_silent_since_ms = 0;
    audio_silence_faults = 0;
    mqtt_health_state = -1;

    /* Noise keeps it healthy. */
    audio_input_peak = 40;
    audio_health_check(t);
    CHECK(audio_silent_since_ms == 0 && audio_silence_faults == 0);

    /* 20 s flat: reported, no restart or reboot when both are off. */
    audio_input_peak = 0;
    audio_health_check(t += 5000ULL);
    audio_health_check(t += 20000ULL);
    CHECK(audio_silence_faults == 1 && mqtt_health_state == 0);
    CHECK(strcmp(mqtt_health_detail, "audio input silent") == 0);
    CHECK(audio_stop_count == 0 && reboot_count == 0);

    /* Reboot is opt-in and deferred while the intercom line is open. */
    app_config.audio_silence_reboot_enabled = 1;
    audio_health_check(t += 20000ULL);
    set_call_active_status(PJ_TRUE);
    audio_health_check(t += 20000ULL);
    CHECK(audio_silence_faults == 3 && reboot_count == 0);
    set_call_active_status(PJ_FALSE);
    audio_health_check(t += 20000ULL);
    CHECK(reboot_count == 1);

    /* Sound returns: healthy again. */
    audio_input_peak = 30;
    audio_health_check(t += 5000ULL);
    CHECK(mqtt_health_state == 1 && audio_silence_faults == 0);

    /* No listeners: never judged. */
    rtsp_audio_clients = 0;
    audio_input_peak = 0;
    audio_health_check(t += 60000ULL);
    CHECK(audio_silent_since_ms == 0);
    app_config.audio_silence_reboot_enabled = 0;
    app_config.audio_silence_recovery_enabled = 1;
    set_audio_engine_running(0);
}

static int main_reason_is(const char *reason) {
    int matches;

    pthread_mutex_lock(&intercom_record_mutex);
    matches = strcmp(mqtt_main_reason, reason) == 0;
    pthread_mutex_unlock(&intercom_record_mutex);
    return matches;
}

static void test_main_camera_refusals(void) {
    /* Disabled by default: refused, nothing on the wire. */
    reset_records();
    CHECK(request_main_camera(1, "test") == 0);
    CHECK(intercom_count(INTERCOM_CMD_START_CALL) == 0);
    CHECK(mqtt_main_state == 0 && main_reason_is("refused:disabled"));
    CHECK(prometheus_main_refused_count == 1);

    /* Line already open (panel call, snapshot, SIP...): busy. */
    reset_records();
    app_config.monitor_enabled = 1;
    app_config.monitor_max_seconds = 20;
    CHECK(ensure_intercom_call_open("test") == 1);
    CHECK(request_main_camera(1, "test") == 0);
    CHECK(main_reason_is("refused:busy"));
    CHECK(intercom_count(INTERCOM_CMD_START_CALL) == 1);
    CHECK(close_intercom_call("test") == 0);

    /* Ring in progress: busy, the ring is never disturbed. */
    reset_records();
    app_config.monitor_enabled = 1;
    handle_uart_frame(alarm_frame);
    CHECK(get_ring_in_progress());
    CHECK(request_main_camera(1, "test") == 0);
    CHECK(main_reason_is("refused:busy"));
    CHECK(intercom_count(INTERCOM_CMD_START_CALL) == 0);
    CHECK(intercom_count(INTERCOM_CMD_STOP_CALL) == 0);

    /* SIP call in progress: busy. */
    reset_records();
    app_config.monitor_enabled = 1;
    fake_sip_state = SIP_CALL_STATE_CALLING;
    CHECK(request_main_camera(1, "test") == 0);
    CHECK(main_reason_is("refused:busy"));
    fake_sip_state = SIP_CALL_STATE_IDLE;

    /* UART failure: refused, inactive. */
    reset_records();
    app_config.monitor_enabled = 1;
    intercom_fail_command = INTERCOM_CMD_START_CALL;
    CHECK(request_main_camera(1, "test") == -1);
    CHECK(!monitor_is_active());
    CHECK(main_reason_is("refused:uart_error"));
    intercom_fail_command = -1;
}

static void test_main_camera_timeout_and_stop(void) {
    int i;

    /* Opens the idle line, refuses a second press, STOPs after the hold. */
    reset_records();
    app_config.monitor_enabled = 1;
    app_config.monitor_max_seconds = 1;   /* clamped to the 5 s minimum */
    CHECK(request_main_camera(1, "test") == 1);
    CHECK(monitor_is_active());
    CHECK(get_call_active_status());
    CHECK(intercom_count(INTERCOM_CMD_START_CALL) == 1);
    CHECK(mqtt_main_state == 1 && main_reason_is("active"));
    CHECK(prometheus_main_request_count == 1);
    CHECK(request_main_camera(1, "test") == 0);
    CHECK(mqtt_main_state == 1 && main_reason_is("refused:already_active"));
    CHECK(intercom_count(INTERCOM_CMD_START_CALL) == 1);
    for (i = 0; i < 140 && monitor_is_active(); i++) {
        usleep(50000);
    }
    CHECK(!monitor_is_active());
    CHECK(intercom_count(INTERCOM_CMD_STOP_CALL) == 1);
    CHECK(!get_call_active_status());
    CHECK(mqtt_main_state == 0 && main_reason_is("timeout"));

    /* OFF stops early; OFF when idle sends nothing. */
    reset_records();
    app_config.monitor_enabled = 1;
    app_config.monitor_max_seconds = 20;
    CHECK(request_main_camera(1, "test") == 1);
    CHECK(request_main_camera(0, "test") == 1);
    CHECK(intercom_count(INTERCOM_CMD_STOP_CALL) == 1);
    CHECK(mqtt_main_state == 0 && main_reason_is("stopped"));
    CHECK(request_main_camera(0, "test") == 0);
    CHECK(intercom_count(INTERCOM_CMD_STOP_CALL) == 1);

    /* Disabling while active releases the bus. */
    CHECK(request_main_camera(1, "test") == 1);
    mqtt_set_int_setting_callback("monitor_enabled", 0, NULL);
    CHECK(!monitor_is_active());
    CHECK(intercom_count(INTERCOM_CMD_STOP_CALL) == 2);
    CHECK(main_reason_is("disabled"));
    mqtt_set_int_setting_callback("monitor_max_seconds", 999, NULL);
    CHECK(app_config.monitor_max_seconds == 60);

    /* A panel hang-up ends the hold without another STOP. */
    reset_records();
    app_config.monitor_enabled = 1;
    app_config.monitor_max_seconds = 20;
    CHECK(request_main_camera(1, "test") == 1);
    {
        static const unsigned char hangup1[4] = {0xfb, 0x13, 0x01, 0x1f};
        handle_uart_frame(hangup1);
    }
    CHECK(!monitor_is_active());
    CHECK(main_reason_is("line_closed"));
    CHECK(intercom_count(INTERCOM_CMD_STOP_CALL) == 0);
}

static void test_main_camera_ring_releases_bus(void) {
    const int expected[] = {
        INTERCOM_CMD_START_CALL,   /* street camera on demand */
        INTERCOM_CMD_STOP_CALL     /* ring: bus released at once */
    };

    reset_records();
    app_config.monitor_enabled = 1;
    app_config.monitor_max_seconds = 20;
    app_config.sip_outgoing_call_enabled = 1;
    CHECK(request_main_camera(1, "test") == 1);
    handle_uart_frame(alarm_frame);
    CHECK(!monitor_is_active());
    CHECK(main_reason_is("ring"));
    CHECK(!get_call_active_status());
    CHECK(intercom_log_matches(expected, 2));
    /* The ring flow carries on as usual. */
    CHECK(get_ring_in_progress());
    CHECK(strcmp(mqtt_last_media_state, "ringing") == 0);
    CHECK(fake_make_call_count == 1 && fake_sip_state == SIP_CALL_STATE_CALLING);
    fake_sip_state = SIP_CALL_STATE_IDLE;
    on_call_state_change(SIP_CALL_STATE_CALLING, SIP_CALL_STATE_IDLE, NULL);
    handle_uart_frame(handset_frame);
}

static void test_main_camera_sip_handover_and_f1(void) {
    const int expected[] = {
        INTERCOM_CMD_START_CALL,   /* street camera on demand */
        INTERCOM_CMD_F1_ON,        /* hall camera while the monitor holds */
        INTERCOM_CMD_F1_OFF,
        INTERCOM_CMD_STOP_CALL     /* only when the SIP call ends */
    };
    int i;

    reset_records();
    app_config.monitor_enabled = 1;
    app_config.monitor_max_seconds = 5;
    app_config.video_secondary_enabled = 1;
    app_config.video_secondary_max_ms = 5000;
    CHECK(request_main_camera(1, "test") == 1);

    /* The hall camera works while the monitor holds the line. */
    CHECK(request_secondary_camera(0, "test") == 1);
    CHECK(secondary_camera_revert(current_secondary_generation(), "test") == 1);

    /* A SIP call answered on the held line takes it over: no STOP. */
    fake_sip_state = SIP_CALL_STATE_ESTABLISHED;
    on_call_state_change(SIP_CALL_STATE_RINGING, SIP_CALL_STATE_ESTABLISHED, NULL);
    CHECK(!monitor_is_active());
    CHECK(main_reason_is("handover"));
    CHECK(get_call_active_status());
    CHECK(intercom_count(INTERCOM_CMD_START_CALL) == 1);
    CHECK(intercom_count(INTERCOM_CMD_STOP_CALL) == 0);
    /* The cancelled timer never STOPs the call's line. */
    for (i = 0; i < 4; i++) {
        usleep(100000);
    }
    CHECK(intercom_count(INTERCOM_CMD_STOP_CALL) == 0);

    fake_sip_state = SIP_CALL_STATE_IDLE;
    on_call_state_change(SIP_CALL_STATE_ESTABLISHED, SIP_CALL_STATE_IDLE, NULL);
    CHECK(intercom_log_matches(expected, 4));
}

static int monitor_marker_exists(void) {
    return access(MONITOR_LINE_MARKER_PATH, F_OK) == 0;
}

static void create_monitor_marker(void) {
    FILE *fp = fopen(MONITOR_LINE_MARKER_PATH, "w");
    CHECK(fp != NULL);
    fclose(fp);
}

/* The street-camera hold leaves a marker while it owns the line. */
static void test_main_camera_line_marker(void) {
    static const unsigned char hangup1[4] = {0xfb, 0x13, 0x01, 0x1f};

    unlink(MONITOR_LINE_MARKER_PATH);
    reset_records();
    app_config.monitor_enabled = 1;
    app_config.monitor_max_seconds = 20;
    CHECK(request_main_camera(1, "test") == 1);
    CHECK(monitor_marker_exists());
    CHECK(request_main_camera(0, "test") == 1);
    CHECK(!monitor_marker_exists());

    /* Line closed by someone else, or a SIP hand-over: removed too. */
    CHECK(request_main_camera(1, "test") == 1);
    CHECK(monitor_marker_exists());
    handle_uart_frame(hangup1);
    CHECK(!monitor_marker_exists());
    CHECK(request_main_camera(1, "test") == 1);
    monitor_handover("test");
    CHECK(!monitor_marker_exists());
    close_intercom_call("test");

    /* Refused or failed opens never leave one. */
    reset_records();
    app_config.monitor_enabled = 1;
    intercom_fail_command = INTERCOM_CMD_START_CALL;
    CHECK(request_main_camera(1, "test") == -1);
    CHECK(!monitor_marker_exists());
    intercom_fail_command = -1;
}

/* Start-up: F1 OFF always; STOP_CALL once only for a leftover hold marker. */
static void test_startup_line_recovery(void) {
    unlink(MONITOR_LINE_MARKER_PATH);
    reset_records();
    startup_line_recovery();
    CHECK(intercom_count(INTERCOM_CMD_F1_OFF) == 1);
    CHECK(intercom_count(INTERCOM_CMD_STOP_CALL) == 0);

    reset_records();
    create_monitor_marker();
    startup_line_recovery();
    CHECK(intercom_count(INTERCOM_CMD_F1_OFF) == 1);
    CHECK(intercom_count(INTERCOM_CMD_STOP_CALL) == 1);
    CHECK(!get_call_active_status());
    CHECK(!monitor_marker_exists());
    startup_line_recovery();               /* only once */
    CHECK(intercom_count(INTERCOM_CMD_STOP_CALL) == 1);

    /* A call is active: leave the line alone, still drop the marker. */
    reset_records();
    CHECK(ensure_intercom_call_open("test") == 1);
    create_monitor_marker();
    startup_line_recovery();
    CHECK(intercom_count(INTERCOM_CMD_STOP_CALL) == 0);
    CHECK(get_call_active_status());
    CHECK(!monitor_marker_exists());
    close_intercom_call("test");
}

static int conf_repo_is(const char *path, const char *expected) {
    wibox_config_t loaded;

    return config_load(path, &loaded) == 0 &&
           strcmp(loaded.firmware_update_repo, expected) == 0;
}

/* Firmware Update Repository: checked on GitHub (stubbed firmware_update
 * --repo-exists exit status), then saved to the loaded config. */
static void test_firmware_update_repo_persist(void) {
    static const char path[] = "/tmp/wibox-orchestration-conf";
    FILE *fp;

    reset_records();
    fp = fopen(path, "w");
    CHECK(fp != NULL);
    fputs("sip_port=5070\nfirmware_update_repo=segator/wibox-media\n", fp);
    fclose(fp);
    snprintf(app_config.firmware_update_repo, sizeof(app_config.firmware_update_repo),
             "segator/wibox-media");
    app_config_path = path;

    /* 404: rejected, nothing saved. */
    system_result = 3 << 8;
    CHECK(mqtt_set_firmware_update_repo_callback("segator/wibox-mediaa", NULL) == -1);
    CHECK(strstr(system_last_command, "--repo-exists segator/wibox-mediaa") != NULL);
    CHECK(strcmp(app_config.firmware_update_repo, "segator/wibox-media") == 0);
    CHECK(conf_repo_is(path, "segator/wibox-media"));

    /* Network or other error (exit 1, killed by the timeout, system()
     * failure): rejected too. */
    system_result = 1 << 8;
    CHECK(mqtt_set_firmware_update_repo_callback("acme/fork", NULL) == -1);
    system_result = SIGALRM;            /* terminated by a signal */
    CHECK(mqtt_set_firmware_update_repo_callback("acme/fork", NULL) == -1);
    system_result = -1;
    CHECK(mqtt_set_firmware_update_repo_callback("acme/fork", NULL) == -1);
    CHECK(strcmp(app_config.firmware_update_repo, "segator/wibox-media") == 0);
    CHECK(conf_repo_is(path, "segator/wibox-media"));

    /* 200 (releases not required): saved. */
    system_result = 0;
    CHECK(mqtt_set_firmware_update_repo_callback("acme/fork", NULL) == 0);
    CHECK(strcmp(app_config.firmware_update_repo, "acme/fork") == 0);
    CHECK(conf_repo_is(path, "acme/fork"));
    unlink(path);

    /* Save failure: reported, nothing changed. */
    app_config_path = "/nonexistent-dir/sip_media.conf";
    CHECK(mqtt_set_firmware_update_repo_callback("other/repo", NULL) == -1);
    CHECK(strcmp(app_config.firmware_update_repo, "acme/fork") == 0);
    app_config_path = CONFIG_FILE;
    CHECK(mqtt_set_firmware_update_repo_callback(NULL, NULL) == -1);
}

static int osd_stub_ok(void *ctx) { (void)ctx; return 0; }
static int osd_stub_show(void *ctx, const video_osd_bitmap_t *bitmap) {
    (void)ctx;
    (void)bitmap;
    return 0;
}
static void osd_stub_close(void *ctx) { (void)ctx; }

static video_osd_overlay_t osd_tick(video_osd_driver_t *driver, unsigned int offset_ms) {
    video_osd_driver_tick(driver, video_osd_now_ms() + offset_ms);
    return driver->shown;
}

/* Every line owner reaches the overlay through set_call_active_status(). */
static void test_video_osd_line_hooks(void) {
    static const unsigned char start_call[4] = {0xfb, 0x14, 0x01, 0x20};
    static const unsigned char hangup1[4] = {0xfb, 0x13, 0x01, 0x1f};
    const video_osd_backend_t backend = {
        osd_stub_ok, osd_stub_show, osd_stub_ok, osd_stub_close, NULL
    };
    video_osd_driver_t driver;
    char long_text[64];

    reset_records();
    CHECK(video_osd_setup() == 0);
    mqtt_set_int_setting_callback("video_osd_status_enabled", 1, NULL);
    CHECK(app_config.video_osd_status_enabled == 1);
    CHECK(mqtt_last_int_setting_value == 1);
    mqtt_set_int_setting_callback("video_osd_connecting_ms", 99999, NULL);
    CHECK(app_config.video_osd_connecting_ms == VIDEO_OSD_CONNECTING_MS_MAX);
    mqtt_set_int_setting_callback("video_osd_connecting_ms", 3000, NULL);
    CHECK(app_config.video_osd_connecting_ms == 3000);

    video_osd_driver_init(&driver, &backend);
    CHECK(osd_tick(&driver, 0) == VIDEO_OSD_OVERLAY_IDLE);

    /* Panel/handset START_CALL on the UART. */
    handle_uart_frame(start_call);
    CHECK(osd_tick(&driver, 0) == VIDEO_OSD_OVERLAY_CONNECTING);
    CHECK(osd_tick(&driver, 10000) == VIDEO_OSD_OVERLAY_NONE);
    handle_uart_frame(hangup1);
    CHECK(osd_tick(&driver, 0) == VIDEO_OSD_OVERLAY_IDLE);

    /* Street camera on demand opens and closes the line too. */
    reset_records();
    app_config.monitor_enabled = 1;
    app_config.monitor_max_seconds = 20;
    CHECK(request_main_camera(1, "test") == 1);
    CHECK(osd_tick(&driver, 0) == VIDEO_OSD_OVERLAY_CONNECTING);
    CHECK(request_main_camera(0, "test") == 1);
    CHECK(osd_tick(&driver, 0) == VIDEO_OSD_OVERLAY_IDLE);
    app_config.monitor_enabled = 0;

    /* Switching to the hall camera (and back) is not a line open: the
     * "connecting" text is not shown again. */
    reset_records();
    app_config.video_secondary_enabled = 1;
    app_config.video_secondary_max_ms = 5000;
    CHECK(ensure_intercom_call_open("test") == 1);
    CHECK(osd_tick(&driver, 10000) == VIDEO_OSD_OVERLAY_NONE);
    CHECK(request_secondary_camera(0, "test") == 1);
    CHECK(osd_tick(&driver, 10000) == VIDEO_OSD_OVERLAY_NONE);
    CHECK(secondary_camera_revert(current_secondary_generation(), "test") == 1);
    CHECK(osd_tick(&driver, 10000) == VIDEO_OSD_OVERLAY_NONE);
    close_intercom_call("test");
    CHECK(osd_tick(&driver, 0) == VIDEO_OSD_OVERLAY_IDLE);
    app_config.video_secondary_enabled = 0;

    /* Text entities: trimmed, validated, stored and echoed; an invalid text
     * keeps (and republishes) the previous value. */
    mqtt_set_text_setting_callback("video_osd_text_idle", "Line idle", NULL);
    CHECK(strcmp(app_config.video_osd_text_idle, "Line idle") == 0);
    CHECK(strcmp(mqtt_text_setting_last, "video_osd_text_idle=Line idle") == 0);
    mqtt_set_text_setting_callback("video_osd_text_connecting",
                                   "Starting camera\xE2\x80\xA6", NULL);
    CHECK(strcmp(app_config.video_osd_text_connecting,
                 "Starting camera\xE2\x80\xA6") == 0);
    memset(long_text, 'y', 40);
    long_text[40] = '\0';
    mqtt_set_text_setting_callback("video_osd_text_idle", long_text, NULL);
    CHECK(strcmp(app_config.video_osd_text_idle, "Line idle") == 0);
    CHECK(strcmp(mqtt_text_setting_last, "video_osd_text_idle=Line idle") == 0);
    mqtt_set_text_setting_callback("video_osd_text_idle", "bad \xFF", NULL);
    CHECK(strcmp(app_config.video_osd_text_idle, "Line idle") == 0);
    mqtt_set_text_setting_callback("video_osd_text_idle", "  Sem chamada \n", NULL);
    CHECK(strcmp(app_config.video_osd_text_idle, "Sem chamada") == 0);
    CHECK(strcmp(mqtt_text_setting_last, "video_osd_text_idle=Sem chamada") == 0);
    mqtt_set_text_setting_callback("video_osd_text_idle", NULL, NULL);
    CHECK(app_config.video_osd_text_idle[0] == '\0');
    mqtt_text_setting_last[0] = '\0';
    mqtt_set_text_setting_callback("unknown_text", "x", NULL);
    mqtt_set_text_setting_callback(NULL, "x", NULL);
    CHECK(mqtt_text_setting_last[0] == '\0');

    video_osd_driver_stop(&driver);
    mqtt_set_int_setting_callback("video_osd_status_enabled", 0, NULL);
    video_osd_teardown();
}

int main(void) {
    test_dtmf_paths();
    test_intercom_and_call_transitions();
    test_audio_ownership();
    test_uart_and_control_paths();
    test_mqtt_callbacks_and_runtime_config();
    test_sip_dispatch();
    test_sip_info_scoping_and_acl();
    test_keyframe_requests();
    test_audio_rx_source_filter();
    test_acl_auto_with_outgoing_disabled();
    test_ring_survives_sip_failure();
    test_incoming_ring_guard();
    test_door_unlock_delayed_hangup();
    test_simulated_ding_keeps_line_closed();
    test_secondary_camera_guards();
    test_secondary_camera_line_close_sends_f1_off();
    test_secondary_camera_call_flow();
    test_secondary_camera_mqtt_settings();
    test_main_camera_refusals();
    test_main_camera_timeout_and_stop();
    test_main_camera_ring_releases_bus();
    test_main_camera_sip_handover_and_f1();
    test_main_camera_line_marker();
    test_startup_line_recovery();
    test_firmware_update_repo_persist();
    test_vds_address_write_guard();
    test_backchannel_gate();
    test_rtsp_line_hold_settings();
    test_audio_silence_health();
    test_video_osd_line_hooks();
    if (call_session_ready) {
        call_session_destroy(&current_call_session);
        call_session_ready = 0;
    }
    puts("RESULT sip_media_orchestration PASS");
    return 0;
}

static int test_system(const char *command) {
    snprintf(system_last_command, sizeof(system_last_command), "%s",
             command ? command : "");
    system_count++;
    return system_result;
}

static int test_reboot(int command) {
    (void)command;
    reboot_count++;
    return 0;
}

static void test_sync(void) { sync_count++; }

pj_status_t sip_calling_init(const sip_call_config_t *call_config,
                             pjsip_endpoint *endpoint_arg,
                             pj_pool_t *pool_arg) {
    (void)call_config; (void)endpoint_arg; (void)pool_arg; return PJ_SUCCESS;
}
void sip_calling_set_callbacks(sip_call_state_callback_t state_cb,
                               sip_call_audio_callback_t audio_cb,
                               void *user_data) {
    (void)state_cb; (void)audio_cb; (void)user_data;
}
void sip_calling_set_call_timeout(int timeout_seconds) { (void)timeout_seconds; }
pj_status_t sip_calling_set_target_uri(const char *target_uri) {
    (void)target_uri; return fake_set_target_status;
}
void sip_calling_set_video_config(int port, int payload) { (void)port; (void)payload; }
void sip_calling_set_local_ip(const char *local_ip) { (void)local_ip; }
pj_status_t sip_calling_make_call(void) {
    fake_make_call_count++;
    if (fake_make_call_status == PJ_SUCCESS) fake_sip_state = SIP_CALL_STATE_CALLING;
    return fake_make_call_status;
}
pj_status_t sip_calling_terminate_call(void) {
    fake_terminate_count++; fake_sip_state = SIP_CALL_STATE_IDLE; return PJ_SUCCESS;
}
sip_call_state_t sip_calling_get_state(void) { return fake_sip_state; }
pj_bool_t sip_calling_is_call_active(void) { return fake_sip_state != SIP_CALL_STATE_IDLE; }
const sip_call_session_t *sip_calling_get_session(void) {
    return fake_sip_state == SIP_CALL_STATE_IDLE ? NULL : &fake_sip_session;
}
pj_bool_t sip_calling_check_timeout(void) { return PJ_FALSE; }
pj_bool_t sip_calling_handle_response(pjsip_rx_data *data) {
    (void)data; fake_response_handled_count++; return PJ_TRUE;
}
pj_bool_t sip_calling_request_in_dialog(pjsip_rx_data *data, pj_bool_t require_to_tag) {
    (void)data; (void)require_to_tag; return fake_in_dialog;
}
void sip_calling_set_incoming_calls_enabled(int enabled) { fake_incoming_enabled = enabled; }
pj_status_t sip_calling_handle_incoming_invite(pjsip_rx_data *data) {
    (void)data; fake_invite_count++; return fake_invite_status;
}
pj_status_t sip_calling_handle_incoming_ack(pjsip_rx_data *data) {
    (void)data; fake_ack_count++; return PJ_SUCCESS;
}
pj_status_t sip_calling_handle_incoming_bye(pjsip_rx_data *data) {
    (void)data; fake_bye_count++; return PJ_SUCCESS;
}
pj_status_t sip_calling_handle_incoming_cancel(pjsip_rx_data *data) {
    (void)data; fake_cancel_count++; return PJ_SUCCESS;
}
pj_status_t sip_calling_create_sdp_offer(pj_pool_t *pool_arg, const char *ip,
                                         int audio_port, int video_port,
                                         int payload, pj_str_t *sdp) {
    (void)pool_arg; (void)ip; (void)audio_port; (void)video_port; (void)payload; (void)sdp;
    return PJ_SUCCESS;
}
pj_status_t sip_calling_parse_sdp_answer(const char *sdp, int *audio_port,
                                         int *dtmf, int *video_port,
                                         int *video_payload) {
    (void)sdp; (void)audio_port; (void)dtmf; (void)video_port; (void)video_payload;
    return PJ_SUCCESS;
}
void sip_calling_cleanup(void) {}

int intercom_init(void) { return 0; }
int intercom_send_command(intercom_cmd_t command) {
    pthread_mutex_lock(&intercom_record_mutex);
    intercom_counts[command]++;
    if ((int)command == intercom_fail_command) {
        pthread_mutex_unlock(&intercom_record_mutex);
        return -1;
    }
    if (intercom_log_len < (int)(sizeof(intercom_log) / sizeof(intercom_log[0]))) {
        intercom_log[intercom_log_len++] = (int)command;
    }
    pthread_mutex_unlock(&intercom_record_mutex);
    return 0;
}
int intercom_send_frame(unsigned char cmd, unsigned char data) {
    if (vds_frame_count < 16) {
        vds_frames[vds_frame_count][0] = cmd;
        vds_frames[vds_frame_count][1] = data;
        vds_frame_count++;
    }
    return 0;
}
void intercom_cleanup(void) {}

int mqtt_init(const wibox_config_t *configuration, const char *ip,
              const mqtt_callbacks_t *callbacks, void *data) {
    (void)configuration; (void)ip; (void)callbacks; (void)data; return 0;
}
int mqtt_start(void) { return 0; }
void mqtt_stop(void) {}
int mqtt_is_connected(void) { return 1; }
void mqtt_publish_online(void) {}
void mqtt_publish_offline(void) {}
void mqtt_publish_discovery(void) {}
void mqtt_publish_ringing(int active) { mqtt_ring_state = active; }
void mqtt_publish_call_active(int active) { mqtt_call_state = active; }
void mqtt_publish_sip_call_active(int active) { mqtt_sip_state = active; }
void mqtt_publish_video_active(int active) { mqtt_video_state = active; }
void mqtt_publish_video_enabled(int enabled) { (void)enabled; }
void mqtt_publish_video_bitrate(int bitrate) { (void)bitrate; }
void mqtt_publish_sip_outgoing_call_enabled(int enabled) { (void)enabled; }
void mqtt_publish_hangup_on_door_unlock(int enabled) { (void)enabled; }
void mqtt_publish_outgoing_call_target(const char *target) { (void)target; }
void mqtt_publish_outgoing_call_timeout(int timeout) { (void)timeout; }
void mqtt_publish_ring_snapshot_delay(int delay) { (void)delay; }
void mqtt_publish_call_forward_enabled(int enabled) { (void)enabled; }
void mqtt_publish_vds_address(int address) { (void)address; }
void mqtt_publish_vds_write_armed(int armed) { mqtt_vds_armed_state = armed; }
void mqtt_publish_int_setting(const char *key, int value) {
    snprintf(mqtt_last_int_setting_key, sizeof(mqtt_last_int_setting_key), "%s", key);
    mqtt_last_int_setting_value = value;
}
void mqtt_publish_text_setting(const char *key, const char *value) {
    snprintf(mqtt_text_setting_last, sizeof(mqtt_text_setting_last), "%s=%s",
             key ? key : "", value ? value : "");
}
void mqtt_publish_health(int ok, const char *detail) {
    mqtt_health_state = ok;
    snprintf(mqtt_health_detail, sizeof(mqtt_health_detail), "%s", detail ? detail : "");
}
void rtsp_stream_set_backchannel_enabled(int enabled) {
    rtsp_backchannel_enabled_state = enabled;
}
void rtsp_stream_set_backchannel_gate(rtsp_stream_backchannel_gate_t gate, void *data) {
    (void)data;
    rtsp_backchannel_gate_fn = gate;
}
void mqtt_publish_rtsp_enabled(int enabled) { (void)enabled; }
void mqtt_publish_sip_allowed_peers(const char *peers) {
    snprintf(mqtt_last_allowed_peers, sizeof(mqtt_last_allowed_peers), "%s", peers ? peers : "");
}
void mqtt_publish_sip_incoming_calls_enabled(int enabled) { (void)enabled; }
void mqtt_publish_sip_incoming_requires_ring_ms(int value) { (void)value; }
void mqtt_publish_sip_incoming_block_after_hangup_ms(int value) { (void)value; }
void mqtt_publish_hangup_on_door_unlock_delay_ms(int value) { (void)value; }
void mqtt_publish_developer_simulated_ding_opens_panel(int enabled) { (void)enabled; }
void mqtt_publish_video_secondary_enabled(int enabled) {
    mqtt_secondary_enabled_state = enabled;
}
void mqtt_publish_video_secondary_max_ms(int max_ms) {
    mqtt_secondary_max_ms_state = max_ms;
}
void mqtt_publish_secondary_camera(int active, const char *reason) {
    pthread_mutex_lock(&intercom_record_mutex);
    mqtt_secondary_state = active;
    snprintf(mqtt_secondary_reason, sizeof(mqtt_secondary_reason), "%s",
             reason ? reason : "");
    pthread_mutex_unlock(&intercom_record_mutex);
}
void mqtt_publish_main_camera(int active, const char *reason) {
    pthread_mutex_lock(&intercom_record_mutex);
    mqtt_main_state = active;
    snprintf(mqtt_main_reason, sizeof(mqtt_main_reason), "%s", reason ? reason : "");
    pthread_mutex_unlock(&intercom_record_mutex);
}
void mqtt_publish_media_state(const char *state) {
    mqtt_media_state_count++;
    snprintf(mqtt_last_media_state, sizeof(mqtt_last_media_state), "%s", state ? state : "");
}
void mqtt_publish_call_id(const char *id) { (void)id; }
void mqtt_publish_call_event(const call_session_event_t *event) {
    if (event) mqtt_call_event_count++;
}
void mqtt_publish_firmware_version(void) {}
void mqtt_publish_door_unlocked_pulse(void) { mqtt_unlock_count++; }
void mqtt_publish_wifi_stats(void) {}
void mqtt_publish_snapshot_available(int available) { mqtt_snapshot_available = available; }
int mqtt_publish_snapshot_file(const char *path) { (void)path; return 0; }
void mqtt_publish_uart_event(const char *event_type, const char *alias,
                             const unsigned char *raw, size_t raw_len,
                             int param, int known) {
    (void)event_type; (void)alias; (void)raw; (void)raw_len; (void)param; (void)known;
    mqtt_uart_count++;
}
void mqtt_publish_uart_event_ex(const char *event_type, const char *alias,
                                const char *direction,
                                const unsigned char *raw, size_t raw_len,
                                int param, int known) {
    (void)event_type; (void)alias; (void)direction; (void)raw; (void)raw_len;
    (void)param; (void)known; mqtt_uart_count++;
}

int prometheus_start(int port) { (void)port; return 0; }
void prometheus_stop(void) {}
void prometheus_set_call_active(int active) { (void)active; }
void prometheus_set_sip_call_active(int active) { (void)active; }
void prometheus_set_video_active(int active) { (void)active; }
void prometheus_set_video_enabled(int enabled) { (void)enabled; }
void prometheus_set_ringing(int active) { (void)active; }
void prometheus_inc_ring(void) { prometheus_ring_count++; }
void prometheus_inc_door_unlock(void) { prometheus_unlock_count++; }
void prometheus_inc_call_started(void) { prometheus_call_count++; }
void prometheus_inc_video_started(void) {}
void prometheus_inc_uart_frame(void) { prometheus_uart_frame_count++; }
void prometheus_inc_uart_unknown_frame(void) { prometheus_uart_unknown_count++; }
void prometheus_inc_uart_alarm_report(void) {}
void prometheus_inc_uart_hangup(void) {}
void prometheus_inc_uart_stop_ring(void) {}
void prometheus_inc_uart_reset(void) {}
void prometheus_inc_uart_push_state(void) {}
void prometheus_inc_uart_f1(void) {}
void prometheus_inc_secondary_camera_switch(void) { prometheus_secondary_switch_count++; }
void prometheus_inc_secondary_camera_refused(void) { prometheus_secondary_refused_count++; }
void prometheus_inc_main_camera_request(void) { prometheus_main_request_count++; }
void prometheus_inc_main_camera_refused(void) { prometheus_main_refused_count++; }

int audio_hw_start(int gpio, int samples, int gain, int volume) {
    (void)gpio; (void)samples; (void)gain; (void)volume; audio_start_count++; return 0;
}
void audio_hw_stop(void) { audio_stop_count++; }
int audio_hw_get_frame(unsigned char *buffer, size_t size) {
    memset(buffer, 0xd5, size); return (int)size;
}
int audio_hw_send_frame(const unsigned char *buffer, size_t size) {
    (void)buffer; audio_frames_played++; return (int)size;
}
int audio_hw_frame_size(void) { return 160; }

int video_worker_run(const char *ip, int remote_port, int local_port,
                     int payload, int bitrate,
                     const video_encoder_tuning_t *tuning,
                     const char *dump, long long limit,
                     int rtsp_fd, int control_fd) {
    (void)ip; (void)remote_port; (void)local_port; (void)payload; (void)bitrate;
    (void)tuning; (void)dump; (void)limit; (void)rtsp_fd; (void)control_fd; return 0;
}
int video_snapshot_capture(const char *path, int quality) {
    (void)path; (void)quality; return 0;
}

int rtsp_stream_start(int port, const char *ip, int video,
                      const char *user, const char *password) {
    (void)port; (void)ip; (void)video; (void)user; (void)password;
    rtsp_start_count++; return 0;
}
void rtsp_stream_stop(void) { rtsp_stop_count++; }
void rtsp_stream_set_video_enabled(int enabled) { (void)enabled; }
void rtsp_stream_set_h264_profile_level_id(const char *profile_level_id) { (void)profile_level_id; }
void sip_sdp_set_h264_profile_level_id(const char *profile_level_id) { (void)profile_level_id; }
int rtsp_stream_get_video_pipe_fd(void) { return -1; }
int rtsp_stream_get_video_client_count(void) { return rtsp_video_clients; }
int rtsp_stream_get_audio_client_count(void) { return rtsp_audio_clients; }
void rtsp_stream_set_client_callback(rtsp_stream_client_callback_t callback,
                                     void *data) { (void)callback; (void)data; }
void rtsp_stream_send_audio_rtp(const unsigned char *packet, size_t size) {
    (void)packet; (void)size;
}

int hardware_watchdog_start(int enabled, const char *device,
                            int timeout, int interval) {
    (void)enabled; (void)device; (void)timeout; (void)interval; return 0;
}
void hardware_watchdog_heartbeat(void) {}
void hardware_watchdog_stop(int disarm) { (void)disarm; }

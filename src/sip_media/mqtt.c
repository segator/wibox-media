#include "mqtt.h"
#include "video_osd.h"

#include <ctype.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define MQTT_FILE "mqtt"

#ifndef WIBOX_VERSION
#define WIBOX_VERSION "dev-unknown"
#endif
#ifndef WIBOX_COMMIT
#define WIBOX_COMMIT "unknown"
#endif
#ifndef WIBOX_BUILD_TIMESTAMP
#define WIBOX_BUILD_TIMESTAMP "unknown"
#endif

typedef struct {
    int enabled;
    char host[128];
    char user[128];
    char pass[128];
    char ha_prefix[128];
    char base_topic[128];
    char device_id[128];
    char device_name[128];
    char local_ip[64];
    int video_enabled;
    int rtsp_enabled;
    int developer_mode_enabled;
    int video_bitrate_kbps;
    int vds_address;            /* last SAVE_ADDR from the MCU, -1 = unknown */
    int vds_write_armed;
    int health_ok;
    char health_detail[96];
    int sip_outgoing_call_enabled;
    int hangup_on_door_unlock;
    int video_secondary_enabled;
    int video_secondary_max_ms;
    int secondary_camera_active;
    char secondary_camera_reason[64];
    int main_camera_active;
    char main_camera_reason[64];
    char outgoing_call_target[256];
    int outgoing_call_timeout;
    int ring_snapshot_delay_ms;
    int call_forward_enabled;
    char sip_allowed_peers[256];
    int sip_incoming_calls_enabled;
    int sip_incoming_requires_ring_ms;
    int sip_incoming_block_after_hangup_ms;
    int hangup_on_door_unlock_delay_ms;
    int developer_simulated_ding_opens_panel;
    char media_state[CALL_SESSION_STATE_SIZE];
    char call_id[CALL_SESSION_ID_SIZE];
    int firmware_update_enabled;
    char firmware_update_repo[128];
    char firmware_update_version[64];
    int firmware_update_available;
    int firmware_update_installing;
    int reboot_requested;
    time_t firmware_update_last_check;
    mqtt_callbacks_t callbacks;
    void* user_data;
    pthread_t thread;
    int running;
    int connected;
    int sock;
    pthread_mutex_t io_mutex;
    unsigned short packet_id;
} mqtt_state_t;

static mqtt_state_t mqtt_state;

/*
 * Integer/boolean settings imported from cmos486/wibox-media. One table drives
 * discovery, the subscription list, /set handling and the republish on
 * connect, so a new entry cannot end up published but not subscribed.
 * Values are retained by Home Assistant and re-applied on every connect.
 */
typedef struct {
    const char* key;          /* sip_media.conf key, also the object id */
    const char* suffix;       /* state topic; command topic is suffix/set */
    const char* name;
    int is_switch;
    int min, max, step;
    const char* unit;
    const char* icon;
} mqtt_int_setting_t;

static const mqtt_int_setting_t mqtt_int_settings[] = {
    {"rtsp_intercom_line_enabled", "rtsp/intercom_line_enabled",
     "Video RTSP Viewers Open Intercom Line", 1, 0, 1, 1, "", "phone-lock"},
    {"rtsp_intercom_line_max_seconds", "rtsp/intercom_line_max_seconds",
     "Video RTSP Intercom Line Max Hold", 0, 0, 3600, 10, "s", "timer-lock-outline"},
    {"rtsp_backchannel_enabled", "rtsp/backchannel_enabled",
     "Video RTSP Audio Backchannel", 1, 0, 1, 1, "", "microphone-message"},
    {"rtsp_backchannel_requires_line", "rtsp/backchannel_requires_line",
     "Video RTSP Backchannel Requires Open Line", 1, 0, 1, 1, "", "microphone-lock"},
    {"audio_silence_recovery_enabled", "health/audio_silence_recovery",
     "Audio Silence Recovery", 1, 0, 1, 1, "", "microphone-off"},
    {"audio_silence_reboot_enabled", "health/audio_silence_reboot",
     "Audio Silence Reboot", 1, 0, 1, 1, "", "restart-alert"},
    /* Street camera on demand (camera/main/set); see docs/sip_media.md. */
    {"monitor_enabled", "camera/main/enabled",
     "Street Camera On Demand Enabled", 1, 0, 1, 1, "", "cctv"},
    {"monitor_max_seconds", "camera/main/max_seconds",
     "Street Camera On Demand Duration", 0, MONITOR_MIN_SECONDS,
     MONITOR_MAX_SECONDS, 5, "s", "timer-outline"},
    /* Video status overlay (hardware OSD band); see docs/sip_media.md. */
    {"video_osd_status_enabled", "video/osd_status_enabled",
     "Video Status Overlay", 1, 0, 1, 1, "", "subtitles-outline"},
    {"video_osd_connecting_ms", "video/osd_connecting_ms",
     "Video Status Overlay Connecting Duration", 0, 0, VIDEO_OSD_CONNECTING_MS_MAX,
     500, "ms", "timer-sand"},
};
#define MQTT_INT_SETTING_COUNT \
    ((int)(sizeof(mqtt_int_settings) / sizeof(mqtt_int_settings[0])))
static int mqtt_int_setting_values[sizeof(mqtt_int_settings) / sizeof(mqtt_int_settings[0])];

/* Text settings, same model as mqtt_int_settings (key = sip_media.conf key). */
typedef struct {
    const char* key;
    const char* suffix;
    const char* name;
    int max_chars;
    const char* icon;
} mqtt_text_setting_t;

static const mqtt_text_setting_t mqtt_text_settings[] = {
    {"video_osd_text_idle", "video/osd_text_idle",
     "Video Status Overlay Idle Text", VIDEO_OSD_TEXT_MAX_CHARS, "format-text"},
    {"video_osd_text_connecting", "video/osd_text_connecting",
     "Video Status Overlay Connecting Text", VIDEO_OSD_TEXT_MAX_CHARS, "format-text"},
};
#define MQTT_TEXT_SETTING_COUNT \
    ((int)(sizeof(mqtt_text_settings) / sizeof(mqtt_text_settings[0])))
static char mqtt_text_setting_values[sizeof(mqtt_text_settings) /
                                     sizeof(mqtt_text_settings[0])][VIDEO_OSD_TEXT_MAX_BYTES];

static int mqtt_text_setting_index(const char* key) {
    int i;

    for (i = 0; key && i < MQTT_TEXT_SETTING_COUNT; i++) {
        if (strcmp(mqtt_text_settings[i].key, key) == 0) {
            return i;
        }
    }
    return -1;
}

static void publish_int_suffix(const char* suffix, int value);

static int mqtt_int_setting_index(const char* key) {
    int i;

    for (i = 0; key && i < MQTT_INT_SETTING_COUNT; i++) {
        if (strcmp(mqtt_int_settings[i].key, key) == 0) {
            return i;
        }
    }
    return -1;
}

static void normalize_id(const char* input, char* out, size_t out_size) {
    size_t i;
    size_t pos = 0;

    if (out_size == 0) return;
    for (i = 0; input && input[i] && pos + 1 < out_size; i++) {
        unsigned char c = (unsigned char)input[i];
        if (isalnum(c)) {
            out[pos++] = (char)tolower(c);
        } else if (c == '-' || c == '_' || c == '/' || c == '.') {
            out[pos++] = '_';
        }
    }
    if (pos == 0 && out_size > 1) {
        strcpy(out, "wibox");
        return;
    }
    out[pos] = '\0';
}

static void get_hostname(char* out, size_t out_size) {
    FILE* fp;

    if (out_size == 0) return;
    out[0] = '\0';

    fp = fopen("/proc/sys/kernel/hostname", "r");
    if (fp) {
        if (fgets(out, out_size, fp)) {
            out[strcspn(out, "\r\n")] = '\0';
        }
        fclose(fp);
    }
    if (out[0] == '\0') {
        strncpy(out, "IDS79380000", out_size - 1);
        out[out_size - 1] = '\0';
    }
}

static int parse_host_port(const char* input, char* host, size_t host_size, int* port) {
    const char* colon;

    if (!input || !host || host_size == 0 || !port) {
        return -1;
    }

    *port = 1883;
    colon = strrchr(input, ':');
    if (colon && colon != input && strchr(colon + 1, ':') == NULL) {
        size_t len = (size_t)(colon - input);
        if (len >= host_size) len = host_size - 1;
        memcpy(host, input, len);
        host[len] = '\0';
        *port = atoi(colon + 1);
        if (*port <= 0) *port = 1883;
    } else {
        strncpy(host, input, host_size - 1);
        host[host_size - 1] = '\0';
    }

    return host[0] ? 0 : -1;
}

static int socket_write_all(int fd, const unsigned char* data, size_t len) {
    size_t sent = 0;

    while (sent < len) {
        ssize_t n = send(fd, data + sent, len - sent, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) return -1;
        sent += (size_t)n;
    }
    return 0;
}

static int socket_read_all(int fd, unsigned char* data, size_t len) {
    size_t got = 0;

    while (got < len) {
        ssize_t n = recv(fd, data + got, len - got, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) return -1;
        got += (size_t)n;
    }
    return 0;
}

static int mqtt_encode_remaining(unsigned char* out, size_t out_size, int len) {
    int pos = 0;

    do {
        unsigned char encoded = (unsigned char)(len % 128);
        len /= 128;
        if (len > 0) encoded |= 128;
        if ((size_t)pos >= out_size) return -1;
        out[pos++] = encoded;
    } while (len > 0);

    return pos;
}

static int mqtt_append_u16(unsigned char* buf, size_t buf_size, size_t* pos, unsigned short value) {
    if (*pos + 2 > buf_size) return -1;
    buf[(*pos)++] = (unsigned char)(value >> 8);
    buf[(*pos)++] = (unsigned char)(value & 0xff);
    return 0;
}

static int mqtt_append_bytes(unsigned char* buf, size_t buf_size, size_t* pos,
                             const unsigned char* data, size_t len) {
    if (*pos + len > buf_size) return -1;
    memcpy(buf + *pos, data, len);
    *pos += len;
    return 0;
}

static int mqtt_append_str(unsigned char* buf, size_t buf_size, size_t* pos, const char* value) {
    size_t len = value ? strlen(value) : 0;
    if (len > 65535) return -1;
    if (mqtt_append_u16(buf, buf_size, pos, (unsigned short)len) < 0) return -1;
    return mqtt_append_bytes(buf, buf_size, pos, (const unsigned char*)(value ? value : ""), len);
}

static int mqtt_send_packet(int packet_type_flags, const unsigned char* payload, size_t payload_len) {
    unsigned char header[5];
    int rem_len_size;

    if (mqtt_state.sock < 0) {
        return -1;
    }

    header[0] = (unsigned char)packet_type_flags;
    rem_len_size = mqtt_encode_remaining(header + 1, sizeof(header) - 1, (int)payload_len);
    if (rem_len_size < 0) {
        return -1;
    }

    pthread_mutex_lock(&mqtt_state.io_mutex);
    if (socket_write_all(mqtt_state.sock, header, (size_t)rem_len_size + 1) < 0 ||
        socket_write_all(mqtt_state.sock, payload, payload_len) < 0) {
        pthread_mutex_unlock(&mqtt_state.io_mutex);
        return -1;
    }
    pthread_mutex_unlock(&mqtt_state.io_mutex);
    return 0;
}

static int mqtt_tcp_connect(void) {
    char host[128];
    char port_str[16];
    int port;
    struct addrinfo hints;
    struct addrinfo* res = NULL;
    struct addrinfo* it;
    int fd = -1;

    if (parse_host_port(mqtt_state.host, host, sizeof(host), &port) < 0) {
        return -1;
    }
    snprintf(port_str, sizeof(port_str), "%d", port);

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    if (getaddrinfo(host, port_str, &hints, &res) != 0) {
        printf("%s: DNS/host lookup failed for %s:%s\n", MQTT_FILE, host, port_str);
        return -1;
    }

    for (it = res; it; it = it->ai_next) {
        fd = socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (fd < 0) continue;
        if (connect(fd, it->ai_addr, it->ai_addrlen) == 0) {
            break;
        }
        close(fd);
        fd = -1;
    }

    freeaddrinfo(res);
    if (fd < 0) {
        printf("%s: TCP connect failed to %s:%s\n", MQTT_FILE, host, port_str);
    }
    return fd;
}

static int mqtt_read_packet(unsigned char* type_flags, unsigned char* payload,
                            size_t payload_size, int* payload_len) {
    unsigned char byte;
    int multiplier = 1;
    int remaining = 0;

    if (socket_read_all(mqtt_state.sock, type_flags, 1) < 0) {
        return -1;
    }

    do {
        if (socket_read_all(mqtt_state.sock, &byte, 1) < 0) {
            return -1;
        }
        remaining += (byte & 127) * multiplier;
        multiplier *= 128;
        if (multiplier > 128 * 128 * 128) {
            return -1;
        }
    } while (byte & 128);

    if ((size_t)remaining > payload_size) {
        unsigned char tmp[128];
        int left = remaining;
        while (left > 0) {
            int chunk = left > (int)sizeof(tmp) ? (int)sizeof(tmp) : left;
            if (socket_read_all(mqtt_state.sock, tmp, (size_t)chunk) < 0) return -1;
            left -= chunk;
        }
        printf("%s: ignored oversized inbound MQTT packet type=0x%02x len=%d\n",
               MQTT_FILE, *type_flags, remaining);
        *payload_len = 0;
        return 0;
    }

    if (socket_read_all(mqtt_state.sock, payload, (size_t)remaining) < 0) {
        return -1;
    }
    *payload_len = remaining;
    return 0;
}

static const char* mqtt_connack_reason(int code) {
    switch (code) {
    case 0:
        return "accepted";
    case 1:
        return "unacceptable protocol version";
    case 2:
        return "identifier rejected";
    case 3:
        return "server unavailable";
    case 4:
        return "bad username or password";
    case 5:
        return "not authorized";
    default:
        return "unknown";
    }
}

static int mqtt_publish_bytes(const char* topic, const unsigned char* payload,
                              size_t payload_len, int retain);

static int mqtt_connect_session(void) {
    unsigned char payload[1024];
    unsigned char response[8];
    unsigned char type;
    size_t pos = 0;
    int len = 0;
    char client_id[192];
    char will_topic[256];
    unsigned char flags = 0x02; /* clean session */

    mqtt_state.sock = mqtt_tcp_connect();
    if (mqtt_state.sock < 0) {
        return -1;
    }

    snprintf(client_id, sizeof(client_id), "wibox_%s_daemon", mqtt_state.device_id);
    snprintf(will_topic, sizeof(will_topic), "%s", mqtt_state.base_topic);

    if (mqtt_state.user[0]) flags |= 0x80;
    if (mqtt_state.pass[0]) flags |= 0x40;
    flags |= 0x20; /* will retain */
    flags |= 0x04; /* will flag, QoS 0 */

    if (mqtt_append_str(payload, sizeof(payload), &pos, "MQTT") < 0 ||
        mqtt_append_bytes(payload, sizeof(payload), &pos, (const unsigned char*)"\x04", 1) < 0 ||
        mqtt_append_bytes(payload, sizeof(payload), &pos, &flags, 1) < 0 ||
        mqtt_append_u16(payload, sizeof(payload), &pos, 60) < 0 ||
        mqtt_append_str(payload, sizeof(payload), &pos, client_id) < 0 ||
        mqtt_append_str(payload, sizeof(payload), &pos, will_topic) < 0 ||
        mqtt_append_str(payload, sizeof(payload), &pos, "offline") < 0 ||
        (mqtt_state.user[0] && mqtt_append_str(payload, sizeof(payload), &pos, mqtt_state.user) < 0) ||
        (mqtt_state.pass[0] && mqtt_append_str(payload, sizeof(payload), &pos, mqtt_state.pass) < 0)) {
        close(mqtt_state.sock);
        mqtt_state.sock = -1;
        return -1;
    }

    if (mqtt_send_packet(0x10, payload, pos) < 0 ||
        mqtt_read_packet(&type, response, sizeof(response), &len) < 0) {
        printf("%s: CONNECT exchange failed\n", MQTT_FILE);
        close(mqtt_state.sock);
        mqtt_state.sock = -1;
        return -1;
    }

    if (type != 0x20 || len < 2 || response[1] != 0) {
        int code = len >= 2 ? response[1] : -1;
        printf("%s: CONNACK rejected type=0x%02x len=%d code=%d (%s)\n",
               MQTT_FILE, type, len, code, mqtt_connack_reason(code));
        close(mqtt_state.sock);
        mqtt_state.sock = -1;
        return -1;
    }

    return 0;
}

static int mqtt_publish_raw(const char* topic, const char* payload, int retain) {
    return mqtt_publish_bytes(topic, (const unsigned char*)payload,
                              payload ? strlen(payload) : 0, retain);
}

static int mqtt_publish_bytes(const char* topic, const unsigned char* payload,
                              size_t payload_len, int retain) {
    unsigned char small_packet[2300];
    unsigned char* packet = small_packet;
    size_t packet_size;
    size_t pos = 0;
    int rc;

    if (!mqtt_state.enabled || !mqtt_state.connected || !topic || !payload) {
        return -1;
    }

    packet_size = 2 + strlen(topic) + payload_len;
    if (packet_size > sizeof(small_packet)) {
        packet = malloc(packet_size);
        if (!packet) {
            return -1;
        }
    }

    if (mqtt_append_str(packet, packet_size, &pos, topic) < 0 ||
        mqtt_append_bytes(packet, packet_size, &pos, payload, payload_len) < 0) {
        if (packet != small_packet) free(packet);
        return -1;
    }

    rc = mqtt_send_packet(retain ? 0x31 : 0x30, packet, pos);
    if (packet != small_packet) free(packet);
    return rc;
}

static void topic_path(char* out, size_t out_size, const char* suffix) {
    snprintf(out, out_size, "%s/%s", mqtt_state.base_topic, suffix);
}

static void publish_suffix(const char* suffix, const char* payload, int retain) {
    char topic[256];
    if (!mqtt_state.connected) {
        return;
    }
    topic_path(topic, sizeof(topic), suffix);
    mqtt_publish_raw(topic, payload, retain);
}

static char base64_char(unsigned int v) {
    static const char table[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    return table[v & 0x3f];
}

static char* base64_encode_alloc(const unsigned char* data, size_t len, size_t* out_len) {
    size_t encoded_len;
    char* out;
    size_t i;
    size_t pos = 0;

    if (!data) {
        return NULL;
    }
    encoded_len = ((len + 2) / 3) * 4;
    out = malloc(encoded_len + 1);
    if (!out) {
        return NULL;
    }

    for (i = 0; i < len; i += 3) {
        unsigned int b0 = data[i];
        unsigned int b1 = (i + 1 < len) ? data[i + 1] : 0;
        unsigned int b2 = (i + 2 < len) ? data[i + 2] : 0;

        out[pos++] = base64_char(b0 >> 2);
        out[pos++] = base64_char(((b0 & 0x03) << 4) | (b1 >> 4));
        out[pos++] = (i + 1 < len) ? base64_char(((b1 & 0x0f) << 2) | (b2 >> 6)) : '=';
        out[pos++] = (i + 2 < len) ? base64_char(b2 & 0x3f) : '=';
    }
    out[pos] = '\0';
    if (out_len) {
        *out_len = pos;
    }
    return out;
}

int mqtt_publish_snapshot_file(const char* path) {
    FILE* fp;
    long file_size;
    unsigned char* data;
    char* encoded;
    size_t encoded_len;
    char topic[256];
    int rc;

    if (!mqtt_state.enabled || !mqtt_state.connected || !path) {
        return -1;
    }

    fp = fopen(path, "rb");
    if (!fp) {
        printf("%s: snapshot open failed for %s: %s\n", MQTT_FILE, path, strerror(errno));
        return -1;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return -1;
    }
    file_size = ftell(fp);
    if (file_size <= 0 || file_size > 1024 * 1024) {
        printf("%s: snapshot size invalid: %ld\n", MQTT_FILE, file_size);
        fclose(fp);
        return -1;
    }
    rewind(fp);

    data = malloc((size_t)file_size);
    if (!data) {
        fclose(fp);
        return -1;
    }
    if (fread(data, 1, (size_t)file_size, fp) != (size_t)file_size) {
        free(data);
        fclose(fp);
        return -1;
    }
    fclose(fp);

    encoded = base64_encode_alloc(data, (size_t)file_size, &encoded_len);
    free(data);
    if (!encoded) {
        return -1;
    }

    topic_path(topic, sizeof(topic), "snapshot/image");
    rc = mqtt_publish_bytes(topic, (const unsigned char*)encoded, encoded_len, 1);
    free(encoded);
    printf("%s: published snapshot %ld bytes as %zu base64 bytes rc=%d\n",
           MQTT_FILE, file_size, encoded_len, rc);
    return rc;
}

static void clear_retained_topic(const char* topic) {
    if (!mqtt_state.connected || !topic || !topic[0]) {
        return;
    }
    mqtt_publish_raw(topic, "", 1);
}

static void unique_id(char* out, size_t out_size, const char* suffix) {
    char norm_suffix[128];
    normalize_id(suffix, norm_suffix, sizeof(norm_suffix));
    snprintf(out, out_size, "wibox_%s_%s", mqtt_state.device_id, norm_suffix);
}

/*
 * Home Assistant sub-devices. Everyday entities stay on the main device;
 * settings and diagnostics go to child devices ("<name> SIP", "<name> Video",
 * "<name> Maintenance") linked to it with via_device. Only the device block
 * changes: unique_id, topics, names and entity_category stay the same, so
 * existing entity IDs survive. Set before publishing each discovery config.
 */
static const char* discovery_group_id;    /* NULL: main device */
static const char* discovery_group_name;

static void discovery_group(const char* id, const char* name) {
    discovery_group_id = id;
    discovery_group_name = name;
}

static void device_json(char* out, size_t out_size) {
    if (discovery_group_id) {
        snprintf(out, out_size,
                 "\"device\":{\"identifiers\":[\"wibox_%s_%s\"],\"name\":\"%s %s\","
                 "\"model\":\"WiBox 7938\",\"manufacturer\":\"Fermax\","
                 "\"suggested_area\":\"Entrance\",\"via_device\":\"wibox_%s\"}",
                 mqtt_state.device_id, discovery_group_id, mqtt_state.device_name,
                 discovery_group_name, mqtt_state.device_id);
        return;
    }
    snprintf(out, out_size,
             "\"device\":{\"identifiers\":[\"wibox_%s\"],\"name\":\"%s\","
             "\"model\":\"WiBox 7938\",\"manufacturer\":\"Fermax\","
             "\"suggested_area\":\"Entrance\",\"configuration_url\":\"http://%s\"}",
             mqtt_state.device_id, mqtt_state.device_name, mqtt_state.local_ip);
}

static void discovery_topic(char* out, size_t out_size,
                            const char* component, const char* object_id) {
    char uid[192];
    unique_id(uid, sizeof(uid), object_id);
    snprintf(out, out_size, "%s/%s/%s/config", mqtt_state.ha_prefix, component, uid);
}

static void category_json(char* out, size_t out_size, const char* entity_category) {
    out[0] = '\0';
    if (entity_category && entity_category[0]) {
        snprintf(out, out_size, "\"entity_category\":\"%s\",", entity_category);
    }
}

static void publish_sensor_config(const char* object_id, const char* name,
                                  const char* state_suffix, const char* device_class,
                                  const char* icon, const char* entity_category) {
    char topic[256];
    char state_topic[256];
    char uid[192];
    char dev[512];
    char payload[2048];
    char class_part[128] = "";
    char icon_part[128] = "";
    char category_part[64];

    discovery_topic(topic, sizeof(topic), "sensor", object_id);
    topic_path(state_topic, sizeof(state_topic), state_suffix);
    unique_id(uid, sizeof(uid), object_id);
    device_json(dev, sizeof(dev));

    if (device_class && device_class[0]) {
        snprintf(class_part, sizeof(class_part), "\"device_class\":\"%s\",", device_class);
    }
    if (icon && icon[0]) {
        snprintf(icon_part, sizeof(icon_part), "\"icon\":\"mdi:%s\",", icon);
    }
    category_json(category_part, sizeof(category_part), entity_category);

    snprintf(payload, sizeof(payload),
             "{\"name\":\"%s\",\"unique_id\":\"%s\",\"state_topic\":\"%s\","
             "\"availability_topic\":\"%s\",%s%s%s%s}",
             name, uid, state_topic, mqtt_state.base_topic, class_part, icon_part,
             category_part, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_uart_event_config(void) {
    char topic[256];
    char state_topic[256];
    char uid[192];
    char dev[512];
    char payload[3072];

    discovery_topic(topic, sizeof(topic), "event", "uart_event");
    topic_path(state_topic, sizeof(state_topic), "uart/event");
    unique_id(uid, sizeof(uid), "uart_event");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"UART Event\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"availability_topic\":\"%s\","
             "\"event_types\":[\"raw_read\",\"alarm_report\",\"cmd_reset\","
             "\"sta_to_ap\","
             "\"unlock_door\",\"start_call\",\"stop_call\",\"enable_push_state\","
             "\"disable_push_state\",\"f1_on\",\"f1_off\",\"hang_up_0\","
             "\"hang_up_1\",\"physical_handset_answered\",\"push_state_0\",\"push_state_1\","
             "\"mcu_state_0\",\"mcu_state_1\",\"cmd_down_long_1\","
             "\"cmd_down_long_2\",\"start_call_panel2\",\"save_addr\",\"raw_frame\",\"unknown_fb\"],"
             "\"entity_category\":\"diagnostic\",\"icon\":\"mdi:serial-port\",%s}",
             uid, state_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_call_event_config(void) {
    char topic[256];
    char state_topic[256];
    char uid[192];
    char dev[512];
    char payload[3072];

    discovery_topic(topic, sizeof(topic), "event", "call_event");
    topic_path(state_topic, sizeof(state_topic), "call/event");
    unique_id(uid, sizeof(uid), "call_event");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"Call Event\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"availability_topic\":\"%s\","
             "\"event_types\":[\"ringing\",\"ring_repeated\",\"ring_ignored\","
             "\"sip_calling\",\"sip_disabled\",\"sip_call_failed\","
             "\"established\",\"sip_ended\",\"sip_failed\",\"sip_cancelled\","
             "\"physical_handset_answered\",\"hang_up_0\",\"hang_up_1\","
             "\"door_opened\",\"timeout\"],"
             "\"entity_category\":\"diagnostic\",\"icon\":\"mdi:phone-log\",%s}",
             uid, state_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_number_config(const char* object_id, const char* name,
                                  const char* topic_suffix, int min, int max,
                                  int step, const char* unit, const char* icon,
                                  const char* entity_category) {
    char topic[256];
    char state_topic[256];
    char command_topic[256];
    char uid[192];
    char dev[512];
    char payload[2048];
    char unit_part[96] = "";
    char icon_part[96] = "";
    char category_part[64];

    discovery_topic(topic, sizeof(topic), "number", object_id);
    topic_path(state_topic, sizeof(state_topic), topic_suffix);
    snprintf(command_topic, sizeof(command_topic), "%s/%s/set",
             mqtt_state.base_topic, topic_suffix);
    unique_id(uid, sizeof(uid), object_id);
    device_json(dev, sizeof(dev));

    if (unit && unit[0]) {
        snprintf(unit_part, sizeof(unit_part), "\"unit_of_measurement\":\"%s\",", unit);
    }
    if (icon && icon[0]) {
        snprintf(icon_part, sizeof(icon_part), "\"icon\":\"mdi:%s\",", icon);
    }
    category_json(category_part, sizeof(category_part), entity_category);

    snprintf(payload, sizeof(payload),
             "{\"name\":\"%s\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"command_topic\":\"%s\","
             "\"min\":%d,\"max\":%d,\"step\":%d,\"mode\":\"slider\","
             "\"retain\":true,\"availability_topic\":\"%s\",%s%s%s%s}",
             name, uid, state_topic, command_topic, min, max, step,
             mqtt_state.base_topic, unit_part, icon_part, category_part, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_outgoing_call_target_config(void) {
    char topic[256];
    char state_topic[256];
    char command_topic[256];
    char availability_topic[256];
    char uid[192];
    char dev[512];
    char payload[2048];

    discovery_topic(topic, sizeof(topic), "text", "outgoing_call_target");
    topic_path(state_topic, sizeof(state_topic), "call/target_uri");
    snprintf(command_topic, sizeof(command_topic), "%s/%s/set",
             mqtt_state.base_topic, "call/target_uri");
    topic_path(availability_topic, sizeof(availability_topic), "call/outgoing_config/availability");
    unique_id(uid, sizeof(uid), "outgoing_call_target");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"SIP Outgoing Call Target\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"command_topic\":\"%s\","
             "\"mode\":\"text\",\"max\":255,\"retain\":true,"
             "\"availability_topic\":\"%s\","
             "\"entity_category\":\"config\",\"icon\":\"mdi:phone-dial\",%s}",
             uid, state_topic, command_topic, availability_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_outgoing_call_timeout_config(void) {
    char topic[256];
    char state_topic[256];
    char command_topic[256];
    char uid[192];
    char dev[512];
    char payload[2048];

    discovery_topic(topic, sizeof(topic), "number", "outgoing_call_timeout");
    topic_path(state_topic, sizeof(state_topic), "call/timeout_seconds");
    snprintf(command_topic, sizeof(command_topic), "%s/%s/set",
             mqtt_state.base_topic, "call/timeout_seconds");
    unique_id(uid, sizeof(uid), "outgoing_call_timeout");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"SIP Outgoing Call Timeout\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"command_topic\":\"%s\","
             "\"min\":10,\"max\":120,\"step\":5,\"mode\":\"slider\","
             "\"retain\":true,\"availability_topic\":\"%s\","
             ""
             "\"entity_category\":\"config\",\"unit_of_measurement\":\"s\","
             "\"icon\":\"mdi:timer-outline\",%s}",
             uid, state_topic, command_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_button_config(void) {
    char topic[256];
    char command_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "button", "open_door");
    topic_path(command_topic, sizeof(command_topic), "door/open/set");
    unique_id(uid, sizeof(uid), "open_door");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"Open Door\",\"unique_id\":\"%s\","
             "\"command_topic\":\"%s\",\"payload_press\":\"PRESS\","
             "\"availability_topic\":\"%s\",\"icon\":\"mdi:door-open\",%s}",
             uid, command_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

/*
 * Street camera on demand. Always discovered; the daemon refuses the command
 * while monitor_enabled is off. State: camera/main/state (retained).
 */
static void publish_main_camera_button_config(void) {
    char topic[256];
    char command_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "button", "main_camera");
    topic_path(command_topic, sizeof(command_topic), "camera/main/set");
    unique_id(uid, sizeof(uid), "main_camera");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"Show Street Camera\",\"unique_id\":\"%s\","
             "\"command_topic\":\"%s\",\"payload_press\":\"PRESS\","
             "\"availability_topic\":\"%s\",\"icon\":\"mdi:doorbell-video\",%s}",
             uid, command_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_f1_button_config(void) {
    char topic[256];
    char command_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "button", "f1_function");
    topic_path(command_topic, sizeof(command_topic), "f1/trigger/set");
    unique_id(uid, sizeof(uid), "f1_function");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"F1 Function\",\"unique_id\":\"%s\","
             "\"command_topic\":\"%s\",\"payload_press\":\"PRESS\","
             "\"availability_topic\":\"%s\",\"icon\":\"mdi:electric-switch\",%s}",
             uid, command_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

/*
 * Secondary (hall) camera button. Published only when the opt-in
 * video_secondary_enabled setting is on; otherwise any retained discovery
 * config from an earlier enabled run is cleared.
 */
static void publish_secondary_camera_button_config(void) {
    char topic[256];
    char command_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "button", "secondary_camera");
    if (!mqtt_state.video_secondary_enabled) {
        clear_retained_topic(topic);
        return;
    }
    topic_path(command_topic, sizeof(command_topic), "camera/secondary/set");
    unique_id(uid, sizeof(uid), "secondary_camera");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"Show Hall Camera\",\"unique_id\":\"%s\","
             "\"command_topic\":\"%s\",\"payload_press\":\"PRESS\","
             "\"availability_topic\":\"%s\",\"icon\":\"mdi:cctv\",%s}",
             uid, command_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_secondary_camera_settings_config(void) {
    char topic[256];
    char state_topic[256];
    char command_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "switch", "secondary_camera_enabled");
    topic_path(state_topic, sizeof(state_topic), "camera/secondary/enabled");
    topic_path(command_topic, sizeof(command_topic), "camera/secondary/enabled/set");
    unique_id(uid, sizeof(uid), "secondary_camera_enabled");
    device_json(dev, sizeof(dev));
    snprintf(payload, sizeof(payload),
             "{\"name\":\"Hall Camera Enabled (experimental)\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"command_topic\":\"%s\","
             "\"availability_topic\":\"%s\",\"payload_on\":\"ON\","
             "\"payload_off\":\"OFF\",\"retain\":true,\"entity_category\":\"config\","
             "\"icon\":\"mdi:cctv\",%s}",
             uid, state_topic, command_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);

    publish_number_config("secondary_camera_max_ms", "Hall Camera Duration",
                          "camera/secondary/max_ms", VIDEO_SECONDARY_MIN_MS,
                          VIDEO_SECONDARY_MAX_MS, 500, "ms", "timer-outline",
                          "config");
}

/*
 * VDS address entities. A wrong address silently stops doorbell calls, so
 * writing is deliberately two-step and never replayed: the write number and
 * the arm switch are not retained, retained commands on them are ignored,
 * and the daemon disarms on its own after a timeout or after one write.
 */
static void publish_vds_address_configs(void) {
    char topic[256];
    char state_topic[256];
    char command_topic[256];
    char uid[192];
    char dev[512];
    char payload[2048];

    /* HA rejects entity_category config on sensors, so the read-back value
     * is diagnostic while the read/arm/write controls are config. */
    publish_sensor_config("vds_address", "VDS Address", "vds/address", "",
                          "numeric", "diagnostic");

    discovery_topic(topic, sizeof(topic), "button", "vds_address_read");
    topic_path(command_topic, sizeof(command_topic), "vds/address/read/set");
    unique_id(uid, sizeof(uid), "vds_address_read");
    device_json(dev, sizeof(dev));
    snprintf(payload, sizeof(payload),
             "{\"name\":\"VDS Address Read\",\"unique_id\":\"%s\","
             "\"command_topic\":\"%s\",\"payload_press\":\"PRESS\","
             "\"availability_topic\":\"%s\",\"entity_category\":\"config\","
             "\"icon\":\"mdi:numeric\",%s}",
             uid, command_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);

    discovery_topic(topic, sizeof(topic), "switch", "vds_address_write_armed");
    topic_path(state_topic, sizeof(state_topic), "vds/address/write_armed");
    topic_path(command_topic, sizeof(command_topic), "vds/address/write_armed/set");
    unique_id(uid, sizeof(uid), "vds_address_write_armed");
    snprintf(payload, sizeof(payload),
             "{\"name\":\"VDS Address Write Armed\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"command_topic\":\"%s\","
             "\"availability_topic\":\"%s\",\"payload_on\":\"ON\","
             "\"payload_off\":\"OFF\",\"retain\":false,"
             "\"entity_category\":\"config\",\"icon\":\"mdi:shield-alert\",%s}",
             uid, state_topic, command_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);

    discovery_topic(topic, sizeof(topic), "number", "vds_address_write");
    topic_path(state_topic, sizeof(state_topic), "vds/address");
    topic_path(command_topic, sizeof(command_topic), "vds/address/write/set");
    unique_id(uid, sizeof(uid), "vds_address_write");
    snprintf(payload, sizeof(payload),
             "{\"name\":\"VDS Address Write\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"command_topic\":\"%s\","
             "\"min\":0,\"max\":249,\"step\":1,\"mode\":\"box\","
             "\"retain\":false,\"availability_topic\":\"%s\","
             "\"entity_category\":\"config\",\"icon\":\"mdi:numeric\",%s}",
             uid, state_topic, command_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_reboot_button_availability(void) {
    publish_suffix("system/reboot/availability",
                   mqtt_state.reboot_requested ? "offline" : "online", 1);
}

static void publish_reboot_button_config(void) {
    char topic[256];
    char command_topic[256];
    char availability_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "button", "reboot_device");
    topic_path(command_topic, sizeof(command_topic), "system/reboot/set");
    topic_path(availability_topic, sizeof(availability_topic),
               "system/reboot/availability");
    unique_id(uid, sizeof(uid), "reboot_device");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"Reboot Device\",\"unique_id\":\"%s\","
             "\"command_topic\":\"%s\",\"payload_press\":\"PRESS\","
             "\"availability_topic\":\"%s\",\"entity_category\":\"config\","
             "\"icon\":\"mdi:restart\",%s}",
             uid, command_topic, availability_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_developer_simulate_ding_button_config(void) {
    char topic[256];
    char command_topic[256];
    char availability_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "button", "developer_simulate_ding");
    topic_path(command_topic, sizeof(command_topic), "developer/simulate_ding/set");
    topic_path(availability_topic, sizeof(availability_topic), "developer/simulate_ding/availability");
    unique_id(uid, sizeof(uid), "developer_simulate_ding");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"Developer Simulate Ding\",\"unique_id\":\"%s\","
             "\"command_topic\":\"%s\",\"payload_press\":\"PRESS\","
             "\"availability_topic\":\"%s\","
             "\"entity_category\":\"config\",\"icon\":\"mdi:bug-play\",%s}",
             uid, command_topic, availability_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_developer_simulate_handset_answered_button_config(void) {
    char topic[256];
    char command_topic[256];
    char availability_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "button", "developer_simulate_handset_answered");
    topic_path(command_topic, sizeof(command_topic),
               "developer/simulate_handset_answered/set");
    topic_path(availability_topic, sizeof(availability_topic),
               "developer/simulate_handset_answered/availability");
    unique_id(uid, sizeof(uid), "developer_simulate_handset_answered");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"Developer Simulate Handset Answered\",\"unique_id\":\"%s\","
             "\"command_topic\":\"%s\",\"payload_press\":\"PRESS\","
             "\"availability_topic\":\"%s\","
             "\"entity_category\":\"config\",\"icon\":\"mdi:phone-in-talk\",%s}",
             uid, command_topic, availability_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_developer_mode_switch_config(void) {
    char topic[256];
    char state_topic[256];
    char command_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "switch", "developer_mode");
    topic_path(state_topic, sizeof(state_topic), "developer/mode");
    topic_path(command_topic, sizeof(command_topic), "developer/mode/set");
    unique_id(uid, sizeof(uid), "developer_mode");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"Developer Mode\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"command_topic\":\"%s\","
             "\"payload_on\":\"ON\",\"payload_off\":\"OFF\","
             "\"availability_topic\":\"%s\","
             "\"entity_category\":\"config\",\"icon\":\"mdi:developer-board\",%s}",
             uid, state_topic, command_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_snapshot_button_config(void) {
    char topic[256];
    char command_topic[256];
    char availability_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "button", "take_snapshot");
    topic_path(command_topic, sizeof(command_topic), "snapshot/take/set");
    topic_path(availability_topic, sizeof(availability_topic), "snapshot/take/availability");
    unique_id(uid, sizeof(uid), "take_snapshot");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"Take Snapshot\",\"unique_id\":\"%s\","
             "\"command_topic\":\"%s\",\"payload_press\":\"PRESS\","
             "\"availability_topic\":\"%s\",\"icon\":\"mdi:camera\",%s}",
             uid, command_topic, availability_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_snapshot_image_config(void) {
    char topic[256];
    char image_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "image", "snapshot");
    topic_path(image_topic, sizeof(image_topic), "snapshot/image");
    unique_id(uid, sizeof(uid), "snapshot");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"Snapshot\",\"unique_id\":\"%s\","
             "\"image_topic\":\"%s\",\"image_encoding\":\"b64\","
             "\"content_type\":\"image/jpeg\",\"availability_topic\":\"%s\","
             "\"icon\":\"mdi:image\",%s}",
             uid, image_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_firmware_update_button_config(void) {
    char topic[256];
    char command_topic[256];
    char availability_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "button", "firmware_update_install");
    topic_path(command_topic, sizeof(command_topic), "firmware/update/install/set");
    topic_path(availability_topic, sizeof(availability_topic), "firmware/update/install/availability");
    unique_id(uid, sizeof(uid), "firmware_update_install");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"Firmware Update Install\",\"unique_id\":\"%s\","
             "\"command_topic\":\"%s\",\"payload_press\":\"PRESS\","
             "\"availability_topic\":\"%s\","
             "\"entity_category\":\"config\",\"icon\":\"mdi:update\",%s}",
             uid, command_topic, availability_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_firmware_update_refresh_button_config(void) {
    char topic[256];
    char command_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "button", "firmware_update_refresh");
    topic_path(command_topic, sizeof(command_topic), "firmware/update/check/set");
    unique_id(uid, sizeof(uid), "firmware_update_refresh");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"Firmware Update Refresh\",\"unique_id\":\"%s\","
             "\"command_topic\":\"%s\",\"payload_press\":\"PRESS\","
             "\"availability_topic\":\"%s\","
             "\"entity_category\":\"config\",\"icon\":\"mdi:refresh\",%s}",
             uid, command_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_firmware_update_binary_sensor_config(void) {
    char topic[256];
    char state_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "binary_sensor", "firmware_update_available");
    topic_path(state_topic, sizeof(state_topic), "firmware/update/available");
    unique_id(uid, sizeof(uid), "firmware_update_available");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"Firmware Update Available\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"payload_on\":\"ON\",\"payload_off\":\"OFF\","
             "\"availability_topic\":\"%s\","
             "\"entity_category\":\"diagnostic\",\"icon\":\"mdi:update\",%s}",
             uid, state_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_firmware_update_version_config(void) {
    char topic[256];
    char state_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "sensor", "firmware_update_version");
    topic_path(state_topic, sizeof(state_topic), "firmware/update/version");
    unique_id(uid, sizeof(uid), "firmware_update_version");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"Firmware Update Version\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"availability_topic\":\"%s\","
             "\"entity_category\":\"diagnostic\",\"icon\":\"mdi:tag\",%s}",
             uid, state_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_video_switch_config(void) {
    char topic[256];
    char state_topic[256];
    char command_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "switch", "video_enabled");
    topic_path(state_topic, sizeof(state_topic), "video/enabled");
    topic_path(command_topic, sizeof(command_topic), "video/enabled/set");
    unique_id(uid, sizeof(uid), "video_enabled");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"Video Enabled\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"command_topic\":\"%s\","
             "\"availability_topic\":\"%s\",\"payload_on\":\"ON\","
             "\"payload_off\":\"OFF\",\"retain\":true,"
             "\"entity_category\":\"config\",\"icon\":\"mdi:video\",%s}",
             uid, state_topic, command_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_rtsp_switch_config(void) {
    char topic[256];
    char state_topic[256];
    char command_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "switch", "rtsp_enabled");
    topic_path(state_topic, sizeof(state_topic), "rtsp/enabled");
    topic_path(command_topic, sizeof(command_topic), "rtsp/enabled/set");
    unique_id(uid, sizeof(uid), "rtsp_enabled");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"Video RTSP Enabled\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"command_topic\":\"%s\","
             "\"availability_topic\":\"%s\",\"payload_on\":\"ON\","
             "\"payload_off\":\"OFF\",\"retain\":true,"
             "\"entity_category\":\"config\",\"icon\":\"mdi:cctv\",%s}",
             uid, state_topic, command_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_sip_outgoing_call_switch_config(void) {
    char topic[256];
    char state_topic[256];
    char command_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "switch", "sip_outgoing_call_enabled");
    topic_path(state_topic, sizeof(state_topic), "call/outgoing_enabled");
    topic_path(command_topic, sizeof(command_topic), "call/outgoing_enabled/set");
    unique_id(uid, sizeof(uid), "sip_outgoing_call_enabled");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"SIP Outgoing Call Enabled\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"command_topic\":\"%s\","
             "\"availability_topic\":\"%s\",\"payload_on\":\"ON\","
             "\"payload_off\":\"OFF\",\"retain\":true,"
             "\"entity_category\":\"config\",\"icon\":\"mdi:phone-outgoing\",%s}",
             uid, state_topic, command_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_hangup_on_door_unlock_switch_config(void) {
    char topic[256];
    char state_topic[256];
    char command_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "switch", "hangup_on_door_unlock");
    topic_path(state_topic, sizeof(state_topic), "call/hangup_on_door_unlock");
    topic_path(command_topic, sizeof(command_topic), "call/hangup_on_door_unlock/set");
    unique_id(uid, sizeof(uid), "hangup_on_door_unlock");
    device_json(dev, sizeof(dev));
    snprintf(payload, sizeof(payload),
             "{\"name\":\"Call Hang Up on Door Unlock\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"command_topic\":\"%s\","
             "\"availability_topic\":\"%s\",\"payload_on\":\"ON\","
             "\"payload_off\":\"OFF\",\"retain\":true,"
             "\"entity_category\":\"config\",\"icon\":\"mdi:phone-hangup\",%s}",
             uid, state_topic, command_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_switch_config(const char* object_id, const char* name,
                                  const char* topic_suffix, const char* icon,
                                  const char* entity_category) {
    char topic[256];
    char state_topic[256];
    char command_topic[256];
    char uid[192];
    char dev[512];
    char payload[2048];
    char category_part[64];

    discovery_topic(topic, sizeof(topic), "switch", object_id);
    topic_path(state_topic, sizeof(state_topic), topic_suffix);
    snprintf(command_topic, sizeof(command_topic), "%s/%s/set",
             mqtt_state.base_topic, topic_suffix);
    unique_id(uid, sizeof(uid), object_id);
    device_json(dev, sizeof(dev));
    category_json(category_part, sizeof(category_part), entity_category);
    snprintf(payload, sizeof(payload),
             "{\"name\":\"%s\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"command_topic\":\"%s\","
             "\"availability_topic\":\"%s\",\"payload_on\":\"ON\","
             "\"payload_off\":\"OFF\",\"retain\":true,%s\"icon\":\"mdi:%s\",%s}",
             name, uid, state_topic, command_topic, mqtt_state.base_topic,
             category_part, icon, dev);
    mqtt_publish_raw(topic, payload, 1);
}

/* Problem/OK binary sensor (cmos486/wibox-media eaab9c3). */
static void publish_health_config(void) {
    char topic[256];
    char state_topic[256];
    char uid[192];
    char dev[512];
    char payload[2048];

    discovery_topic(topic, sizeof(topic), "binary_sensor", "health");
    topic_path(state_topic, sizeof(state_topic), "health/state");
    unique_id(uid, sizeof(uid), "health");
    device_json(dev, sizeof(dev));
    snprintf(payload, sizeof(payload),
             "{\"name\":\"Health\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"payload_on\":\"PROBLEM\","
             "\"payload_off\":\"OK\",\"device_class\":\"problem\","
             "\"availability_topic\":\"%s\",\"entity_category\":\"diagnostic\","
             "\"icon\":\"mdi:heart-pulse\",%s}",
             uid, state_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_int_setting_configs(void) {
    int i;

    for (i = 0; i < MQTT_INT_SETTING_COUNT; i++) {
        const mqtt_int_setting_t* setting = &mqtt_int_settings[i];

        if (setting->is_switch) {
            publish_switch_config(setting->key, setting->name, setting->suffix,
                                  setting->icon, "config");
        } else {
            publish_number_config(setting->key, setting->name, setting->suffix,
                                  setting->min, setting->max, setting->step,
                                  setting->unit, setting->icon, "config");
        }
    }
}

static void publish_text_config(const char* object_id, const char* name,
                                const char* topic_suffix, const char* icon,
                                int max_chars, const char* entity_category) {
    char topic[256];
    char state_topic[256];
    char command_topic[256];
    char uid[192];
    char dev[512];
    char payload[2048];
    char category_part[64];

    discovery_topic(topic, sizeof(topic), "text", object_id);
    topic_path(state_topic, sizeof(state_topic), topic_suffix);
    snprintf(command_topic, sizeof(command_topic), "%s/%s/set",
             mqtt_state.base_topic, topic_suffix);
    unique_id(uid, sizeof(uid), object_id);
    device_json(dev, sizeof(dev));
    category_json(category_part, sizeof(category_part), entity_category);
    snprintf(payload, sizeof(payload),
             "{\"name\":\"%s\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"command_topic\":\"%s\","
             "\"mode\":\"text\",\"max\":%d,\"retain\":true,"
             "\"availability_topic\":\"%s\",%s\"icon\":\"mdi:%s\",%s}",
             name, uid, state_topic, command_topic, max_chars, mqtt_state.base_topic,
             category_part, icon, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_text_setting_configs(void) {
    int i;

    for (i = 0; i < MQTT_TEXT_SETTING_COUNT; i++) {
        const mqtt_text_setting_t* setting = &mqtt_text_settings[i];

        publish_text_config(setting->key, setting->name, setting->suffix,
                            setting->icon, setting->max_chars, "config");
    }
}

static void publish_call_forward_switch_config(void) {
    char topic[256];
    char state_topic[256];
    char command_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "switch", "call_forward_enabled");
    topic_path(state_topic, sizeof(state_topic), "call_forward/enabled");
    topic_path(command_topic, sizeof(command_topic), "call_forward/enabled/set");
    unique_id(uid, sizeof(uid), "call_forward_enabled");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"Call Forward Enabled\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"command_topic\":\"%s\","
             "\"availability_topic\":\"%s\",\"payload_on\":\"ON\","
             "\"payload_off\":\"OFF\","
             "\"entity_category\":\"config\",\"icon\":\"mdi:phone-forward\",%s}",
             uid, state_topic, command_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void publish_unlock_binary_sensor_config(void) {
    char topic[256];
    char state_topic[256];
    char uid[192];
    char dev[512];
    char payload[1536];

    discovery_topic(topic, sizeof(topic), "binary_sensor", "door_unlocked");
    topic_path(state_topic, sizeof(state_topic), "door/unlocked");
    unique_id(uid, sizeof(uid), "door_unlocked");
    device_json(dev, sizeof(dev));

    snprintf(payload, sizeof(payload),
             "{\"name\":\"Door Unlocked\",\"unique_id\":\"%s\","
             "\"state_topic\":\"%s\",\"payload_on\":\"ON\",\"payload_off\":\"OFF\","
             "\"availability_topic\":\"%s\",\"icon\":\"mdi:lock-open\",%s}",
             uid, state_topic, mqtt_state.base_topic, dev);
    mqtt_publish_raw(topic, payload, 1);
}

static void clear_legacy_entities(void) {
    char topic[256];

    discovery_topic(topic, sizeof(topic), "binary_sensor", "ringing");
    clear_retained_topic(topic);
    discovery_topic(topic, sizeof(topic), "binary_sensor", "call_active");
    clear_retained_topic(topic);
    discovery_topic(topic, sizeof(topic), "binary_sensor", "sip_call_active");
    clear_retained_topic(topic);
    discovery_topic(topic, sizeof(topic), "binary_sensor", "video_active");
    clear_retained_topic(topic);

    topic_path(topic, sizeof(topic), "call/active");
    clear_retained_topic(topic);
    topic_path(topic, sizeof(topic), "sip/active");
    clear_retained_topic(topic);
    topic_path(topic, sizeof(topic), "video/active");
    clear_retained_topic(topic);
    topic_path(topic, sizeof(topic), "ringing/last");
    clear_retained_topic(topic);
    discovery_topic(topic, sizeof(topic), "sensor", "last_ring");
    clear_retained_topic(topic);
    discovery_topic(topic, sizeof(topic), "sensor", "last_unlock");
    clear_retained_topic(topic);
    topic_path(topic, sizeof(topic), "door/last_unlock");
    clear_retained_topic(topic);
    discovery_topic(topic, sizeof(topic), "sensor", "snapshot_status");
    clear_retained_topic(topic);
    topic_path(topic, sizeof(topic), "snapshot/status");
    clear_retained_topic(topic);
    discovery_topic(topic, sizeof(topic), "sensor", "last_uart_event");
    clear_retained_topic(topic);
    topic_path(topic, sizeof(topic), "uart/last");
    clear_retained_topic(topic);
}

static void clear_firmware_update_entities(void) {
    char topic[256];

    discovery_topic(topic, sizeof(topic), "button", "firmware_update_install");
    clear_retained_topic(topic);
    discovery_topic(topic, sizeof(topic), "button", "firmware_update_refresh");
    clear_retained_topic(topic);
    discovery_topic(topic, sizeof(topic), "binary_sensor", "firmware_update_available");
    clear_retained_topic(topic);
    discovery_topic(topic, sizeof(topic), "sensor", "firmware_update_version");
    clear_retained_topic(topic);

    topic_path(topic, sizeof(topic), "firmware/update/install");
    clear_retained_topic(topic);
    topic_path(topic, sizeof(topic), "firmware/update/install/availability");
    clear_retained_topic(topic);
    topic_path(topic, sizeof(topic), "firmware/update/available");
    clear_retained_topic(topic);
    topic_path(topic, sizeof(topic), "firmware/update/version");
    clear_retained_topic(topic);
}

static int read_command_output(const char* command, char* output, size_t output_size) {
    FILE* fp;
    char line[256];
    size_t used = 0;

    if (!command || !output || output_size == 0) {
        return -1;
    }

    output[0] = '\0';
    fp = popen(command, "r");
    if (!fp) {
        return -1;
    }
    while (fgets(line, sizeof(line), fp)) {
        size_t len = strlen(line);
        if (used + len >= output_size) {
            len = output_size - used - 1;
        }
        if ((int)len <= 0) {
            break;
        }
        memcpy(output + used, line, len);
        used += len;
        output[used] = '\0';
        if (used + 1 >= output_size) {
            break;
        }
    }
    pclose(fp);
    return output[0] ? 0 : -1;
}

static void publish_firmware_update_install_availability(void) {
    int available = mqtt_state.firmware_update_available && !mqtt_state.firmware_update_installing;
    publish_suffix("firmware/update/install/availability", available ? "online" : "offline", 1);
}

static void firmware_update_check_and_publish(void) {
    char remote_version[64];
    char download_url[512];
    char local_version[64];
    char status[2048];
    char* line;
    char* saveptr;
    FILE* fp;

    if (!mqtt_state.firmware_update_enabled || !mqtt_state.connected) {
        return;
    }

    mqtt_state.firmware_update_last_check = time(NULL);
    local_version[0] = '\0';
    fp = fopen("/etc/wibox-release", "r");
    if (fp) {
        while (fgets(local_version, sizeof(local_version), fp)) {
            if (strncmp(local_version, "WIBOX_VERSION=", 14) == 0) {
                memmove(local_version, local_version + 14, strlen(local_version + 14) + 1);
                local_version[strcspn(local_version, "\r\n")] = '\0';
                break;
            }
            local_version[0] = '\0';
        }
        fclose(fp);
    } else {
        strncpy(local_version, WIBOX_VERSION, sizeof(local_version) - 1);
        local_version[sizeof(local_version) - 1] = '\0';
    }

    remote_version[0] = '\0';
    download_url[0] = '\0';
    if (read_command_output("/usr/bin/firmware_update --status 2>/dev/null", status, sizeof(status)) != 0) {
        printf("%s: firmware update check failed for repo %s\n", MQTT_FILE,
               mqtt_state.firmware_update_repo);
        return;
    }

    for (line = strtok_r(status, "\n", &saveptr); line; line = strtok_r(NULL, "\n", &saveptr)) {
        if (strncmp(line, "remote_version=", 15) == 0) {
            strncpy(remote_version, line + 15, sizeof(remote_version) - 1);
            remote_version[sizeof(remote_version) - 1] = '\0';
        } else if (strncmp(line, "local_version=", 14) == 0) {
            strncpy(local_version, line + 14, sizeof(local_version) - 1);
            local_version[sizeof(local_version) - 1] = '\0';
        } else if (strncmp(line, "available=", 10) == 0) {
            mqtt_state.firmware_update_available = atoi(line + 10) != 0;
        } else if (strncmp(line, "image_url=", 10) == 0) {
            strncpy(download_url, line + 10, sizeof(download_url) - 1);
            download_url[sizeof(download_url) - 1] = '\0';
        }
    }
    if (!remote_version[0]) {
        printf("%s: firmware update status missing remote version\n", MQTT_FILE);
        return;
    }

    strncpy(mqtt_state.firmware_update_version, remote_version, sizeof(mqtt_state.firmware_update_version) - 1);
    mqtt_state.firmware_update_version[sizeof(mqtt_state.firmware_update_version) - 1] = '\0';
    publish_suffix("firmware/update/version", mqtt_state.firmware_update_version, 1);
    publish_suffix("firmware/update/available", mqtt_state.firmware_update_available ? "ON" : "OFF", 1);
    publish_firmware_update_install_availability();
    printf("%s: firmware update check local=%s remote=%s available=%d url=%s\n",
           MQTT_FILE, local_version, remote_version, mqtt_state.firmware_update_available, download_url);
}

static void start_firmware_update_install(void) {
    int rc;

    if (!mqtt_state.firmware_update_enabled || !mqtt_state.connected) {
        return;
    }
    if (mqtt_state.firmware_update_installing) {
        printf("%s: firmware update install already in progress, ignoring duplicate request\n", MQTT_FILE);
        return;
    }

    mqtt_state.firmware_update_installing = 1;
    publish_firmware_update_install_availability();
    rc = system("/bin/setsid /usr/bin/firmware_update </dev/null >/tmp/firmware_update.log 2>&1 &");
    if (rc != 0) {
        printf("%s: failed to launch firmware update script rc=%d\n", MQTT_FILE, rc);
        mqtt_state.firmware_update_installing = 0;
        publish_firmware_update_install_availability();
    } else {
        printf("%s: launched detached firmware updater\n", MQTT_FILE);
    }
}

/*
 * Firmware Update Repository worker: the callback checks the repository on
 * GitHub and saves it (both may block), so it never runs on the MQTT thread.
 * firmware_repo_apply_mutex serialises workers; firmware_repo_mutex only
 * guards firmware_update_repo and is never held across the callback.
 */
static pthread_mutex_t firmware_repo_apply_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t firmware_repo_mutex = PTHREAD_MUTEX_INITIALIZER;

static void* firmware_repo_apply_thread(void* arg) {
    char* repo = (char*)arg;
    char current[sizeof(mqtt_state.firmware_update_repo)];
    int applied = 0;

    pthread_mutex_lock(&firmware_repo_apply_mutex);
    pthread_mutex_lock(&firmware_repo_mutex);
    memcpy(current, mqtt_state.firmware_update_repo, sizeof(current));
    pthread_mutex_unlock(&firmware_repo_mutex);
    if (strcmp(repo, current) == 0) {
        /* already in use: just republish */
    } else if (!mqtt_state.callbacks.set_firmware_update_repo ||
               mqtt_state.callbacks.set_firmware_update_repo(repo,
                                                             mqtt_state.user_data) != 0) {
        printf("%s: firmware update repository '%s' not accepted; keeping '%s'\n",
               MQTT_FILE, repo, current);
    } else {
        printf("%s: firmware update repository set to '%s'\n", MQTT_FILE, repo);
        applied = 1;
    }
    pthread_mutex_lock(&firmware_repo_mutex);
    if (applied) {
        snprintf(mqtt_state.firmware_update_repo, sizeof(mqtt_state.firmware_update_repo),
                 "%s", repo);
    }
    publish_suffix("firmware/update/repo", mqtt_state.firmware_update_repo, 1);
    pthread_mutex_unlock(&firmware_repo_mutex);
    pthread_mutex_unlock(&firmware_repo_apply_mutex);
    if (applied && !mqtt_state.firmware_update_installing) {
        firmware_update_check_and_publish();
    }
    free(repo);
    return NULL;
}

static int start_firmware_repo_apply(const char* repo) {
    pthread_t thread;
    char* copy = strdup(repo);

    if (!copy) {
        return -1;
    }
    if (pthread_create(&thread, NULL, firmware_repo_apply_thread, copy) != 0) {
        printf("%s: firmware update repository check could not start; keeping '%s'\n",
               MQTT_FILE, mqtt_state.firmware_update_repo);
        free(copy);
        return -1;
    }
    pthread_detach(thread);
    return 0;
}

void mqtt_publish_discovery(void) {
    if (!mqtt_state.enabled || !mqtt_state.connected) return;

    clear_legacy_entities();

    /* Main device: everyday actions and state. */
    discovery_group(NULL, NULL);
    publish_button_config();
    publish_f1_button_config();
    publish_main_camera_button_config();
    publish_secondary_camera_button_config();
    publish_snapshot_button_config();
    publish_snapshot_image_config();
    publish_sensor_config("media_state", "Media State", "media/state", "", "phone", NULL);
    publish_unlock_binary_sensor_config();
    publish_health_config();

    /* SIP: calls, forwarding and call hang-up. */
    discovery_group("sip", "SIP");
    publish_sip_outgoing_call_switch_config();
    publish_outgoing_call_target_config();
    publish_outgoing_call_timeout_config();
    publish_hangup_on_door_unlock_switch_config();
    publish_call_forward_switch_config();
    publish_text_config("sip_allowed_peers", "SIP Allowed Peers",
                        "sip/allowed_peers", "shield-account", 255, "config");
    publish_switch_config("sip_incoming_calls_enabled", "SIP Incoming Calls Enabled",
                          "sip/incoming_enabled", "phone-incoming", "config");
    publish_number_config("sip_incoming_requires_ring", "SIP Incoming Requires Ring Within",
                          "sip/incoming_requires_ring_ms", 0, 600000, 1000, "ms",
                          "bell-ring-outline", "config");
    publish_number_config("sip_incoming_block_after_hangup",
                          "SIP Incoming Blocked After Hang-up",
                          "sip/incoming_block_after_hangup_ms", 0, 60000, 1000, "ms",
                          "phone-cancel", "config");
    publish_number_config("hangup_on_door_unlock_delay",
                          "Call Hang Up Delay After Door Unlock",
                          "call/hangup_on_door_unlock_delay_ms", 0, 30000, 500, "ms",
                          "timer-sand", "config");

    /* Video: video/RTSP, backchannel, audio silence, camera settings, OSD. */
    discovery_group("video", "Video");
    publish_video_switch_config();
    publish_rtsp_switch_config();
    publish_number_config("video_bitrate", "Video Bitrate", "video/bitrate_kbps",
                          512, 4096, 256, "kbps", "video-high-definition", "config");
    publish_secondary_camera_settings_config();
    publish_number_config("ring_snapshot_delay", "Snapshot Delay After Ring",
                          "snapshot/ring_delay_ms", 0, 5000, 500, "ms", "timer-outline",
                          "config");
    publish_int_setting_configs();
    publish_text_setting_configs();

    /* Maintenance: developer, firmware, VDS, reboot and diagnostics. */
    discovery_group("maintenance", "Maintenance");
    if (mqtt_state.firmware_update_enabled) {
        publish_firmware_update_button_config();
        publish_firmware_update_refresh_button_config();
        publish_firmware_update_binary_sensor_config();
        publish_firmware_update_version_config();
    } else {
        clear_firmware_update_entities();
    }
    publish_text_config("firmware_update_repo", "Firmware Update Repository",
                        "firmware/update/repo", "source-repository",
                        (int)sizeof(mqtt_state.firmware_update_repo) - 1, "config");
    publish_reboot_button_config();
    publish_developer_mode_switch_config();
    publish_developer_simulate_ding_button_config();
    publish_developer_simulate_handset_answered_button_config();
    publish_switch_config("developer_simulated_ding_opens_panel",
                          "Developer Simulated DING Opens Panel",
                          "developer/simulated_ding_opens_panel", "phone-in-talk",
                          "config");
    publish_uart_event_config();
    publish_call_event_config();
    publish_sensor_config("call_id", "Call ID", "call/id", "", "identifier", "diagnostic");
    publish_sensor_config("firmware_version", "Firmware Version", "firmware/version", "", "tag",
                          "diagnostic");
    publish_sensor_config("firmware_commit", "Firmware Commit", "firmware/commit", "",
                          "source-commit", "diagnostic");
    publish_sensor_config("firmware_build_timestamp", "Firmware Build Timestamp",
                          "firmware/build_timestamp", "timestamp", "clock-outline",
                          "diagnostic");
    publish_sensor_config("wifi_rssi", "WiFi RSSI", "wifi/rssi", "signal_strength", "wifi",
                          "diagnostic");
    publish_vds_address_configs();
    publish_sensor_config("health_detail", "Health Detail", "health/detail",
                          "", "stethoscope", "diagnostic");
    discovery_group(NULL, NULL);
}

void mqtt_publish_online(void) {
    if (!mqtt_state.enabled || !mqtt_state.connected) return;
    mqtt_publish_raw(mqtt_state.base_topic, "online", 1);
}

void mqtt_publish_offline(void) {
    if (!mqtt_state.enabled || !mqtt_state.connected) return;
    mqtt_publish_raw(mqtt_state.base_topic, "offline", 1);
}

void mqtt_publish_ringing(int active) {
    (void)active;
}

void mqtt_publish_call_active(int active) {
    (void)active;
}

void mqtt_publish_sip_call_active(int active) {
    (void)active;
}

void mqtt_publish_video_active(int active) {
    (void)active;
}

void mqtt_publish_video_enabled(int enabled) {
    mqtt_state.video_enabled = enabled ? 1 : 0;
    publish_suffix("video/enabled", enabled ? "ON" : "OFF", 1);
}

void mqtt_publish_rtsp_enabled(int enabled) {
    mqtt_state.rtsp_enabled = enabled ? 1 : 0;
    publish_suffix("rtsp/enabled", enabled ? "ON" : "OFF", 1);
}

void mqtt_publish_vds_address(int address) {
    char value[16];

    mqtt_state.vds_address = address;
    snprintf(value, sizeof(value), "%d", address);
    publish_suffix("vds/address", value, 1);
}

void mqtt_publish_text_setting(const char* key, const char* value) {
    int idx = mqtt_text_setting_index(key);

    if (idx < 0) {
        return;
    }
    /* The reconnect replay passes the stored buffer itself; copying a string
     * onto itself with snprintf is undefined (glibc empties it). */
    if (value != mqtt_text_setting_values[idx]) {
        snprintf(mqtt_text_setting_values[idx], sizeof(mqtt_text_setting_values[idx]), "%s",
                 value ? value : "");
    }
    publish_suffix(mqtt_text_settings[idx].suffix, mqtt_text_setting_values[idx], 1);
}

void mqtt_publish_int_setting(const char* key, int value) {
    int idx = mqtt_int_setting_index(key);

    if (idx < 0) {
        return;
    }
    mqtt_int_setting_values[idx] = value;
    if (mqtt_int_settings[idx].is_switch) {
        publish_suffix(mqtt_int_settings[idx].suffix, value ? "ON" : "OFF", 1);
    } else {
        publish_int_suffix(mqtt_int_settings[idx].suffix, value);
    }
}

void mqtt_publish_health(int ok, const char* detail) {
    snprintf(mqtt_state.health_detail, sizeof(mqtt_state.health_detail), "%s",
             detail ? detail : "");
    mqtt_state.health_ok = ok ? 1 : 0;
    publish_suffix("health/state", ok ? "OK" : "PROBLEM", 1);
    publish_suffix("health/detail", mqtt_state.health_detail, 1);
}

void mqtt_publish_vds_write_armed(int armed) {
    mqtt_state.vds_write_armed = armed ? 1 : 0;
    publish_suffix("vds/address/write_armed", armed ? "ON" : "OFF", 1);
}

void mqtt_publish_video_bitrate(int bitrate_kbps) {
    char value[32];
    mqtt_state.video_bitrate_kbps = bitrate_kbps;
    snprintf(value, sizeof(value), "%d", bitrate_kbps);
    publish_suffix("video/bitrate_kbps", value, 1);
}

void mqtt_publish_sip_outgoing_call_enabled(int enabled) {
    mqtt_state.sip_outgoing_call_enabled = enabled ? 1 : 0;
    publish_suffix("call/outgoing_enabled",
                   mqtt_state.sip_outgoing_call_enabled ? "ON" : "OFF", 1);
    publish_suffix("call/outgoing_config/availability",
                   mqtt_state.sip_outgoing_call_enabled ? "online" : "offline", 1);
}

void mqtt_publish_hangup_on_door_unlock(int enabled) {
    mqtt_state.hangup_on_door_unlock = enabled ? 1 : 0;
    publish_suffix("call/hangup_on_door_unlock",
                   mqtt_state.hangup_on_door_unlock ? "ON" : "OFF", 1);
}

void mqtt_publish_secondary_camera(int active, const char* reason) {
    char safe_reason[sizeof(mqtt_state.secondary_camera_reason)];

    /* Copy first: callers may pass mqtt_state.secondary_camera_reason itself. */
    snprintf(safe_reason, sizeof(safe_reason), "%s",
             reason && reason[0] ? reason : (active ? "active" : "idle"));
    mqtt_state.secondary_camera_active = active ? 1 : 0;
    memcpy(mqtt_state.secondary_camera_reason, safe_reason, sizeof(safe_reason));
    publish_suffix("camera/secondary",
                   mqtt_state.secondary_camera_active ? "ON" : "OFF", 1);
    publish_suffix("camera/secondary/reason",
                   mqtt_state.secondary_camera_reason, 1);
}

void mqtt_publish_main_camera(int active, const char* reason) {
    char safe_reason[sizeof(mqtt_state.main_camera_reason)];

    snprintf(safe_reason, sizeof(safe_reason), "%s",
             reason && reason[0] ? reason : (active ? "active" : "idle"));
    mqtt_state.main_camera_active = active ? 1 : 0;
    memcpy(mqtt_state.main_camera_reason, safe_reason, sizeof(safe_reason));
    publish_suffix("camera/main/state",
                   mqtt_state.main_camera_active ? "ON" : "OFF", 1);
    publish_suffix("camera/main/reason", mqtt_state.main_camera_reason, 1);
}

void mqtt_publish_video_secondary_enabled(int enabled) {
    int changed = mqtt_state.video_secondary_enabled != (enabled ? 1 : 0);

    mqtt_state.video_secondary_enabled = enabled ? 1 : 0;
    publish_suffix("camera/secondary/enabled",
                   mqtt_state.video_secondary_enabled ? "ON" : "OFF", 1);
    if (changed && mqtt_state.enabled && mqtt_state.connected) {
        /* Show or remove the "Show Hall Camera" button immediately. */
        publish_secondary_camera_button_config();
    }
}

void mqtt_publish_video_secondary_max_ms(int max_ms) {
    char value[32];

    mqtt_state.video_secondary_max_ms = config_clamp_video_secondary_max_ms(max_ms);
    snprintf(value, sizeof(value), "%d", mqtt_state.video_secondary_max_ms);
    publish_suffix("camera/secondary/max_ms", value, 1);
}

void mqtt_publish_outgoing_call_target(const char* target_uri) {
    const char* value = target_uri ? target_uri : "";

    if (value != mqtt_state.outgoing_call_target) { /* re-publish passes its own buffer */
        strncpy(mqtt_state.outgoing_call_target, value,
                sizeof(mqtt_state.outgoing_call_target) - 1);
    }
    mqtt_state.outgoing_call_target[sizeof(mqtt_state.outgoing_call_target) - 1] = '\0';
    publish_suffix("call/target_uri", mqtt_state.outgoing_call_target, 1);
}

void mqtt_publish_outgoing_call_timeout(int timeout_seconds) {
    char value[32];
    mqtt_state.outgoing_call_timeout = timeout_seconds;
    snprintf(value, sizeof(value), "%d", timeout_seconds);
    publish_suffix("call/timeout_seconds", value, 1);
}

void mqtt_publish_ring_snapshot_delay(int delay_ms) {
    char value[32];
    mqtt_state.ring_snapshot_delay_ms = delay_ms;
    snprintf(value, sizeof(value), "%d", delay_ms);
    publish_suffix("snapshot/ring_delay_ms", value, 1);
}

void mqtt_publish_call_forward_enabled(int enabled) {
    mqtt_state.call_forward_enabled = enabled ? 1 : 0;
    publish_suffix("call_forward/enabled", enabled ? "ON" : "OFF", 1);
}

void mqtt_publish_sip_allowed_peers(const char* peers) {
    snprintf(mqtt_state.sip_allowed_peers, sizeof(mqtt_state.sip_allowed_peers), "%s",
             peers && peers[0] ? peers : "auto");
    publish_suffix("sip/allowed_peers", mqtt_state.sip_allowed_peers, 1);
}

void mqtt_publish_sip_incoming_calls_enabled(int enabled) {
    mqtt_state.sip_incoming_calls_enabled = enabled ? 1 : 0;
    publish_suffix("sip/incoming_enabled", enabled ? "ON" : "OFF", 1);
}

static void publish_int_suffix(const char* suffix, int value) {
    char text[32];
    snprintf(text, sizeof(text), "%d", value);
    publish_suffix(suffix, text, 1);
}

void mqtt_publish_sip_incoming_requires_ring_ms(int value_ms) {
    mqtt_state.sip_incoming_requires_ring_ms = value_ms;
    publish_int_suffix("sip/incoming_requires_ring_ms", value_ms);
}

void mqtt_publish_sip_incoming_block_after_hangup_ms(int value_ms) {
    mqtt_state.sip_incoming_block_after_hangup_ms = value_ms;
    publish_int_suffix("sip/incoming_block_after_hangup_ms", value_ms);
}

void mqtt_publish_hangup_on_door_unlock_delay_ms(int value_ms) {
    mqtt_state.hangup_on_door_unlock_delay_ms = value_ms;
    publish_int_suffix("call/hangup_on_door_unlock_delay_ms", value_ms);
}

void mqtt_publish_developer_simulated_ding_opens_panel(int enabled) {
    mqtt_state.developer_simulated_ding_opens_panel = enabled ? 1 : 0;
    publish_suffix("developer/simulated_ding_opens_panel", enabled ? "ON" : "OFF", 1);
}

static void mqtt_publish_developer_mode(int enabled) {
    mqtt_state.developer_mode_enabled = enabled ? 1 : 0;
    publish_suffix("developer/mode",
                   mqtt_state.developer_mode_enabled ? "ON" : "OFF", 1);
    publish_suffix("developer/simulate_ding/availability",
                   mqtt_state.developer_mode_enabled ? "online" : "offline", 1);
    publish_suffix("developer/simulate_handset_answered/availability",
                   mqtt_state.developer_mode_enabled ? "online" : "offline", 1);
}

void mqtt_publish_media_state(const char* state) {
    const char* safe_state = state && state[0] ? state : "unknown";
    snprintf(mqtt_state.media_state, sizeof(mqtt_state.media_state), "%s", safe_state);
    publish_suffix("media/state", mqtt_state.media_state, 1);
}

void mqtt_publish_call_id(const char* call_id) {
    const char* safe_call_id = call_id && call_id[0] ? call_id : "none";
    snprintf(mqtt_state.call_id, sizeof(mqtt_state.call_id), "%s", safe_call_id);
    publish_suffix("call/id", mqtt_state.call_id, 1);
}

void mqtt_publish_firmware_version(void) {
    publish_suffix("firmware/version", WIBOX_VERSION, 1);
    publish_suffix("firmware/commit", WIBOX_COMMIT, 1);
    publish_suffix("firmware/build_timestamp", WIBOX_BUILD_TIMESTAMP, 1);
}

void mqtt_publish_door_unlocked_pulse(void) {
    publish_suffix("door/unlocked", "ON", 1);
    sleep(1);
    publish_suffix("door/unlocked", "OFF", 1);
}

void mqtt_publish_wifi_stats(void) {
    FILE* fp;
    char line[128];
    char rssi[32] = "";

    fp = popen("/usr/sbin/wpa_cli -i wlan0 signal_poll 2>/dev/null", "r");
    if (!fp) {
        fp = popen("wpa_cli -i wlan0 signal_poll 2>/dev/null", "r");
    }
    if (!fp) {
        return;
    }
    while (fgets(line, sizeof(line), fp)) {
        if (strncmp(line, "RSSI=", 5) == 0) {
            strncpy(rssi, line + 5, sizeof(rssi) - 1);
            rssi[strcspn(rssi, "\r\n")] = '\0';
            break;
        }
    }
    pclose(fp);

    if (rssi[0]) {
        publish_suffix("wifi/rssi", rssi, 1);
    }
}

void mqtt_publish_snapshot_available(int available) {
    publish_suffix("snapshot/take/availability", available ? "online" : "offline", 1);
}

static void bytes_to_hex(const unsigned char* data, size_t len, char* out, size_t out_size) {
    static const char hex[] = "0123456789ABCDEF";
    size_t i;
    size_t pos = 0;

    if (!out || out_size == 0) {
        return;
    }
    out[0] = '\0';
    if (!data) {
        return;
    }

    for (i = 0; i < len && pos + 4 < out_size; i++) {
        if (i > 0) {
            out[pos++] = ' ';
        }
        out[pos++] = hex[(data[i] >> 4) & 0x0f];
        out[pos++] = hex[data[i] & 0x0f];
    }
    out[pos] = '\0';
}

void mqtt_publish_uart_event(const char* event_type, const char* alias,
                             const unsigned char* raw, size_t raw_len,
                             int param, int known) {
    mqtt_publish_uart_event_ex(event_type, alias, "in", raw, raw_len, param, known);
}

void mqtt_publish_uart_event_ex(const char* event_type, const char* alias,
                                const char* direction,
                                const unsigned char* raw, size_t raw_len,
                                int param, int known) {
    char event_topic[256];
    char raw_hex[256];
    char payload[768];
    const char* safe_event_type = event_type && event_type[0] ? event_type : "unknown_fb";
    const char* safe_alias = alias && alias[0] ? alias : "UNKNOWN";
    const char* safe_direction = direction && direction[0] ? direction : "in";

    if (!mqtt_state.enabled || !mqtt_state.connected || !raw || raw_len == 0) {
        return;
    }

    bytes_to_hex(raw, raw_len, raw_hex, sizeof(raw_hex));
    snprintf(payload, sizeof(payload),
             "{\"event_type\":\"%s\",\"alias\":\"%s\",\"raw\":\"%s\","
             "\"direction\":\"%s\",\"param\":%d,\"known\":%s,\"ts\":%ld}",
             safe_event_type, safe_alias, raw_hex, safe_direction, param,
             known ? "true" : "false", (long)time(NULL));

    topic_path(event_topic, sizeof(event_topic), "uart/event");
    mqtt_publish_raw(event_topic, payload, 0);
}

void mqtt_publish_call_event(const call_session_event_t* event) {
    char event_topic[256];
    char payload[1024];

    if (!mqtt_state.enabled || !mqtt_state.connected || !event) {
        return;
    }

    snprintf(payload, sizeof(payload),
             "{\"event_type\":\"%s\",\"call_id\":\"%s\","
             "\"sequence\":%u,\"source\":\"%s\",\"route\":\"%s\","
             "\"media_state\":\"%s\",\"reason\":\"%s\","
             "\"terminal\":%s,\"started_at\":%ld,\"ts\":%ld}",
             event->event_type, event->call_id, event->sequence,
             event->source, event->route, event->media_state, event->reason,
             event->terminal ? "true" : "false",
             (long)event->started_at, (long)event->timestamp);
    topic_path(event_topic, sizeof(event_topic), "call/event");
    mqtt_publish_raw(event_topic, payload, 0);
}

static int payload_is_on(const char* payload) {
    return payload &&
        (strcasecmp(payload, "ON") == 0 ||
         strcasecmp(payload, "PRESS") == 0 ||
         strcasecmp(payload, "OPEN") == 0 ||
         strcmp(payload, "1") == 0);
}

static int payload_is_off(const char* payload) {
    return payload &&
        (strcasecmp(payload, "OFF") == 0 ||
         strcasecmp(payload, "0") == 0);
}

static int parse_int_payload(const char* payload, int* value) {
    char* end;
    long parsed;

    if (!payload || !value) {
        return -1;
    }
    errno = 0;
    parsed = strtol(payload, &end, 10);
    while (end && *end && isspace((unsigned char)*end)) end++;
    if (errno != 0 || !end || *end != '\0' || parsed < -2147483647L || parsed > 2147483647L) {
        return -1;
    }
    *value = (int)parsed;
    return 0;
}

static void log_ignored_retained_command(const char* topic) {
    printf("%s: ignored retained command topic=%s\n", MQTT_FILE, topic ? topic : "");
}

static void handle_mqtt_message(const char* topic, const char* payload, int retain) {
    char expected[256];
    int int_value;

    if (!topic || !payload) return;

    if (strcmp(topic, mqtt_state.base_topic) == 0) {
        if (strcasecmp(payload, "CONFIG") == 0 || strcasecmp(payload, "INIT") == 0) {
            printf("%s: config request received\n", MQTT_FILE);
            mqtt_publish_discovery();
            mqtt_publish_online();
            mqtt_publish_firmware_version();
            if (mqtt_state.firmware_update_enabled) {
                firmware_update_check_and_publish();
            }
        }
        return;
    }

    topic_path(expected, sizeof(expected), "door/open/set");
    if (strcmp(topic, expected) == 0) {
        if (retain) {
            log_ignored_retained_command(topic);
            return;
        }
        if (payload_is_on(payload) && mqtt_state.callbacks.open_door) {
            printf("%s: open door command received\n", MQTT_FILE);
            mqtt_state.callbacks.open_door(mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "f1/trigger/set");
    if (strcmp(topic, expected) == 0) {
        if (retain) {
            log_ignored_retained_command(topic);
            return;
        }
        if (payload_is_on(payload) && mqtt_state.callbacks.trigger_f1) {
            printf("%s: F1 function command received\n", MQTT_FILE);
            mqtt_state.callbacks.trigger_f1(mqtt_state.user_data);
        }
        return;
    }

    /* Secondary camera settings: retained (replayed) like other settings. */
    topic_path(expected, sizeof(expected), "camera/secondary/enabled/set");
    if (strcmp(topic, expected) == 0) {
        if (payload_is_on(payload) && mqtt_state.callbacks.set_video_secondary_enabled) {
            mqtt_state.callbacks.set_video_secondary_enabled(1, mqtt_state.user_data);
        } else if (payload_is_off(payload) &&
                   mqtt_state.callbacks.set_video_secondary_enabled) {
            mqtt_state.callbacks.set_video_secondary_enabled(0, mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "camera/secondary/max_ms/set");
    if (strcmp(topic, expected) == 0) {
        if (parse_int_payload(payload, &int_value) == 0 &&
            mqtt_state.callbacks.set_video_secondary_max_ms) {
            mqtt_state.callbacks.set_video_secondary_max_ms(int_value, mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "camera/secondary/set");
    if (strcmp(topic, expected) == 0) {
        /*
         * Never act on a retained command: a stale retained PRESS would
         * otherwise switch the building line every time the daemon reconnects.
         * Payload: ON/PRESS/1 = configured maximum, or a duration in ms.
         */
        if (retain) {
            log_ignored_retained_command(topic);
            return;
        }
        if (!mqtt_state.callbacks.request_secondary_camera) {
            return;
        }
        if (payload_is_on(payload)) {
            printf("%s: secondary camera command received\n", MQTT_FILE);
            mqtt_state.callbacks.request_secondary_camera(0, mqtt_state.user_data);
        } else if (parse_int_payload(payload, &int_value) == 0 && int_value > 0) {
            printf("%s: secondary camera command received duration_ms=%d\n",
                   MQTT_FILE, int_value);
            mqtt_state.callbacks.request_secondary_camera(int_value,
                                                          mqtt_state.user_data);
        } else {
            printf("%s: ignored invalid secondary camera payload\n", MQTT_FILE);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "camera/main/set");
    if (strcmp(topic, expected) == 0) {
        /* Never act on a retained command: it would open the shared bus on
         * every reconnect. ON/PRESS/1 = show, OFF/0 = stop early. */
        if (retain) {
            log_ignored_retained_command(topic);
            return;
        }
        if (!mqtt_state.callbacks.request_main_camera) {
            return;
        }
        if (payload_is_on(payload)) {
            printf("%s: street camera command received\n", MQTT_FILE);
            mqtt_state.callbacks.request_main_camera(1, mqtt_state.user_data);
        } else if (payload_is_off(payload)) {
            printf("%s: street camera stop command received\n", MQTT_FILE);
            mqtt_state.callbacks.request_main_camera(0, mqtt_state.user_data);
        } else {
            printf("%s: ignored invalid street camera payload\n", MQTT_FILE);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "developer/simulate_ding/set");
    if (strcmp(topic, expected) == 0) {
        if (retain) {
            log_ignored_retained_command(topic);
            return;
        }
        if (!mqtt_state.developer_mode_enabled) {
            printf("%s: developer simulate ding ignored - developer mode is OFF\n",
                   MQTT_FILE);
            return;
        }
        if (payload_is_on(payload) && mqtt_state.callbacks.simulate_ding) {
            printf("%s: developer simulate ding command received\n", MQTT_FILE);
            mqtt_state.callbacks.simulate_ding(mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "developer/simulate_handset_answered/set");
    if (strcmp(topic, expected) == 0) {
        if (retain) {
            log_ignored_retained_command(topic);
            return;
        }
        if (!mqtt_state.developer_mode_enabled) {
            printf("%s: developer simulate handset answered ignored - developer mode is OFF\n",
                   MQTT_FILE);
            return;
        }
        if (payload_is_on(payload) && mqtt_state.callbacks.simulate_handset_answered) {
            printf("%s: developer simulate handset answered command received\n", MQTT_FILE);
            mqtt_state.callbacks.simulate_handset_answered(mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "developer/mode/set");
    if (strcmp(topic, expected) == 0) {
        if (retain) {
            log_ignored_retained_command(topic);
            return;
        }
        if (payload_is_on(payload)) {
            mqtt_publish_developer_mode(1);
        } else if (payload_is_off(payload)) {
            mqtt_publish_developer_mode(0);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "snapshot/take/set");
    if (strcmp(topic, expected) == 0) {
        if (retain) {
            log_ignored_retained_command(topic);
            return;
        }
        if (payload_is_on(payload) && mqtt_state.callbacks.take_snapshot) {
            printf("%s: take snapshot command received\n", MQTT_FILE);
            mqtt_state.callbacks.take_snapshot(mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "system/reboot/set");
    if (strcmp(topic, expected) == 0) {
        if (retain) {
            log_ignored_retained_command(topic);
            return;
        }
        if (!payload_is_on(payload)) {
            return;
        }
        if (mqtt_state.reboot_requested) {
            printf("%s: reboot already requested, ignoring duplicate request\n", MQTT_FILE);
            return;
        }
        if (!mqtt_state.callbacks.reboot_device) {
            printf("%s: reboot requested but no device reboot callback is configured\n",
                   MQTT_FILE);
            return;
        }

        mqtt_state.reboot_requested = 1;
        publish_reboot_button_availability();
        printf("%s: device reboot requested\n", MQTT_FILE);
        mqtt_state.callbacks.reboot_device(mqtt_state.user_data);
        return;
    }

    topic_path(expected, sizeof(expected), "video/enabled/set");
    if (strcmp(topic, expected) == 0) {
        if (payload_is_on(payload) && mqtt_state.callbacks.set_video_enabled) {
            mqtt_state.callbacks.set_video_enabled(1, mqtt_state.user_data);
        } else if (payload_is_off(payload) && mqtt_state.callbacks.set_video_enabled) {
            mqtt_state.callbacks.set_video_enabled(0, mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "rtsp/enabled/set");
    if (strcmp(topic, expected) == 0) {
        if (payload_is_on(payload) && mqtt_state.callbacks.set_rtsp_enabled) {
            mqtt_state.callbacks.set_rtsp_enabled(1, mqtt_state.user_data);
        } else if (payload_is_off(payload) && mqtt_state.callbacks.set_rtsp_enabled) {
            mqtt_state.callbacks.set_rtsp_enabled(0, mqtt_state.user_data);
        }
        return;
    }

    {
        int i;

        for (i = 0; i < MQTT_INT_SETTING_COUNT; i++) {
            const mqtt_int_setting_t* setting = &mqtt_int_settings[i];
            int value;

            topic_path(expected, sizeof(expected), setting->suffix);
            strncat(expected, "/set", sizeof(expected) - strlen(expected) - 1);
            if (strcmp(topic, expected) != 0) {
                continue;
            }
            if (setting->is_switch) {
                if (payload_is_on(payload)) {
                    value = 1;
                } else if (payload_is_off(payload)) {
                    value = 0;
                } else {
                    return;
                }
            } else if (parse_int_payload(payload, &value) != 0) {
                return;
            }
            if (mqtt_state.callbacks.set_int_setting) {
                mqtt_state.callbacks.set_int_setting(setting->key, value,
                                                     mqtt_state.user_data);
            }
            return;
        }
    }

    {
        int i;

        for (i = 0; i < MQTT_TEXT_SETTING_COUNT; i++) {
            topic_path(expected, sizeof(expected), mqtt_text_settings[i].suffix);
            strncat(expected, "/set", sizeof(expected) - strlen(expected) - 1);
            if (strcmp(topic, expected) != 0) {
                continue;
            }
            if (mqtt_state.callbacks.set_text_setting) {
                mqtt_state.callbacks.set_text_setting(mqtt_text_settings[i].key, payload,
                                                      mqtt_state.user_data);
            }
            return;
        }
    }

    /* VDS address: never act on a retained (replayed) command. */
    topic_path(expected, sizeof(expected), "vds/address/write/set");
    if (strcmp(topic, expected) == 0) {
        if (retain) {
            log_ignored_retained_command(topic);
            return;
        }
        if (parse_int_payload(payload, &int_value) == 0 &&
            mqtt_state.callbacks.set_vds_address) {
            mqtt_state.callbacks.set_vds_address(int_value, mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "vds/address/write_armed/set");
    if (strcmp(topic, expected) == 0) {
        if (retain) {
            log_ignored_retained_command(topic);
            return;
        }
        if (mqtt_state.callbacks.set_vds_write_armed) {
            if (payload_is_on(payload)) {
                mqtt_state.callbacks.set_vds_write_armed(1, mqtt_state.user_data);
            } else if (payload_is_off(payload)) {
                mqtt_state.callbacks.set_vds_write_armed(0, mqtt_state.user_data);
            }
        }
        return;
    }

    topic_path(expected, sizeof(expected), "vds/address/read/set");
    if (strcmp(topic, expected) == 0) {
        if (retain) {
            log_ignored_retained_command(topic);
            return;
        }
        if (payload_is_on(payload) && mqtt_state.callbacks.read_vds_address) {
            mqtt_state.callbacks.read_vds_address(mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "video/bitrate_kbps/set");
    if (strcmp(topic, expected) == 0) {
        if (parse_int_payload(payload, &int_value) == 0 &&
            mqtt_state.callbacks.set_video_bitrate) {
            mqtt_state.callbacks.set_video_bitrate(int_value, mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "call/outgoing_enabled/set");
    if (strcmp(topic, expected) == 0) {
        if (payload_is_on(payload) && mqtt_state.callbacks.set_sip_outgoing_call_enabled) {
            mqtt_state.callbacks.set_sip_outgoing_call_enabled(1, mqtt_state.user_data);
        } else if (payload_is_off(payload) && mqtt_state.callbacks.set_sip_outgoing_call_enabled) {
            mqtt_state.callbacks.set_sip_outgoing_call_enabled(0, mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "call/hangup_on_door_unlock/set");
    if (strcmp(topic, expected) == 0) {
        if (payload_is_on(payload) && mqtt_state.callbacks.set_hangup_on_door_unlock) {
            mqtt_state.callbacks.set_hangup_on_door_unlock(1, mqtt_state.user_data);
        } else if (payload_is_off(payload) && mqtt_state.callbacks.set_hangup_on_door_unlock) {
            mqtt_state.callbacks.set_hangup_on_door_unlock(0, mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "call/target_uri/set");
    if (strcmp(topic, expected) == 0) {
        if (mqtt_state.callbacks.set_outgoing_call_target) {
            mqtt_state.callbacks.set_outgoing_call_target(payload, mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "call/timeout_seconds/set");
    if (strcmp(topic, expected) == 0) {
        if (parse_int_payload(payload, &int_value) == 0 &&
            mqtt_state.callbacks.set_outgoing_call_timeout) {
            mqtt_state.callbacks.set_outgoing_call_timeout(int_value, mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "snapshot/ring_delay_ms/set");
    if (strcmp(topic, expected) == 0) {
        if (parse_int_payload(payload, &int_value) == 0 &&
            mqtt_state.callbacks.set_ring_snapshot_delay) {
            mqtt_state.callbacks.set_ring_snapshot_delay(int_value, mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "call_forward/enabled/set");
    if (strcmp(topic, expected) == 0) {
        if (payload_is_on(payload) && mqtt_state.callbacks.set_call_forward_enabled) {
            mqtt_state.callbacks.set_call_forward_enabled(1, mqtt_state.user_data);
        } else if (payload_is_off(payload) && mqtt_state.callbacks.set_call_forward_enabled) {
            mqtt_state.callbacks.set_call_forward_enabled(0, mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "sip/allowed_peers/set");
    if (strcmp(topic, expected) == 0) {
        if (mqtt_state.callbacks.set_sip_allowed_peers) {
            mqtt_state.callbacks.set_sip_allowed_peers(payload, mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "sip/incoming_enabled/set");
    if (strcmp(topic, expected) == 0) {
        if (payload_is_on(payload) && mqtt_state.callbacks.set_sip_incoming_calls_enabled) {
            mqtt_state.callbacks.set_sip_incoming_calls_enabled(1, mqtt_state.user_data);
        } else if (payload_is_off(payload) && mqtt_state.callbacks.set_sip_incoming_calls_enabled) {
            mqtt_state.callbacks.set_sip_incoming_calls_enabled(0, mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "sip/incoming_requires_ring_ms/set");
    if (strcmp(topic, expected) == 0) {
        if (parse_int_payload(payload, &int_value) == 0 &&
            mqtt_state.callbacks.set_sip_incoming_requires_ring_ms) {
            mqtt_state.callbacks.set_sip_incoming_requires_ring_ms(int_value,
                                                                   mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "sip/incoming_block_after_hangup_ms/set");
    if (strcmp(topic, expected) == 0) {
        if (parse_int_payload(payload, &int_value) == 0 &&
            mqtt_state.callbacks.set_sip_incoming_block_after_hangup_ms) {
            mqtt_state.callbacks.set_sip_incoming_block_after_hangup_ms(int_value,
                                                                        mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "call/hangup_on_door_unlock_delay_ms/set");
    if (strcmp(topic, expected) == 0) {
        if (parse_int_payload(payload, &int_value) == 0 &&
            mqtt_state.callbacks.set_hangup_on_door_unlock_delay_ms) {
            mqtt_state.callbacks.set_hangup_on_door_unlock_delay_ms(int_value,
                                                                    mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "developer/simulated_ding_opens_panel/set");
    if (strcmp(topic, expected) == 0) {
        if (payload_is_on(payload) &&
            mqtt_state.callbacks.set_developer_simulated_ding_opens_panel) {
            mqtt_state.callbacks.set_developer_simulated_ding_opens_panel(1, mqtt_state.user_data);
        } else if (payload_is_off(payload) &&
                   mqtt_state.callbacks.set_developer_simulated_ding_opens_panel) {
            mqtt_state.callbacks.set_developer_simulated_ding_opens_panel(0, mqtt_state.user_data);
        }
        return;
    }

    topic_path(expected, sizeof(expected), "firmware/update/install/set");
    if (strcmp(topic, expected) == 0) {
        if (retain) {
            log_ignored_retained_command(topic);
            return;
        }
        if (payload_is_on(payload)) {
            printf("%s: firmware update install requested\n", MQTT_FILE);
            start_firmware_update_install();
        }
        return;
    }

    topic_path(expected, sizeof(expected), "firmware/update/check/set");
    if (strcmp(topic, expected) == 0) {
        if (retain) {
            log_ignored_retained_command(topic);
            return;
        }
        if (payload_is_on(payload) && mqtt_state.firmware_update_enabled) {
            if (mqtt_state.firmware_update_installing) {
                printf("%s: firmware update refresh ignored while install is in progress\n", MQTT_FILE);
                return;
            }
            printf("%s: firmware update refresh requested\n", MQTT_FILE);
            firmware_update_check_and_publish();
        }
        return;
    }

    /* Firmware update repository: owner/repo only. The existence check and
     * the save run on a worker thread (network); an invalid, unknown or
     * unsaved value keeps (and republishes) the value in use. */
    topic_path(expected, sizeof(expected), "firmware/update/repo/set");
    if (strcmp(topic, expected) == 0) {
        char repo[sizeof(mqtt_state.firmware_update_repo)];

        if (config_validate_github_repo(payload, repo, sizeof(repo)) != 0) {
            printf("%s: firmware update repository rejected (expected owner/repo); "
                   "keeping '%s'\n", MQTT_FILE, mqtt_state.firmware_update_repo);
        } else if (strcmp(repo, mqtt_state.firmware_update_repo) != 0 &&
                   start_firmware_repo_apply(repo) == 0) {
            return;   /* the worker publishes the outcome */
        }
        pthread_mutex_lock(&firmware_repo_mutex);
        publish_suffix("firmware/update/repo", mqtt_state.firmware_update_repo, 1);
        pthread_mutex_unlock(&firmware_repo_mutex);
        return;
    }
}

static int mqtt_subscribe_topics(void) {
    static const char* command_suffixes[] = {
        "door/open/set",
        "f1/trigger/set",
        "camera/secondary/set",
        "camera/main/set",
        "camera/secondary/enabled/set",
        "camera/secondary/max_ms/set",
        "call/hangup_on_door_unlock/set",
        "system/reboot/set",
        "developer/mode/set",
        "developer/simulate_ding/set",
        "developer/simulate_handset_answered/set",
        "snapshot/take/set",
        "snapshot/ring_delay_ms/set",
        "video/enabled/set",
        "rtsp/enabled/set",
        "video/bitrate_kbps/set",
        "call/outgoing_enabled/set",
        "call/target_uri/set",
        "call/timeout_seconds/set",
        "call_forward/enabled/set",
        "sip/allowed_peers/set",
        "sip/incoming_enabled/set",
        "sip/incoming_requires_ring_ms/set",
        "sip/incoming_block_after_hangup_ms/set",
        "call/hangup_on_door_unlock_delay_ms/set",
        "developer/simulated_ding_opens_panel/set",
        "vds/address/write/set",
        "vds/address/write_armed/set",
        "vds/address/read/set",
        "firmware/update/install/set",
        "firmware/update/check/set",
        "firmware/update/repo/set"
    };
    unsigned char packet[4096];
    unsigned char response[64];
    unsigned char type;
    size_t pos = 0;
    int len = 0;
    size_t i;
    char topic[256];

    if (++mqtt_state.packet_id == 0) mqtt_state.packet_id = 1;

    if (mqtt_append_u16(packet, sizeof(packet), &pos, mqtt_state.packet_id) < 0) {
        return -1;
    }
    if (mqtt_append_str(packet, sizeof(packet), &pos, mqtt_state.base_topic) < 0 ||
        mqtt_append_bytes(packet, sizeof(packet), &pos, (const unsigned char*)"\x00", 1) < 0) {
        return -1;
    }
    for (i = 0; i < sizeof(command_suffixes) / sizeof(command_suffixes[0]); i++) {
        topic_path(topic, sizeof(topic), command_suffixes[i]);
        if (mqtt_append_str(packet, sizeof(packet), &pos, topic) < 0 ||
            mqtt_append_bytes(packet, sizeof(packet), &pos, (const unsigned char*)"\x00", 1) < 0) {
            return -1;
        }
    }
    for (i = 0; i < (size_t)MQTT_TEXT_SETTING_COUNT; i++) {
        topic_path(topic, sizeof(topic), mqtt_text_settings[i].suffix);
        strncat(topic, "/set", sizeof(topic) - strlen(topic) - 1);
        if (mqtt_append_str(packet, sizeof(packet), &pos, topic) < 0 ||
            mqtt_append_bytes(packet, sizeof(packet), &pos, (const unsigned char*)"\x00", 1) < 0) {
            return -1;
        }
    }
    for (i = 0; i < (size_t)MQTT_INT_SETTING_COUNT; i++) {
        topic_path(topic, sizeof(topic), mqtt_int_settings[i].suffix);
        strncat(topic, "/set", sizeof(topic) - strlen(topic) - 1);
        if (mqtt_append_str(packet, sizeof(packet), &pos, topic) < 0 ||
            mqtt_append_bytes(packet, sizeof(packet), &pos, (const unsigned char*)"\x00", 1) < 0) {
            return -1;
        }
    }

    if (mqtt_send_packet(0x82, packet, pos) < 0 ||
        mqtt_read_packet(&type, response, sizeof(response), &len) < 0 ||
        type != 0x90 || len < 3 || response[2] == 0x80) {
        return -1;
    }

    return 0;
}

static void mqtt_handle_publish(const unsigned char* payload, int len, int retain) {
    unsigned short topic_len;
    char topic[256];
    char message[512];
    int message_len;

    if (len < 2) return;
    topic_len = (unsigned short)((payload[0] << 8) | payload[1]);
    if (topic_len == 0 || topic_len >= sizeof(topic) || 2 + topic_len > len) return;

    memcpy(topic, payload + 2, topic_len);
    topic[topic_len] = '\0';

    message_len = len - 2 - topic_len;
    if (message_len < 0) return;
    if (message_len >= (int)sizeof(message)) message_len = (int)sizeof(message) - 1;
    memcpy(message, payload + 2 + topic_len, (size_t)message_len);
    message[message_len] = '\0';

    handle_mqtt_message(topic, message, retain);
}

static int mqtt_process_once(void) {
    fd_set rfds;
    struct timeval tv;
    int ret;
    unsigned char type;
    unsigned char payload[2048];
    int len = 0;

    FD_ZERO(&rfds);
    FD_SET(mqtt_state.sock, &rfds);
    tv.tv_sec = 1;
    tv.tv_usec = 0;

    ret = select(mqtt_state.sock + 1, &rfds, NULL, NULL, &tv);
    if (ret < 0) {
        return errno == EINTR ? 0 : -1;
    }
    if (ret == 0) {
        return 0;
    }

    if (mqtt_read_packet(&type, payload, sizeof(payload), &len) < 0) {
        return -1;
    }

    switch (type & 0xf0) {
    case 0x30:
        mqtt_handle_publish(payload, len, type & 0x01);
        break;
    case 0xd0: /* PINGRESP */
        break;
    default:
        break;
    }

    return 0;
}

static void* mqtt_thread_func(void* arg) {
    (void)arg;

    while (mqtt_state.running) {
        time_t last_ping;

        if (mqtt_connect_session() != 0 || mqtt_subscribe_topics() != 0) {
            /* Serialize the socket teardown with senders (which hold io_mutex
             * while writing to mqtt_state.sock) so we never close() the fd out
             * from under an in-flight publish. */
            pthread_mutex_lock(&mqtt_state.io_mutex);
            mqtt_state.connected = 0;
            if (mqtt_state.sock >= 0) {
                close(mqtt_state.sock);
                mqtt_state.sock = -1;
            }
            pthread_mutex_unlock(&mqtt_state.io_mutex);
            printf("%s: broker unavailable or unauthorized, retrying later\n", MQTT_FILE);
            sleep(30);
            continue;
        }

        mqtt_state.connected = 1;
        last_ping = time(NULL);
        printf("%s: connected topic=%s\n", MQTT_FILE, mqtt_state.base_topic);

        mqtt_publish_discovery();
        mqtt_publish_online();
        publish_suffix("media/state", mqtt_state.media_state, 1);
        publish_suffix("call/id", mqtt_state.call_id, 1);
        mqtt_publish_firmware_version();
        if (mqtt_state.firmware_update_enabled) {
            firmware_update_check_and_publish();
        }
        publish_suffix("door/unlocked", "OFF", 1);
        publish_reboot_button_availability();
        mqtt_publish_snapshot_available(mqtt_state.video_enabled);
        mqtt_publish_video_enabled(mqtt_state.video_enabled);
        mqtt_publish_rtsp_enabled(mqtt_state.rtsp_enabled);
        mqtt_publish_developer_mode(0);
        mqtt_publish_video_bitrate(mqtt_state.video_bitrate_kbps);
        mqtt_publish_sip_outgoing_call_enabled(mqtt_state.sip_outgoing_call_enabled);
        mqtt_publish_hangup_on_door_unlock(mqtt_state.hangup_on_door_unlock);
        publish_suffix("camera/secondary/enabled",
                       mqtt_state.video_secondary_enabled ? "ON" : "OFF", 1);
        mqtt_publish_video_secondary_max_ms(mqtt_state.video_secondary_max_ms);
        mqtt_publish_secondary_camera(mqtt_state.secondary_camera_active,
                                      mqtt_state.secondary_camera_reason);
        mqtt_publish_main_camera(mqtt_state.main_camera_active,
                                 mqtt_state.main_camera_reason);
        mqtt_publish_outgoing_call_target(mqtt_state.outgoing_call_target);
        mqtt_publish_outgoing_call_timeout(mqtt_state.outgoing_call_timeout);
        mqtt_publish_ring_snapshot_delay(mqtt_state.ring_snapshot_delay_ms);
        mqtt_publish_call_forward_enabled(mqtt_state.call_forward_enabled);
        mqtt_publish_sip_allowed_peers(mqtt_state.sip_allowed_peers);
        mqtt_publish_sip_incoming_calls_enabled(mqtt_state.sip_incoming_calls_enabled);
        mqtt_publish_sip_incoming_requires_ring_ms(mqtt_state.sip_incoming_requires_ring_ms);
        mqtt_publish_sip_incoming_block_after_hangup_ms(
            mqtt_state.sip_incoming_block_after_hangup_ms);
        mqtt_publish_hangup_on_door_unlock_delay_ms(mqtt_state.hangup_on_door_unlock_delay_ms);
        mqtt_publish_developer_simulated_ding_opens_panel(
            mqtt_state.developer_simulated_ding_opens_panel);
        mqtt_publish_vds_write_armed(mqtt_state.vds_write_armed);
        {
            int i;
            for (i = 0; i < MQTT_INT_SETTING_COUNT; i++) {
                mqtt_publish_int_setting(mqtt_int_settings[i].key,
                                         mqtt_int_setting_values[i]);
            }
            for (i = 0; i < MQTT_TEXT_SETTING_COUNT; i++) {
                mqtt_publish_text_setting(mqtt_text_settings[i].key,
                                          mqtt_text_setting_values[i]);
            }
        }
        mqtt_publish_health(mqtt_state.health_ok, mqtt_state.health_detail);
        pthread_mutex_lock(&firmware_repo_mutex);
        publish_suffix("firmware/update/repo", mqtt_state.firmware_update_repo, 1);
        pthread_mutex_unlock(&firmware_repo_mutex);
        if (mqtt_state.vds_address >= 0) {
            mqtt_publish_vds_address(mqtt_state.vds_address);
        }
        mqtt_publish_wifi_stats();

        while (mqtt_state.running) {
            time_t now = time(NULL);
            if (mqtt_process_once() < 0) {
                break;
            }
            if (mqtt_state.firmware_update_enabled &&
                mqtt_state.firmware_update_last_check != 0 &&
                now - mqtt_state.firmware_update_last_check >= 86400) {
                firmware_update_check_and_publish();
            }
            if (now - last_ping >= 30) {
                if (mqtt_send_packet(0xc0, (const unsigned char*)"", 0) < 0) {
                    break;
                }
                last_ping = now;
            }
        }

        /* Same as above: close under io_mutex so a concurrent publish cannot be
         * mid-write on this fd when it is closed and later reassigned. */
        pthread_mutex_lock(&mqtt_state.io_mutex);
        mqtt_state.connected = 0;
        if (mqtt_state.sock >= 0) {
            close(mqtt_state.sock);
            mqtt_state.sock = -1;
        }
        pthread_mutex_unlock(&mqtt_state.io_mutex);
        if (mqtt_state.running) {
            printf("%s: connection stopped, retrying\n", MQTT_FILE);
            sleep(5);
        }
    }

    return NULL;
}

int mqtt_init(const wibox_config_t* app_config, const char* local_ip,
              const mqtt_callbacks_t* callbacks, void* user_data) {
    char hostname[128];

    memset(&mqtt_state, 0, sizeof(mqtt_state));
    mqtt_state.sock = -1;
    pthread_mutex_init(&mqtt_state.io_mutex, NULL);

    if (!app_config || !app_config->mqtt_enabled) {
        mqtt_state.enabled = 0;
        return 0;
    }

    mqtt_state.enabled = 1;
    strncpy(mqtt_state.host, app_config->mqtt_host, sizeof(mqtt_state.host) - 1);
    strncpy(mqtt_state.user, app_config->mqtt_user, sizeof(mqtt_state.user) - 1);
    strncpy(mqtt_state.pass, app_config->mqtt_pass, sizeof(mqtt_state.pass) - 1);
    strncpy(mqtt_state.ha_prefix, app_config->mqtt_homeassistant_prefix, sizeof(mqtt_state.ha_prefix) - 1);
    strncpy(mqtt_state.local_ip, local_ip ? local_ip : "0.0.0.0", sizeof(mqtt_state.local_ip) - 1);
    mqtt_state.video_enabled = app_config->video_enabled;
    mqtt_state.rtsp_enabled = app_config->rtsp_enabled;
    mqtt_state.developer_mode_enabled = 0;
    mqtt_state.video_bitrate_kbps = app_config->video_bitrate_kbps;
    mqtt_state.sip_outgoing_call_enabled = app_config->sip_outgoing_call_enabled ? 1 : 0;
    mqtt_state.hangup_on_door_unlock = app_config->hangup_on_door_unlock ? 1 : 0;
    mqtt_state.video_secondary_enabled = app_config->video_secondary_enabled ? 1 : 0;
    mqtt_state.video_secondary_max_ms =
        config_clamp_video_secondary_max_ms(app_config->video_secondary_max_ms);
    mqtt_state.secondary_camera_active = 0;
    snprintf(mqtt_state.secondary_camera_reason,
             sizeof(mqtt_state.secondary_camera_reason), "startup");
    mqtt_state.main_camera_active = 0;
    snprintf(mqtt_state.main_camera_reason,
             sizeof(mqtt_state.main_camera_reason), "startup");
    strncpy(mqtt_state.outgoing_call_target, app_config->outgoing_call_target,
            sizeof(mqtt_state.outgoing_call_target) - 1);
    mqtt_state.outgoing_call_timeout = app_config->outgoing_call_timeout;
    mqtt_state.ring_snapshot_delay_ms = app_config->ring_snapshot_delay_ms;
    mqtt_state.call_forward_enabled = app_config->serial_listener_enabled ? 1 : 0;
    snprintf(mqtt_state.sip_allowed_peers, sizeof(mqtt_state.sip_allowed_peers), "%s",
             app_config->sip_allowed_peers[0] ? app_config->sip_allowed_peers : "auto");
    mqtt_state.sip_incoming_calls_enabled = app_config->sip_incoming_calls_enabled ? 1 : 0;
    mqtt_state.sip_incoming_requires_ring_ms = app_config->sip_incoming_requires_ring_ms;
    mqtt_state.sip_incoming_block_after_hangup_ms =
        app_config->sip_incoming_block_after_hangup_ms;
    mqtt_state.hangup_on_door_unlock_delay_ms = app_config->hangup_on_door_unlock_delay_ms;
    mqtt_state.developer_simulated_ding_opens_panel =
        app_config->developer_simulated_ding_opens_panel ? 1 : 0;
    mqtt_state.vds_address = -1;
    mqtt_state.vds_write_armed = 0;
    mqtt_state.health_ok = 1;
    snprintf(mqtt_state.health_detail, sizeof(mqtt_state.health_detail), "ok");
    mqtt_int_setting_values[mqtt_int_setting_index("rtsp_intercom_line_enabled")] =
        app_config->rtsp_intercom_line_enabled;
    mqtt_int_setting_values[mqtt_int_setting_index("rtsp_intercom_line_max_seconds")] =
        app_config->rtsp_intercom_line_max_seconds;
    mqtt_int_setting_values[mqtt_int_setting_index("rtsp_backchannel_enabled")] =
        app_config->rtsp_backchannel_enabled;
    mqtt_int_setting_values[mqtt_int_setting_index("rtsp_backchannel_requires_line")] =
        app_config->rtsp_backchannel_requires_line;
    mqtt_int_setting_values[mqtt_int_setting_index("audio_silence_recovery_enabled")] =
        app_config->audio_silence_recovery_enabled;
    mqtt_int_setting_values[mqtt_int_setting_index("audio_silence_reboot_enabled")] =
        app_config->audio_silence_reboot_enabled;
    mqtt_int_setting_values[mqtt_int_setting_index("monitor_enabled")] =
        app_config->monitor_enabled ? 1 : 0;
    mqtt_int_setting_values[mqtt_int_setting_index("monitor_max_seconds")] =
        config_clamp_monitor_max_seconds(app_config->monitor_max_seconds);
    mqtt_int_setting_values[mqtt_int_setting_index("video_osd_status_enabled")] =
        app_config->video_osd_status_enabled ? 1 : 0;
    mqtt_int_setting_values[mqtt_int_setting_index("video_osd_connecting_ms")] =
        app_config->video_osd_connecting_ms;
    snprintf(mqtt_text_setting_values[mqtt_text_setting_index("video_osd_text_idle")],
             VIDEO_OSD_TEXT_MAX_BYTES, "%s", app_config->video_osd_text_idle);
    snprintf(mqtt_text_setting_values[mqtt_text_setting_index("video_osd_text_connecting")],
             VIDEO_OSD_TEXT_MAX_BYTES, "%s", app_config->video_osd_text_connecting);
    snprintf(mqtt_state.media_state, sizeof(mqtt_state.media_state), "idle");
    snprintf(mqtt_state.call_id, sizeof(mqtt_state.call_id), "none");
    mqtt_state.firmware_update_enabled = app_config->firmware_update_enabled;
    strncpy(mqtt_state.firmware_update_repo, app_config->firmware_update_repo,
            sizeof(mqtt_state.firmware_update_repo) - 1);
    mqtt_state.firmware_update_last_check = 0;
    mqtt_state.firmware_update_installing = 0;
    mqtt_state.reboot_requested = 0;

    get_hostname(hostname, sizeof(hostname));
    if (app_config->mqtt_device_id[0]) {
        normalize_id(app_config->mqtt_device_id, mqtt_state.device_id, sizeof(mqtt_state.device_id));
    } else {
        normalize_id(hostname, mqtt_state.device_id, sizeof(mqtt_state.device_id));
    }

    if (app_config->mqtt_device_name[0]) {
        strncpy(mqtt_state.device_name, app_config->mqtt_device_name, sizeof(mqtt_state.device_name) - 1);
    } else {
        snprintf(mqtt_state.device_name, sizeof(mqtt_state.device_name), "WiBox %.121s", hostname);
    }

    if (app_config->mqtt_base_topic[0]) {
        strncpy(mqtt_state.base_topic, app_config->mqtt_base_topic, sizeof(mqtt_state.base_topic) - 1);
    } else {
        snprintf(mqtt_state.base_topic, sizeof(mqtt_state.base_topic), "wibox/%.121s", hostname);
    }

    if (callbacks) {
        mqtt_state.callbacks = *callbacks;
    }
    mqtt_state.user_data = user_data;

    printf("%s: initialized host=%s topic=%s\n",
           MQTT_FILE, mqtt_state.host, mqtt_state.base_topic);
    return 0;
}

int mqtt_start(void) {
    if (!mqtt_state.enabled) {
        printf("%s: disabled\n", MQTT_FILE);
        return 0;
    }

    mqtt_state.running = 1;
    if (pthread_create(&mqtt_state.thread, NULL, mqtt_thread_func, NULL) != 0) {
        printf("%s: failed to create thread: %s\n", MQTT_FILE, strerror(errno));
        mqtt_state.running = 0;
        return -1;
    }

    return 0;
}

void mqtt_stop(void) {
    if (!mqtt_state.enabled || !mqtt_state.running) {
        return;
    }

    mqtt_publish_offline();
    mqtt_state.connected = 0;
    mqtt_state.running = 0;
    if (mqtt_state.sock >= 0) {
        shutdown(mqtt_state.sock, SHUT_RDWR);
    }
    pthread_join(mqtt_state.thread, NULL);
    if (mqtt_state.sock >= 0) {
        close(mqtt_state.sock);
        mqtt_state.sock = -1;
    }
}

int mqtt_is_connected(void) {
    return mqtt_state.enabled && mqtt_state.connected;
}

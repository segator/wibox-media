#!/usr/bin/env python3
import json
import os
import socket
import struct
import subprocess
import sys
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HARNESS = Path(os.environ.get("WIBOX_MQTT_HARNESS", "/tmp/wibox_mqtt_native_harness"))
PORT = 18883
ACTIVE_CALL_ID = "1a2b3c4d-00000001"


def enc_remaining(length):
    out = bytearray()
    while True:
        byte = length % 128
        length //= 128
        if length:
            byte |= 0x80
        out.append(byte)
        if not length:
            return bytes(out)


def read_packet(conn):
    first = conn.recv(1)
    if not first:
        return None, b""
    multiplier = 1
    length = 0
    while True:
        byte = conn.recv(1)[0]
        length += (byte & 127) * multiplier
        if not byte & 128:
            break
        multiplier *= 128
    payload = b""
    while len(payload) < length:
        chunk = conn.recv(length - len(payload))
        if not chunk:
            break
        payload += chunk
    return first[0], payload


def packet(packet_type, payload=b""):
    return bytes([packet_type]) + enc_remaining(len(payload)) + payload


def publish(topic, payload, retain=False):
    topic_b = topic.encode()
    payload_b = payload.encode()
    body = struct.pack("!H", len(topic_b)) + topic_b + payload_b
    return packet(0x31 if retain else 0x30, body)


def send_initial_commands(conn):
    conn.sendall(publish("wibox/test/f1/trigger/set", "PRESS", retain=True))
    conn.sendall(publish("wibox/test/snapshot/take/set", "PRESS", retain=True))
    conn.sendall(publish("wibox/test/door/open/set", "PRESS", retain=True))
    conn.sendall(publish("wibox/test/firmware/update/check/set", "PRESS", retain=True))
    conn.sendall(publish("wibox/test/firmware/update/install/set", "PRESS", retain=True))
    conn.sendall(publish("wibox/test/system/reboot/set", "PRESS", retain=True))
    conn.sendall(publish("wibox/test/developer/simulate_ding/set", "PRESS", retain=True))
    conn.sendall(publish("wibox/test/developer/simulate_handset_answered/set", "PRESS", retain=True))
    conn.sendall(publish("wibox/test/video/enabled/set", "OFF", retain=True))
    conn.sendall(publish("wibox/test/rtsp/enabled/set", "ON", retain=True))
    conn.sendall(publish("wibox/test/video/bitrate_kbps/set", "2048", retain=True))
    conn.sendall(publish("wibox/test/call/timeout_seconds/set", "45", retain=True))
    conn.sendall(publish("wibox/test/snapshot/ring_delay_ms/set", "1500", retain=True))
    conn.sendall(publish("wibox/test/call_forward/enabled/set", "OFF", retain=True))
    # Settings chosen in Home Assistant are retained and replayed on connect.
    conn.sendall(publish("wibox/test/call/hangup_on_door_unlock/set", "OFF", retain=True))
    conn.sendall(publish("wibox/test/sip/allowed_peers/set", "198.51.100.13", retain=True))
    conn.sendall(publish("wibox/test/sip/incoming_enabled/set", "OFF", retain=True))
    conn.sendall(publish("wibox/test/sip/incoming_requires_ring_ms/set", "90000", retain=True))
    conn.sendall(publish("wibox/test/sip/incoming_block_after_hangup_ms/set", "10000",
                         retain=True))
    conn.sendall(publish("wibox/test/call/hangup_on_door_unlock_delay_ms/set", "5000",
                         retain=True))
    conn.sendall(publish("wibox/test/developer/simulated_ding_opens_panel/set", "ON",
                         retain=True))
    # cmos486-derived settings: table-driven, retained like the others.
    conn.sendall(publish("wibox/test/rtsp/intercom_line_enabled/set", "ON", retain=True))
    conn.sendall(publish("wibox/test/health/audio_silence_reboot/set", "ON", retain=True))
    # Video status overlay: switch, number and UTF-8 text settings.
    conn.sendall(publish("wibox/test/video/osd_status_enabled/set", "ON", retain=True))
    conn.sendall(publish("wibox/test/video/osd_connecting_ms/set", "2000", retain=True))
    conn.sendall(publish("wibox/test/video/osd_text_idle/set", "Idle \u2026", retain=True))
    # Firmware Update Repository: owner/repo only; a rejected or unsaved
    # value keeps the one in use.
    conn.sendall(publish("wibox/test/firmware/update/repo/set", " acme/wibox-fork ",
                         retain=True))
    conn.sendall(publish("wibox/test/firmware/update/repo/set",
                         "https://github.com/evil/repo"))
    conn.sendall(publish("wibox/test/firmware/update/repo/set", "unsaved/repo"))
    # A retained VDS write must never be replayed; a live one reaches the daemon.
    conn.sendall(publish("wibox/test/vds/address/write/set", "7", retain=True))
    conn.sendall(publish("wibox/test/vds/address/write/set", "8"))
    # Settings are replayed from retained messages, like the other HA settings.
    conn.sendall(publish("wibox/test/camera/secondary/max_ms/set", "7000", retain=True))
    conn.sendall(publish("wibox/test/camera/secondary/set", "PRESS", retain=True))
    conn.sendall(publish("wibox/test/f1/trigger/set", "PRESS"))
    conn.sendall(publish("wibox/test/camera/secondary/set", "PRESS"))
    conn.sendall(publish("wibox/test/camera/secondary/set", "OFF"))
    conn.sendall(publish("wibox/test/camera/secondary/set", "not-a-number"))
    conn.sendall(publish("wibox/test/camera/secondary/set", "-5"))
    conn.sendall(publish("wibox/test/camera/secondary/set", "2500"))
    conn.sendall(publish("wibox/test/snapshot/take/set", "PRESS"))
    conn.sendall(publish("wibox/test/door/open/set", "PRESS"))
    conn.sendall(publish("wibox/test/developer/simulate_ding/set", "PRESS"))
    conn.sendall(publish("wibox/test/developer/mode/set", "ON"))
    conn.sendall(publish("wibox/test/developer/simulate_ding/set", "PRESS"))
    conn.sendall(publish("wibox/test/developer/simulate_handset_answered/set", "PRESS"))
    conn.sendall(publish("wibox/test/developer/mode/set", "OFF"))
    conn.sendall(publish("wibox/test/developer/simulate_ding/set", "PRESS"))
    conn.sendall(publish("wibox/test/system/reboot/set", "PRESS"))
    conn.sendall(publish("wibox/test/system/reboot/set", "PRESS"))
    conn.sendall(publish("wibox/test/call/outgoing_enabled/set", "OFF"))
    conn.sendall(publish("wibox/test/call/target_uri/set", "sip:3000@example.test"))
    conn.sendall(publish("wibox/test/video/bitrate_kbps/set", "not-a-number"))
    # Disable last so the secondary-camera command checks above still run.
    conn.sendall(publish("wibox/test/camera/secondary/enabled/set", "OFF", retain=True))
    conn.sendall(publish("wibox/test", "CONFIG"))


subscribed_topics = set()


def handle_connection(conn, session_index, published, retained_topics,
                      session_publishes, broker_errors):
    conn.settimeout(10)
    typ, _ = read_packet(conn)
    if typ != 0x10:
        broker_errors.append(f"session {session_index}: missing CONNECT")
        return
    conn.sendall(packet(0x20, b"\x00\x00"))

    typ, payload = read_packet(conn)
    if typ != 0x82:
        broker_errors.append(f"session {session_index}: missing SUBSCRIBE")
        return
    packet_id = payload[:2]
    pos = 2
    while pos + 2 <= len(payload):
        topic_len = struct.unpack("!H", payload[pos:pos + 2])[0]
        subscribed_topics.add(payload[pos + 2:pos + 2 + topic_len].decode(errors="replace"))
        pos += 2 + topic_len + 1
    conn.sendall(packet(0x90, packet_id + b"\x00\x00"))

    deadline = time.time() + 10
    sent_commands = False
    while time.time() < deadline:
        try:
            typ, payload = read_packet(conn)
        except socket.timeout:
            continue
        if typ is None:
            return
        if (typ & 0xF0) == 0x30 and len(payload) >= 2:
            topic_len = struct.unpack("!H", payload[:2])[0]
            topic = payload[2 : 2 + topic_len].decode(errors="replace")
            body = payload[2 + topic_len :].decode(errors="replace")
            published.append((topic, body))
            session_publishes.append((session_index, topic, body))
            if typ & 0x01:
                retained_topics.append(topic)
            if not sent_commands and topic == "wibox/test":
                sent_commands = True
                if session_index == 0:
                    send_initial_commands(conn)
                else:
                    conn.sendall(publish("wibox/test/video/bitrate_kbps/set", "3072"))
            if session_index == 0 and topic == "wibox/test/call/id" and body == ACTIVE_CALL_ID:
                return
        elif typ == 0xC0:
            conn.sendall(packet(0xD0))


def broker(published, retained_topics, session_publishes, broker_errors):
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as server:
        server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        server.bind(("127.0.0.1", PORT))
        server.listen(2)
        server.settimeout(15)
        for session_index in range(2):
            try:
                conn, _ = server.accept()
            except (OSError, socket.timeout) as exc:
                broker_errors.append(f"session {session_index}: accept failed: {exc}")
                return
            with conn:
                handle_connection(conn, session_index, published, retained_topics,
                                  session_publishes, broker_errors)


def main():
    build = [
        "gcc",
        "-Wall",
        "-Wextra",
        "-std=gnu99",
        "-pthread",
        '-DWIBOX_VERSION="test-version"',
        '-DWIBOX_COMMIT="test-commit"',
        '-DWIBOX_BUILD_TIMESTAMP="2026-06-30T09:30:00Z"',
        "-Isrc/sip_media",
        "tests/mqtt_native_harness.c",
        "src/sip_media/mqtt.c",
        "src/sip_media/config.c",
        "-o",
        str(HARNESS),
    ]
    if os.environ.get("WIBOX_COVERAGE") == "1":
        build[1:1] = ["-O0", "--coverage"]
    subprocess.run(build, cwd=ROOT, check=True)

    published = []
    retained_topics = []
    session_publishes = []
    broker_errors = []
    thread = threading.Thread(target=broker,
                              args=(published, retained_topics, session_publishes,
                                    broker_errors), daemon=True)
    thread.start()
    time.sleep(0.1)

    proc = subprocess.run([str(HARNESS)], cwd=ROOT, text=True, capture_output=True)
    thread.join(timeout=5)
    sys.stdout.write(proc.stdout)
    sys.stderr.write(proc.stderr)

    if proc.returncode != 0:
        return proc.returncode
    if thread.is_alive():
        print("mock broker did not finish", file=sys.stderr)
        return 1
    if broker_errors:
        print("; ".join(broker_errors), file=sys.stderr)
        return 1
    for topic, value in (("wibox/test/sip/allowed_peers", "198.51.100.13"),
                         ("wibox/test/sip/incoming_enabled", "OFF"),
                         ("wibox/test/sip/incoming_requires_ring_ms", "90000"),
                         ("wibox/test/sip/incoming_block_after_hangup_ms", "10000"),
                         ("wibox/test/call/hangup_on_door_unlock_delay_ms", "5000"),
                         ("wibox/test/developer/simulated_ding_opens_panel", "ON"),
                         ("wibox/test/call/hangup_on_door_unlock", "OFF")):
        if (topic, value) not in published:
            print(f"missing settings state publish {topic}={value}", file=sys.stderr)
            return 1
    for topic, value in (("wibox/test/rtsp/intercom_line_enabled", "ON"),
                         ("wibox/test/health/audio_silence_reboot", "ON"),
                         ("wibox/test/video/osd_status_enabled", "ON"),
                         ("wibox/test/video/osd_connecting_ms", "2000"),
                         ("wibox/test/video/osd_text_idle", "Idle \u2026"),
                         ("wibox/test/video/osd_text_connecting", "Connecting camera\u2026"),
                         ("wibox/test/health/state", "OK")):
        if (topic, value) not in published:
            print(f"missing setting state publish {topic}={value}", file=sys.stderr)
            return 1
    repo_states = [body for topic, body in published
                   if topic == "wibox/test/firmware/update/repo"]
    if "CALLBACK firmware_update_repo=acme/wibox-fork" not in proc.stdout or \
            "evil" in proc.stdout or \
            "wibox/test/firmware/update/repo" not in retained_topics or \
            not repo_states or repo_states[0] != "segator/wibox-media" or \
            "acme/wibox-fork" not in repo_states or \
            any(state not in ("segator/wibox-media", "acme/wibox-fork")
                for state in repo_states) or \
            repo_states[-1] != "acme/wibox-fork":
        print(f"firmware update repository not validated/saved: {repo_states}",
              file=sys.stderr)
        return 1
    if "CALLBACK vds_address=8" not in proc.stdout or \
            "CALLBACK vds_address=7" in proc.stdout:
        print("VDS address write must ignore retained commands", file=sys.stderr)
        return 1
    for object_id in ("rtsp_intercom_line_enabled", "rtsp_intercom_line_max_seconds",
                      "rtsp_backchannel_enabled", "rtsp_backchannel_requires_line",
                      "audio_silence_recovery_enabled", "audio_silence_reboot_enabled",
                      "vds_address", "vds_address_read", "vds_address_write",
                      "vds_address_write_armed", "health", "health_detail"):
        if not any(topic.endswith(f"_{object_id}/config") for topic, _ in published):
            print(f"missing {object_id} Home Assistant discovery publish", file=sys.stderr)
            return 1
    for object_id in ("vds_address_write", "vds_address_write_armed"):
        if not any(topic.endswith(f"_{object_id}/config") and '"retain":false' in payload
                   for topic, payload in published):
            print(f"{object_id} must not be retained", file=sys.stderr)
            return 1
    for object_id in ("sip_allowed_peers", "sip_incoming_calls_enabled",
                      "sip_incoming_requires_ring", "sip_incoming_block_after_hangup",
                      "hangup_on_door_unlock_delay", "developer_simulated_ding_opens_panel"):
        if not any(topic.endswith(f"_{object_id}/config") for topic, _ in published):
            print(f"missing {object_id} Home Assistant discovery publish", file=sys.stderr)
            return 1
    if (1, "wibox/test/call/id", ACTIVE_CALL_ID) not in session_publishes:
        print("active call ID was not restored after MQTT reconnect", file=sys.stderr)
        return 1
    if (1, "wibox/test/media/state", "ringing") not in session_publishes:
        print("active media state was not restored after MQTT reconnect", file=sys.stderr)
        return 1
    if not any(topic.startswith("homeassistant/") for topic, _ in published):
        print("missing Home Assistant discovery publish", file=sys.stderr)
        return 1
    if ("wibox/test", "online") not in published:
        print("missing retained online publish", file=sys.stderr)
        return 1
    if ("wibox/test/firmware/version", "test-version") not in published:
        print("missing retained firmware version publish", file=sys.stderr)
        return 1
    if ("wibox/test/firmware/commit", "test-commit") not in published:
        print("missing retained firmware commit publish", file=sys.stderr)
        return 1
    if ("wibox/test/firmware/build_timestamp", "2026-06-30T09:30:00Z") not in published:
        print("missing retained firmware build timestamp publish", file=sys.stderr)
        return 1
    if not any(topic.endswith("_call_id/config") and "call/id" in payload
               for topic, payload in published):
        print("missing call ID Home Assistant discovery publish", file=sys.stderr)
        return 1
    if not any(topic.endswith("_call_event/config") and "call/event" in payload and
               "physical_handset_answered" in payload
               for topic, payload in published):
        print("missing call event Home Assistant discovery publish", file=sys.stderr)
        return 1
    if ("wibox/test/call/id", "none") not in published or \
       ("wibox/test/call/id", "1a2b3c4d-00000001") not in published:
        print("missing call ID lifecycle publishes", file=sys.stderr)
        return 1
    if ("wibox/test/system/reboot/availability", "offline") not in published:
        print("missing one-shot reboot availability", file=sys.stderr)
        return 1
    if ("wibox/test/developer/simulate_ding/availability", "online") not in published or \
       ("wibox/test/developer/simulate_ding/availability", "offline") not in published:
        print("missing developer mode availability lifecycle", file=sys.stderr)
        return 1
    if ("wibox/test/call/outgoing_enabled", "OFF") not in published or \
       ("wibox/test/call/target_uri", "sip:3000@example.test") not in published:
        print("missing outgoing SIP runtime state", file=sys.stderr)
        return 1
    if "wibox/test/call/id" not in retained_topics:
        print("call ID state must be retained", file=sys.stderr)
        return 1
    if "wibox/test/call/event" in retained_topics:
        print("call events must not be retained", file=sys.stderr)
        return 1
    call_events = [json.loads(payload) for topic, payload in published
                   if topic == "wibox/test/call/event"]
    if not any(event.get("event_type") == "established" and
               event.get("call_id") == "1a2b3c4d-00000001" and
               event.get("sequence") == 3 and
               event.get("source") == "physical_panel" and
               event.get("route") == "sip" and
               event.get("media_state") == "established" and
               event.get("reason") == "mqtt-e2e" and
               event.get("terminal") is False and
               event.get("started_at") == 1000 and event.get("ts") == 1002
               for event in call_events):
        print("missing or invalid structured call event", file=sys.stderr)
        return 1
    if not any(topic == "wibox/test/door/unlocked" and body == "ON" for topic, body in published):
        print("missing unlock ON publish", file=sys.stderr)
        return 1
    if not any(topic == "wibox/test/door/unlocked" and body == "OFF" for topic, body in published):
        print("missing unlock OFF publish", file=sys.stderr)
        return 1
    if not any(topic.endswith("_firmware_version/config") for topic, _ in published):
        print("missing firmware version Home Assistant discovery publish", file=sys.stderr)
        return 1
    if not any(topic.endswith("_firmware_commit/config") for topic, _ in published):
        print("missing firmware commit Home Assistant discovery publish", file=sys.stderr)
        return 1
    if not any(topic.endswith("_firmware_build_timestamp/config") for topic, _ in published):
        print("missing firmware build timestamp Home Assistant discovery publish", file=sys.stderr)
        return 1
    if not any(topic.endswith("_call_forward_enabled/config") for topic, _ in published):
        print("missing call forward Home Assistant discovery publish", file=sys.stderr)
        return 1
    if not any(topic.endswith("_f1_function/config") for topic, _ in published):
        print("missing F1 function Home Assistant discovery publish", file=sys.stderr)
        return 1
    # Every published command topic must be subscribed (hangup_on_door_unlock
    # was once published but never subscribed).
    for expected_topic in ("wibox/test/camera/secondary/set",
                           "wibox/test/camera/secondary/enabled/set",
                           "wibox/test/camera/secondary/max_ms/set",
                           "wibox/test/call/hangup_on_door_unlock/set"):
        if expected_topic not in subscribed_topics:
            print(f"command topic not subscribed: {expected_topic}", file=sys.stderr)
            return 1
    for topic, payload in published:
        if topic.startswith("homeassistant/") and payload:
            try:
                command_topic = json.loads(payload).get("command_topic")
            except ValueError:
                continue
            if command_topic and command_topic not in subscribed_topics:
                print(f"discovered command topic not subscribed: {command_topic}",
                      file=sys.stderr)
                return 1
    # HA device-page grouping: only everyday actions stay in Controls, settings
    # go to Configuration, metadata to Diagnostic. Names may change, unique_id
    # (and therefore existing entity IDs) must not.
    expected_categories = {
        "open_door": None, "f1_function": None, "take_snapshot": None,
        "snapshot": None, "media_state": None, "door_unlocked": None,
        "video_enabled": "config", "video_bitrate": "config",
        "rtsp_enabled": "config", "sip_outgoing_call_enabled": "config",
        "outgoing_call_target": "config", "outgoing_call_timeout": "config",
        "sip_allowed_peers": "config", "sip_incoming_calls_enabled": "config",
        "sip_incoming_requires_ring": "config",
        "sip_incoming_block_after_hangup": "config",
        "call_forward_enabled": "config", "hangup_on_door_unlock": "config",
        "hangup_on_door_unlock_delay": "config", "ring_snapshot_delay": "config",
        "secondary_camera_enabled": "config", "secondary_camera_max_ms": "config",
        "developer_mode": "config", "developer_simulate_ding": "config",
        "developer_simulate_handset_answered": "config",
        "developer_simulated_ding_opens_panel": "config", "reboot_device": "config",
        "call_id": "diagnostic", "wifi_rssi": "diagnostic",
        "firmware_version": "diagnostic", "firmware_commit": "diagnostic",
        "firmware_build_timestamp": "diagnostic", "uart_event": "diagnostic",
        "call_event": "diagnostic",
        "vds_address": "diagnostic", "vds_address_read": "config",
        "vds_address_write_armed": "config", "vds_address_write": "config",
        "health": "diagnostic", "health_detail": "diagnostic",
        "rtsp_intercom_line_enabled": "config",
        "rtsp_intercom_line_max_seconds": "config",
        "rtsp_backchannel_enabled": "config",
        "rtsp_backchannel_requires_line": "config",
        "audio_silence_recovery_enabled": "config",
        "audio_silence_reboot_enabled": "config",
        "main_camera": None,
        "monitor_enabled": "config", "monitor_max_seconds": "config",
        "video_osd_status_enabled": "config", "video_osd_connecting_ms": "config",
        "video_osd_text_idle": "config", "video_osd_text_connecting": "config",
        "firmware_update_repo": "config",
    }
    discovered = {}
    for topic, payload in published:
        if topic.startswith("homeassistant/") and payload:
            try:
                config = json.loads(payload)
            except ValueError:
                print(f"invalid discovery JSON on {topic}", file=sys.stderr)
                return 1
            discovered[config.get("unique_id")] = config
    for object_id, category in expected_categories.items():
        config = discovered.get(f"wibox_test_{object_id}")
        if config is None:
            print(f"missing discovery for {object_id}", file=sys.stderr)
            return 1
        if config.get("entity_category") != category:
            print(f"{object_id}: entity_category={config.get('entity_category')!r}, "
                  f"expected {category!r}", file=sys.stderr)
            return 1
    # HA sub-devices: everyday entities on the main device, the rest on child
    # devices linked with via_device. unique_id/topics/names do not move.
    main_ids = {"open_door", "f1_function", "secondary_camera", "main_camera",
                "take_snapshot", "media_state", "door_unlocked", "snapshot", "health"}
    sip_ids = {"sip_outgoing_call_enabled", "outgoing_call_target", "outgoing_call_timeout",
               "call_forward_enabled", "sip_allowed_peers", "sip_incoming_calls_enabled",
               "sip_incoming_requires_ring", "sip_incoming_block_after_hangup",
               "hangup_on_door_unlock", "hangup_on_door_unlock_delay"}
    video_ids = {"video_enabled", "rtsp_enabled", "video_bitrate", "secondary_camera_enabled",
                 "secondary_camera_max_ms", "ring_snapshot_delay",
                 "rtsp_intercom_line_enabled", "rtsp_intercom_line_max_seconds",
                 "rtsp_backchannel_enabled", "rtsp_backchannel_requires_line",
                 "audio_silence_recovery_enabled", "audio_silence_reboot_enabled",
                 "monitor_enabled", "monitor_max_seconds", "video_osd_status_enabled",
                 "video_osd_connecting_ms", "video_osd_text_idle",
                 "video_osd_text_connecting"}
    maintenance_ids = {"firmware_update_repo", "reboot_device", "developer_mode",
                       "developer_simulate_ding", "developer_simulate_handset_answered",
                       "developer_simulated_ding_opens_panel", "uart_event", "call_event",
                       "call_id", "firmware_version", "firmware_commit",
                       "firmware_build_timestamp", "wifi_rssi", "vds_address",
                       "vds_address_read", "vds_address_write_armed", "vds_address_write",
                       "health_detail"}
    groups = ((main_ids, "wibox_test", None),
              (sip_ids, "wibox_test_sip", "SIP"),
              (video_ids, "wibox_test_video", "Video"),
              (maintenance_ids, "wibox_test_maintenance", "Maintenance"))
    grouped = set()
    for ids, identifier, suffix in groups:
        for object_id in ids:
            config = discovered.get(f"wibox_test_{object_id}")
            if config is None:
                print(f"missing discovery for {object_id}", file=sys.stderr)
                return 1
            device = config.get("device", {})
            if device.get("identifiers") != [identifier] or \
               device.get("manufacturer") != "Fermax" or \
               device.get("model") != "WiBox 7938":
                print(f"{object_id}: device {device!r}, expected {identifier}",
                      file=sys.stderr)
                return 1
            if suffix and (device.get("via_device") != "wibox_test" or
                           not device.get("name", "").endswith(f" {suffix}")):
                print(f"{object_id}: child device not linked to the main one: {device!r}",
                      file=sys.stderr)
                return 1
            if not suffix and "via_device" in device:
                print(f"{object_id}: main device must not have via_device", file=sys.stderr)
                return 1
            grouped.add(f"wibox_test_{object_id}")
    ungrouped = set(discovered) - grouped - {None}
    if ungrouped:
        print(f"discovered entities without a device group: {sorted(ungrouped)}",
              file=sys.stderr)
        return 1
    if not any(topic == "homeassistant/text/wibox_test_firmware_update_repo/config" and
               '"name":"Firmware Update Repository"' in payload and
               '"command_topic":"wibox/test/firmware/update/repo/set"' in payload
               for topic, payload in published):
        print("missing firmware update repository text discovery", file=sys.stderr)
        return 1
    if discovered["wibox_test_rtsp_enabled"].get("name") != "Video RTSP Enabled" or \
       discovered["wibox_test_outgoing_call_target"].get("name") != "SIP Outgoing Call Target" or \
       discovered["wibox_test_vds_address_read"].get("name") != "VDS Address Read" or \
       discovered["wibox_test_rtsp_backchannel_enabled"].get("name") != "Video RTSP Audio Backchannel":
        print("entity names not regrouped by prefix", file=sys.stderr)
        return 1
    if not any(topic == "homeassistant/switch/wibox_test_secondary_camera_enabled/config" and
               '"command_topic":"wibox/test/camera/secondary/enabled/set"' in payload
               for topic, payload in published):
        print("missing secondary camera enabled switch discovery", file=sys.stderr)
        return 1
    if not any(topic == "homeassistant/number/wibox_test_secondary_camera_max_ms/config" and
               '"min":1000,"max":15000' in payload
               for topic, payload in published):
        print("missing secondary camera duration number discovery", file=sys.stderr)
        return 1
    if ("wibox/test/camera/secondary/enabled", "ON") not in published or \
       ("wibox/test/camera/secondary/enabled", "OFF") not in published or \
       ("wibox/test/camera/secondary/max_ms", "5000") not in published or \
       ("wibox/test/camera/secondary/max_ms", "7000") not in published:
        print("missing secondary camera settings state publishes", file=sys.stderr)
        return 1
    if ("homeassistant/button/wibox_test_secondary_camera/config", "") not in published:
        print("disabling did not clear the hall camera button discovery", file=sys.stderr)
        return 1
    if ("wibox/test/call/hangup_on_door_unlock", "OFF") not in published:
        print("hangup_on_door_unlock command was not applied", file=sys.stderr)
        return 1
    if not any(topic == "homeassistant/button/wibox_test_secondary_camera/config" and
               '"name":"Show Hall Camera"' in payload and
               '"command_topic":"wibox/test/camera/secondary/set"' in payload and
               '"payload_press":"PRESS"' in payload
               for topic, payload in published):
        print("missing secondary camera button discovery publish", file=sys.stderr)
        return 1
    # Cameras start OFF with reason "startup" on connect (retained), so a stale
    # retained ON from before a restart never survives.
    if ("wibox/test/camera/secondary", "OFF") not in published or \
       ("wibox/test/camera/secondary/reason", "startup") not in published or \
       ("wibox/test/camera/main/state", "OFF") not in published or \
       ("wibox/test/camera/main/reason", "startup") not in published or \
       "wibox/test/camera/main/reason" not in retained_topics:
        print("missing initial camera states", file=sys.stderr)
        return 1
    if ("wibox/test/camera/secondary", "ON") not in published or \
       ("wibox/test/camera/secondary/reason", "active") not in published:
        print("missing active secondary camera state", file=sys.stderr)
        return 1
    if ("wibox/test/camera/secondary/reason", "refused:line_not_open") not in published:
        print("missing secondary camera refusal reason", file=sys.stderr)
        return 1
    if "wibox/test/camera/secondary" not in retained_topics:
        print("secondary camera state must be retained", file=sys.stderr)
        return 1
    if not any(topic.endswith("_uart_event/config") and "start_call_panel2" in payload
               for topic, payload in published):
        print("missing PANEL2 UART event type in discovery", file=sys.stderr)
        return 1
    # Street camera on demand: button, settings and retained state.
    if not any(topic == "homeassistant/button/wibox_test_main_camera/config" and
               '"name":"Show Street Camera"' in payload and
               '"command_topic":"wibox/test/camera/main/set"' in payload
               for topic, payload in published):
        print("missing street camera button discovery", file=sys.stderr)
        return 1
    if not any(topic == "homeassistant/switch/wibox_test_monitor_enabled/config" and
               '"command_topic":"wibox/test/camera/main/enabled/set"' in payload
               for topic, payload in published):
        print("missing street camera enabled switch discovery", file=sys.stderr)
        return 1
    if not any(topic == "homeassistant/number/wibox_test_monitor_max_seconds/config" and
               '"min":5,"max":60' in payload
               for topic, payload in published):
        print("missing street camera duration number discovery", file=sys.stderr)
        return 1
    for object_id, name in (("video_osd_text_idle", "Video Status Overlay Idle Text"),
                            ("video_osd_text_connecting",
                             "Video Status Overlay Connecting Text")):
        if not any(topic == f"homeassistant/text/wibox_test_{object_id}/config" and
                   f'"name":"{name}"' in payload and '"max":32' in payload
                   for topic, payload in published):
            print(f"missing {object_id} text discovery", file=sys.stderr)
            return 1
    if not any(topic == "homeassistant/switch/wibox_test_video_osd_status_enabled/config" and
               '"name":"Video Status Overlay"' in payload
               for topic, payload in published):
        print("missing video status overlay switch discovery", file=sys.stderr)
        return 1
    if not any(topic == "homeassistant/number/wibox_test_video_osd_connecting_ms/config" and
               '"min":0,"max":15000' in payload
               for topic, payload in published):
        print("missing video status overlay duration number discovery", file=sys.stderr)
        return 1
    if "wibox/test/camera/main/set" not in subscribed_topics:
        print("street camera command topic not subscribed", file=sys.stderr)
        return 1
    if ("wibox/test/camera/main/state", "OFF") not in published or \
       "wibox/test/camera/main/state" not in retained_topics:
        print("missing retained street camera state", file=sys.stderr)
        return 1
    if not any(topic.endswith("_take_snapshot/config") for topic, _ in published):
        print("missing snapshot button Home Assistant discovery publish", file=sys.stderr)
        return 1
    if not any(topic.endswith("_take_snapshot/config") and
               'snapshot/take/availability' in payload
               for topic, payload in published):
        print("missing snapshot button availability topic", file=sys.stderr)
        return 1
    if not any(topic.endswith("_developer_simulate_handset_answered/config")
               for topic, _ in published):
        print("missing developer handset button discovery publish", file=sys.stderr)
        return 1
    if not any(topic.endswith("_developer_simulate_handset_answered/config") and
               'developer/simulate_handset_answered/availability' in payload
               for topic, payload in published):
        print("missing developer handset button availability topic", file=sys.stderr)
        return 1
    if ("wibox/test/developer/simulate_handset_answered/availability", "offline") \
            not in published:
        print("missing developer handset disabled availability publish", file=sys.stderr)
        return 1
    if not any(topic.endswith("_snapshot/config") and '"image_encoding":"b64"' in payload
               for topic, payload in published):
        print("missing snapshot image Home Assistant discovery publish", file=sys.stderr)
        return 1
    if not any(topic == "wibox/test/snapshot/image" and body.startswith("/9gB")
               for topic, body in published):
        print("missing base64 snapshot payload", file=sys.stderr)
        return 1
    uart_events = [json.loads(payload) for topic, payload in published
                   if topic == "wibox/test/uart/event"]
    if not any(event.get("event_type") == "alarm_report" and
               event.get("alias") == "ALARM_REPORT" and
               event.get("direction") == "in" and event.get("known") is True
               for event in uart_events):
        print("missing decoded RX UART event", file=sys.stderr)
        return 1
    if not any(event.get("event_type") == "start_call" and
               event.get("direction") == "tx" for event in uart_events):
        print("missing TX UART event", file=sys.stderr)
        return 1
    if ("wibox/test/snapshot/take/availability", "offline") not in published:
        print("missing snapshot disabled availability publish", file=sys.stderr)
        return 1
    if ("wibox/test/call_forward/enabled", "ON") not in published:
        print("missing retained call forward initial state", file=sys.stderr)
        return 1
    if not any(topic.endswith("_video_bitrate/config") and '"mode":"slider"' in payload
               for topic, payload in published):
        print("missing video bitrate Home Assistant discovery publish", file=sys.stderr)
        return 1
    if not any(topic.endswith("_outgoing_call_timeout/config") and '"mode":"slider"' in payload
               for topic, payload in published):
        print("missing outgoing call timeout Home Assistant discovery publish", file=sys.stderr)
        return 1
    if not any(topic.endswith("_ring_snapshot_delay/config") and '"mode":"slider"' in payload
               for topic, payload in published):
        print("missing ring snapshot delay Home Assistant discovery publish", file=sys.stderr)
        return 1
    if not any(topic.endswith("_rtsp_enabled/config") for topic, _ in published):
        print("missing RTSP enabled Home Assistant discovery publish", file=sys.stderr)
        return 1
    if ("wibox/test/video/enabled", "OFF") not in published:
        print("missing default video disabled state publish", file=sys.stderr)
        return 1
    if ("wibox/test/rtsp/enabled", "OFF") not in published:
        print("missing default RTSP disabled state publish", file=sys.stderr)
        return 1
    if ("wibox/test/rtsp/enabled", "ON") not in published:
        print("missing retained RTSP enabled state publish", file=sys.stderr)
        return 1
    if ("wibox/test/video/bitrate_kbps", "4096") not in published:
        print("missing default video bitrate state publish", file=sys.stderr)
        return 1
    if ("wibox/test/call/timeout_seconds", "60") not in published:
        print("missing default outgoing call timeout state publish", file=sys.stderr)
        return 1
    if ("wibox/test/snapshot/ring_delay_ms", "2000") not in published:
        print("missing default ring snapshot delay state publish", file=sys.stderr)
        return 1
    if ("homeassistant/sensor/wibox_test_last_ring/config", "") not in published:
        print("missing retained last ring discovery cleanup", file=sys.stderr)
        return 1
    if ("wibox/test/ringing/last", "") not in published:
        print("missing retained last ring state cleanup", file=sys.stderr)
        return 1
    for topic, payload in published:
        if topic.endswith("_firmware_update_available/config") or \
           topic.endswith("_firmware_update_version/config") or \
           topic.endswith("_firmware_update_install/config") or \
           topic.endswith("_firmware_update_refresh/config"):
            if payload not in ("", None):
                print("unexpected firmware update discovery publish in disabled test", file=sys.stderr)
                return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

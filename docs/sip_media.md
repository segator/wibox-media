# Runtime

`wibox-media-daemon` is the SIP, media, intercom, MQTT and update runtime.

Alternative client route: [HomeKit via Scrypted](homekit_scrypted.md) uses the
RTSP stream, MQTT and incoming SIP talk-back instead of an outgoing SIP call to
Asterisk or another SIP client.

## Configuration

Persistent config:

```text
/mnt/mtd/sip_media.conf
```

Default config in the image:

```text
/usr/etc/sip_media.conf.default
```

Key options:

```ini
sip_outgoing_call_enabled=1
hangup_on_door_unlock=1
hangup_on_door_unlock_delay_ms=0
outgoing_call_target=sip:1000@192.168.0.31:5060
outgoing_call_timeout=60
sip_port=5060
rtp_port=8000
sip_incoming_calls_enabled=1
sip_allowed_peers=auto
sip_incoming_requires_ring_ms=0
sip_incoming_block_after_hangup_ms=0

video_enabled=0
video_rtp_port=8002
video_payload_type=96
video_bitrate_kbps=4096
video_gop_n=25
video_idr_interval=1
video_brc_mode=0
#video_h264_profile_level_id=42e01e
video_rtsp_periodic_idr_ms=0
video_recording_enabled=0
video_recording_path=/tmp/wibox-last-call.h264
video_recording_max_seconds=30
rtsp_enabled=0
rtsp_port=8554
rtsp_auth_user=
rtsp_auth_pass=
video_secondary_enabled=0
video_secondary_max_ms=5000
monitor_enabled=0
monitor_max_seconds=20
video_osd_status_enabled=0
video_osd_connecting_ms=3000
video_osd_text_idle=No call
video_osd_text_connecting=Connecting camera…
rtsp_intercom_line_enabled=0
rtsp_intercom_line_max_seconds=180
rtsp_backchannel_enabled=1
rtsp_backchannel_requires_line=1
audio_silence_recovery_enabled=1
audio_silence_reboot_enabled=0
ring_snapshot_delay_ms=2000
developer_simulated_ding_opens_panel=0

serial_listener_enabled=1
intercom_device=/dev/ttySGK1

mqtt_enabled=1
mqtt_host=127.0.0.1
mqtt_user=
mqtt_pass=
mqtt_homeassistant_prefix=homeassistant
mqtt_base_topic=
mqtt_device_id=
mqtt_device_name=

firmware_update_enabled=1
firmware_update_repo=segator/wibox-media   # Firmware Update Repository (HA text)

prometheus_enabled=1
prometheus_port=9617

audio_buffer_size=160
audio_chip_gpio=18
audio_input_gain_percent=35
audio_output_volume_percent=50
audio_line_mute_ms=900
```

Leave `mqtt_base_topic`, `mqtt_device_id` and `mqtt_device_name` empty unless
you need stable custom names. The daemon derives them from the WiBox hostname.

The default file (`src/sip_media/sip_media.conf.default`) lists every key with
a comment. Most settings are also Home Assistant entities: a value set there is
retained by the broker and wins over the file after each reconnect (see
[Home Assistant / MQTT](#home-assistant--mqtt)).

## SIP And Media

Doorbell presses always publish `media/state = ringing`. When
`sip_outgoing_call_enabled=1`, the daemon also sends an outgoing SIP INVITE to
`outgoing_call_target`. When it is `0`, the daemon skips the automatic SIP call
so Home Assistant automations can notify first and a user can call back into the
WiBox manually. `outgoing_call_timeout` is the generic ring/call-attempt
timeout: it returns `media/state` from `ringing` to `idle` if no SIP call is
active when the timeout expires.

The daemon advertises:

```text
audio: PCMA/8000
video: H.264/90000, payload type 96 by default
DTMF:  telephone-event/8000
```

When a SIP call is established, the daemon sends `START_CALL` to the intercom
MCU and starts direct GADI audio. `video_enabled` is the global video capability
flag: when it is `0`, no video is advertised or captured anywhere. When it is
`1`, SIP advertises H.264 and starts the D1 video worker if video was
negotiated. The factory default is `video_enabled=0`, so fresh installations
start audio-only until video is enabled from Home Assistant, retained MQTT, or
`/mnt/mtd/sip_media.conf`.

On hangup or failure, it stops media and sends `STOP_CALL` when needed.

Measured on a B013 unit with the default encoder settings, the D1 stream is
H.264 Main profile level 3.0 (`profile-level-id` `4d401e`), 688x576 progressive
at 25 fps, CABAC, no B-frames, about one IDR per second and about 4.2 Mbit/s at
`video_bitrate_kbps=4096` (the bitrate unit is 1024 bit/s). RTP uses
packetization mode 1 with FU-A fragments of at most 1200 bytes. The SIP and RTSP
SDP currently advertise `profile-level-id=42e01e` (Constrained Baseline) and
the RTSP SDP has no `sprop-parameter-sets`, so clients learn SPS/PPS from the
first IDR. Strict decoders, such as browsers using OpenH264, may reject the
mismatch. The camera image is real only while the outside panel line is open
(ring or `START_CALL`); otherwise the encoder sends a blue frame.

A video peer can request a keyframe with RTCP PLI/FIR sent to
`video_rtp_port + 1` (default UDP 8003) or with SIP INFO
`application/media_control+xml` `picture_fast_update`. Requests are
rate-limited to one IDR per 500 ms.

## Audio Tuning

The daemon uses direct GADI audio with PCMA/A-law at 8 kHz. The default audio
path is tuned for the Fermax WiBox analog panel, where short street noises can
otherwise be amplified into loud pops:

| Key | Default | Notes |
|-----|---------|-------|
| `audio_input_gain_percent` | `35` | Microphone capture gain. Lower values reduce clipping and loud transient pops from the outside panel. |
| `audio_output_volume_percent` | `50` | Speaker/output volume sent to the intercom audio path. |
| `audio_line_mute_ms` | `900` | Short input mute applied when the intercom line is opened or closed. This masks hardware start/stop transients while RTP timing stays continuous. Values above `3000` ms are clamped. |

The low-level echo/noise processing is aligned with the original Sofia audio
path, but automatic gain control is disabled. Keeping gain fixed avoids boosting
sudden street noises into exaggerated pops.

`video_bitrate_kbps` controls the target bitrate programmed into the D1 H.264
encoder. The runtime default is `4096`; values are clamped between `512` and
`4096` kbps. Higher values can reduce macroblocking, but low light, analog CVBS
noise and client-side decode limits still affect quality.

Advanced H.264 encoder knobs:

| Key | Default | Notes |
|-----|---------|-------|
| `video_gop_n` | `25` | Main stream GOP length. At 25 fps this gives roughly one natural IDR per second. |
| `video_idr_interval` | `1` | IDR interval inside the GK H.264 config. Keep `1` unless testing carefully. |
| `video_brc_mode` | `0` | Bitrate-control mode passed to the GK encoder. `0` is the stable default; `1` has been tested but can exceed the requested bitrate. |
| `video_h264_profile_level_id` | `42e01e` | H.264 `profile-level-id` advertised in SIP and RTSP SDP (six hex digits). The D1 encoder actually emits Main profile level 3.0 (`4d401e`); set that value if a WebRTC peer (Asterisk → browser) rejects or mis-decodes the stream. Invalid values are ignored. |
| `video_rtsp_periodic_idr_ms` | `0` | Extra periodic IDR requests for RTSP. `0` disables them; new RTSP/SIP clients still request one IDR on attach. |

The default GOP/IDR policy is intentionally conservative: use the encoder's
natural GOP (`video_gop_n=25`) and request IDR frames only when a new client
attaches or startup needs one. This avoids spending bitrate on unnecessary RTSP
keyframes every few seconds. Re-enable periodic RTSP IDR only if a downstream
consumer cannot recover after packet loss.

## Video Recording

Recording to file is intentionally disabled by default:

```ini
video_recording_enabled=0
video_recording_path=/tmp/wibox-last-call.h264
video_recording_max_seconds=30
```

At `4096` kbps, 30 seconds is about 15 MiB. That only fits in `/tmp` with little
headroom and must never be written to `/mnt/mtd` or other flash-backed storage.

## Experimental RTSP Stream

The daemon can expose an RTSP/TCP interleaved stream for go2rtc, Frigate or VLC:

```ini
rtsp_enabled=1
rtsp_port=8554
rtsp_auth_user=
rtsp_auth_pass=
```

URL:

```text
rtsp://<wibox-ip>:8554/live
```

Tracks:

```text
video: H264/90000, payload 96
audio: PCMA/8000, payload 8
```

`rtsp_enabled` controls only whether the RTSP service listens. `video_enabled`
still controls whether RTSP advertises and captures video. With
`video_enabled=0`, RTSP remains valid but advertises only the PCMA audio track.
With both `rtsp_enabled=1` and `video_enabled=1`, RTSP advertises H.264 video
and PCMA audio.

The RTSP server accepts clients while idle. When a video client is connected and
global video is enabled, the daemon starts the same D1 H.264 worker used for
SIP video and tees its RTP packets into RTSP. With no active panel call, the
video frames may be blue/static; the stream becomes real panel video when the
outside panel opens its video path during a ring or `START_CALL`.

There is only one video worker. RTSP "preview" means that this worker is running
without a SIP RTP target. During an established SIP call, the daemon attaches
the SIP RTP target to the existing worker with a control command. When the call
ends, the SIP RTP target is cleared; if an RTSP client is still connected, the
worker keeps running and RTSP continues without an encoder restart. The worker
is stopped only when no SIP target is attached and no RTSP video clients remain.

Audio is not owned by the video worker. RTSP clients that negotiated the audio
track start the shared audio engine and receive PCMA RTP packets. During an
established SIP call, the daemon attaches the SIP audio RTP target to that same
engine. When the call ends, only the SIP RTP target is cleared if RTSP clients
are still connected; audio stops after the last RTSP client disconnects and no
SIP target remains.

Optional RTSP Basic authentication is enabled by setting `rtsp_auth_user` or
`rtsp_auth_pass`. Clients then use:

```text
rtsp://<user>:<password>@<wibox-ip>:8554/live
```

RTSP Basic auth is plaintext on the LAN. It prevents accidental unauthenticated
clients; it is not a replacement for network-level isolation.

The RTSP transport and two-way audio below are based on
[cmos486/wibox-media](https://github.com/cmos486/wibox-media).

### Transport

The server sends RTP only interleaved over the RTSP TCP connection. A SETUP
that asks for UDP only (VLC's default) gets `461 Unsupported Transport`, so the
client retries over TCP instead of receiving data it cannot decode. A
level-triggered reconcile in the main loop restarts the video worker when video
clients are connected but no worker runs (go2rtc probes and reconnects within
about a second). Client threads time out on a silent handshake, and a client
slot is reused only after its thread has exited.

### Audio backchannel (two-way audio over RTSP)

| Setting (Home Assistant entity) | Default | Purpose |
|---------------------------------|---------|---------|
| `rtsp_backchannel_enabled` (Video RTSP Audio Backchannel) | `1` | Offer the ONVIF backchannel track. |
| `rtsp_backchannel_requires_line` (Video RTSP Backchannel Requires Open Line) | `1` | Play client audio only while the intercom line is already open. |

The SDP gains a third track, `m=audio 0 RTP/AVP 8`, `a=sendonly`,
`a=control:trackID=2`, but **only for clients that ask for it**: an ONVIF
`Require: ...backchannel` header or a go2rtc User-Agent. Other clients
(Scrypted's RTSP camera, ffmpeg, VLC, the HA generic camera) get the same
two-track SDP as before.

Received PCMA has the RTP CSRC list, extension header (WebRTC sets the X bit)
and padding stripped, goes into a 2 s ring, and a playout thread starts after
200 ms of buffer and writes exact 160-sample frames on its own 8 kHz clock.
The log shows `rtsp: backchannel audio pkt=... peak=...` every 250 packets
(`peak` near 0 means the client sends silence) and, when the client leaves,
`overruns`, `underruns` and `gated` counters.

**The backchannel never opens the building line.** Before each frame the
playout thread asks the daemon:

- while a SIP call's audio is active, the frame is dropped: the SIP call owns
  the speaker, and two writers would garble both;
- with `rtsp_backchannel_requires_line=1`, the frame is dropped unless the
  intercom line is already open: an answered call (which already passed
  `sip_allowed_peers` and the ring guards), the MQTT door-open or snapshot
  panel context, or the opt-in line hold below;
- with `rtsp_backchannel_requires_line=0`, the frame is played whenever no SIP
  call owns the speaker. With the line closed the panel does not hear it.

So in a typical installation the backchannel is useful during a call that is
answered by something other than a SIP client with its own audio (for example
go2rtc/Home Assistant while the line is open), or together with the line hold.
For the HomeKit route, talk-back stays on SIP (see
[HomeKit via Scrypted](homekit_scrypted.md)).

A go2rtc stream definition is enough for go2rtc to find the backchannel:

```yaml
streams:
  wibox: rtsp://<user>:<pass>@<wibox-ip>:8554/live
```

cmos486's [Home Assistant two-way audio guide](https://github.com/cmos486/wibox-media/blob/custom/docs/homeassistant-two-way-audio.md)
(go2rtc, WebRTC, remote access and an intercom card) applies, with one
difference: it assumes viewers open the line automatically. Here that is the
opt-in line hold, which blocks the doorbell while held.

### Optional line hold for RTSP viewers

| Setting (Home Assistant entity) | Default | Purpose |
|---------------------------------|---------|---------|
| `rtsp_intercom_line_enabled` (Video RTSP Viewers Open Intercom Line) | `0` | Send `START_CALL` while RTSP clients are connected. |
| `rtsp_intercom_line_max_seconds` (Video RTSP Intercom Line Max Hold) | `180` | Hard cap (0-3600 s, 0 = no cap). |

Off by default, and it should stay off when anything keeps RTSP open
permanently (Scrypted, an NVR, an always-on go2rtc stream). Holding the line
makes the street panel answer a doorbell press with a busy tone and **the call
never happens** ([Coexistence](coexistence.md)). When enabled:

- the line opens when the first client connects and closes when the last one
  leaves; a line that a SIP or physical call already owns is never closed from
  here;
- if the MCU refuses (`FB 13 01 1F` right after `START_CALL`), retries back
  off: 5 s, 15 s, 60 s, 300 s; a line the panel drops after a healthy period
  (about 95 s) is resumed after 1 s;
- after `rtsp_intercom_line_max_seconds` the line is released and stays
  released until every client has disconnected;
- turning the switch off releases a line held for viewers immediately.

## Audio Capture Health

| Setting (Home Assistant entity) | Default | Purpose |
|---------------------------------|---------|---------|
| `audio_silence_recovery_enabled` (Audio Silence Recovery) | `1` | Restart the audio engine once per silent episode. |
| `audio_silence_reboot_enabled` (Audio Silence Reboot) | `0` | Reboot after three silent checks. |

Based on cmos486/wibox-media. The capture has been seen reporting success
while delivering digital silence (every byte the A-law zero) after an abrupt
daemon kill or board reset. While RTSP audio listeners are connected, the
daemon checks every 5 s how far captured samples move from A-law zero (an
idle bus still shows noise). After 20 s of flat capture:

- **Health** (binary sensor, problem class) turns on and **Health Detail**
  reads `audio input silent`;
- the audio engine is restarted once, if recovery is enabled;
- with reboot enabled, the board reboots after the third fault, but never
  during a SIP call or while the intercom line is open.

Health returns to OK as soon as real samples arrive.

## SIP Peer Scoping

`sip_allowed_peers` limits which hosts may talk SIP to the WiBox. Requests from
other hosts get `403 Forbidden` and their responses are ignored. Set it from Home
Assistant (**SIP Allowed Peers** text entity) or in the config file.
Comma-separated tokens:

| Token | Meaning |
|-------|---------|
| `auto` (default) | the IPv4 host of `outgoing_call_target` (your PBX), **only while outgoing SIP calls are enabled**; with `sip_outgoing_call_enabled=0` it matches no host |
| `192.0.2.40` | one IPv4 address |
| `198.51.100.0/24` | an IPv4 subnet |
| `any` | every host (behaviour before this setting existed) |

Examples:

```ini
# PBX only (default)
sip_allowed_peers=auto
# PBX plus a softphone subnet that calls the WiBox directly
sip_allowed_peers=auto,198.51.100.0/24
```

If `outgoing_call_target` uses a hostname, `auto` cannot be resolved; the daemon
then accepts every peer and logs a warning, so set explicit addresses.

If the WiBox does not call out (`sip_outgoing_call_enabled=0`) and another host
calls in, for example a talk-back server that calls the WiBox after a ring, list
that host explicitly (`sip_allowed_peers=192.0.2.13`). With only `auto` and
outgoing calls disabled every incoming call is rejected; the daemon logs a clear
warning at startup, when either setting changes, and on each rejection. The
warning can also appear once at start-up while Home Assistant replays its
retained settings, when "outgoing off" arrives just before the peer list; the
log line that follows (`MQTT sip_allowed_peers set to ...`) shows the value in
use.

Other rules:

- `OPTIONS` keepalives are still answered for any host.
- ACK, BYE, CANCEL, INFO and re-INVITE must match the current dialog (Call-ID
  and tags). Anything else gets `481` and changes nothing.
- SIP INFO DTMF (`#` opens the door) is only accepted inside an established
  call; an out-of-dialog INFO never unlocks.
- Incoming RTP audio (and RTP DTMF) is only accepted from the call's remote
  address.
- `sip_incoming_calls_enabled=0` (HA switch **SIP Incoming Calls Enabled**)
  declines new incoming INVITEs with `603`; outgoing calls and re-INVITEs are
  unaffected.

### Building-line guards for incoming calls

Answering an incoming INVITE sends `START_CALL`, which occupies the shared
building line (the panel camera turns on and other flats cannot use the line).
Two optional guards refuse new incoming INVITEs with `486 Busy Here` and a log
line; re-INVITEs inside the current call are never affected:

| Setting / HA entity | Default | Effect |
|---------------------|---------|--------|
| `sip_incoming_requires_ring_ms` / **SIP Incoming Requires Ring Within** | `0` (off) | accept a new incoming call only within this many ms after a panel ring (recommended `90000`). A ring stops counting once the handset answers, the panel hangs up or the WiBox hangs up. |
| `sip_incoming_block_after_hangup_ms` / **SIP Incoming Blocked After Hang-up** | `0` (off) | refuse new incoming calls for this many ms after the WiBox itself ended a call (door unlock, panel hang-up, handset). Clients such as HomeKit may re-dial within milliseconds of our BYE; `10000` is a good value. |

### Ringing and failed SIP legs

`media_state=ringing` starts with a panel ring and lasts until the handset
answers (`FB 23`), the panel hangs up, a SIP call is established, or the ring
timeout (`outgoing_call_timeout`) expires. It does not depend on the SIP result:
if the outgoing call fails (e.g. `404` because no SIP client is registered) or
an incoming attempt is cancelled before answer, the ring continues. With
`sip_outgoing_call_enabled=0` no INVITE is sent and the same rules apply.

### Hang-up after door unlock

With `hangup_on_door_unlock=1` (HA switch **Call Hang Up on Door Unlock**), a
door unlock from MQTT (the **Open Door** button or `door/open/set`) during a
SIP call ends the call. A DTMF `#` unlock does not.
`hangup_on_door_unlock_delay_ms` (HA number **Call Hang Up Delay After Door
Unlock**, default `0` = immediately, up to 30 s) keeps the call, and the
visitor's video, for that long first. The delayed hang-up is skipped if that
call already ended.

## Network Endpoints

The custom image exposes small LAN services intended for a trusted home network:

| Endpoint | Default | Auth | Purpose |
|----------|---------|------|---------|
| SSH | TCP 22 | Dropbear password/key auth | administration and recovery |
| SIP | UDP 5060 | source allow-list (`sip_allowed_peers`) | call signaling |
| RTP audio | UDP 8000 | accepted only from the call peer | PCMA media for SIP |
| RTP video | UDP 8002 | none | H.264 media for SIP when `video_enabled=1` |
| RTCP video | UDP 8003 | accepted only from the call peer | PLI/FIR keyframe requests |
| RTSP | TCP 8554 | optional Basic auth | Frigate/go2rtc/VLC stream when `rtsp_enabled=1` |
| Prometheus | TCP 9617 | none | `/metrics` and `/healthz` |
| MQTT | outbound TCP 1883 | broker credentials | Home Assistant integration |

Do not expose SIP/RTP, RTSP or Prometheus directly to the internet. Keep them on
the LAN/VPN, or restrict them with the router/firewall. RTSP Basic auth is useful
for accidental LAN access, but it is not encrypted.

## Intercom Serial

Device:

```text
/dev/ttySGK1
```

Important commands:

```text
START_CALL   FB 14 01 20
STOP_CALL    FB 14 00 1F
OPEN_DOOR    FB 12 01 1E
F1_ON        FB 17 01 23  (F1 button pulse; hall camera switcher while on)
F1_OFF       FB 17 00 22
```

Important incoming frames:

```text
ALARM_REPORT  FB 11 00 1C
PUSH_STATE_0  FB 19 00 24  (call forwarding off)
PUSH_STATE_1  FB 19 01 25  (call forwarding on)
HANG_UP       FB 13 00 1E / FB 13 01 1F
STOP_RING     FB 23 00 2E
```

The daemon logs every raw serial read and publishes UART observability over
MQTT without changing the media state model. `media/state` remains limited to
`idle`, `ringing` and `established`; low-level panel events are exposed as
separate event telemetry.

MQTT topics:

```text
wibox/<hostname>/uart/event  stateless JSON event, not retained
```

Home Assistant discovery adds:

```text
event.wibox_uart_event       stateless UART event entity
```

Example payload:

```json
{
  "event_type": "physical_handset_answered",
  "alias": "PHYSICAL_HANDSET_ANSWERED",
  "raw": "FB 23 00 2E",
  "direction": "in",
  "param": 0,
  "known": true,
  "ts": 1783274400
}
```

Commands sent by the daemon are published on the same topics with
`direction: "out"`, for example `START_CALL`, `STOP_CALL`, `UNLOCK_DOOR` and
`ENABLE_PUSH_STATE`.

Real outside-panel calls must arrive as `ALARM_REPORT`. If pressing the physical
WiBox forward button only produces `PUSH_STATE_0` / `PUSH_STATE_1`, that only
proves the call-forward button is being read. It does not prove the WiBox is
paired to the VDS address. See [Getting Started](getting_started.md#10-doorbell-call-troubleshooting).

See [UART Codes](codes.md) for the full list.

### VDS address

Based on cmos486/wibox-media. The VDS address lives in the MCU. A wrong one
makes doorbell calls vanish without any log line. See
[The VDS Bus](vds-bus.md) for the background.

| Home Assistant entity | Type | Behaviour |
|-----------------------|------|-----------|
| VDS Address | sensor | Last `FB 18 xx` the MCU reported; 250 = none. |
| VDS Address Read | button | Sends `FB 10 04`. Refused while the last report was 250, because on an empty MCU that frame stores address 4. |
| VDS Address Write Armed | switch | Not retained. Lapses after 120 s and after one write. While on, `CMD_RESET` does not reboot. |
| VDS Address Write | number (box) | 0-249. Sends `FB 10 xx` plus a read-back, only while armed. |

Retained commands on these topics are ignored, so nothing is replayed when the
daemon reconnects, and nothing is sent at boot. `FB 10 xx` only stores an
address while the MCU holds none; to change one, arm, press PB2 five times to
clear it, then write the new address.

When address programming (PB2) switches call forwarding off, the daemon turns
it back on when programming mode ends.

## Secondary (Hall) Camera via F1 — Experimental

> **Installation-specific.** This feature is off by default
> (`video_secondary_enabled=0`). Enable it only if your hall camera is wired
> to the F1 auxiliary output (see below). Both settings can be changed from
> Home Assistant (no config file editing needed).

Some Fermax installations have a second camera (for example a hall camera) on
the same video pair as the entrance panel. The WiBox has a single video input,
so the second camera can only be shown by switching the source on the building
line; the RTSP/SIP video stream stays the same and simply shows the other
camera.

Hardware findings on the reference installation:

- The hall camera is a video switcher driven by the **F1** auxiliary output.
  While F1 is on (`FB 17 01 23`) the open line shows the hall camera; F1 off
  (`FB 17 00 22`) returns to the street panel. This is the same as holding the
  indoor monitor's F1 button. The MCU does not echo F1 frames.
- Channel 2 ("PANEL2", `FB 14 11 30`) is **not** the hall camera: while
  channel 1 is open the MCU answers `FB 13 01 1F` (HANG_UP_1) and the call
  ends; when idle it is accepted but shows a blue picture (nothing on
  channel 2). The daemon never sends it.

Behaviour:

- It only acts while the panel line is **already open** (`call_active`: an
  established SIP call, the MQTT open-door context, a manual snapshot context,
  a street camera on demand hold or a developer simulation). It never opens,
  re-opens or closes the line.
  Requests made while the line is idle or only ringing are refused.
- On request the daemon sends F1 ON. After `video_secondary_max_ms` (default
  `5000`, clamped to `1000..15000`; an MQTT payload in milliseconds can shorten
  it but never exceed it) it sends F1 OFF. No `START_CALL`/`STOP_CALL` is sent:
  the main call stays as it is.
- If the line closes first (SIP hang-up, UART hang-up, `STOP_CALL`, handset
  answered) or the daemon shuts down, F1 OFF is sent and the pending revert is
  cancelled, so the relay is never left on. Every daemon start also sends F1
  OFF (`FB 17 00 22`) once after UART init, in case a crash left it on.
  If the timed F1 OFF write fails, `camera/secondary` stays `ON` with reason
  `revert_failed` and F1 OFF is retried when the line closes.
- Only one switch can be active at a time; repeated requests are refused.
- The video worker is asked for an immediate IDR frame on both switches so RTSP
  and SIP viewers update quickly.
- Interaction with the `F1 Function` button (`f1/trigger/set`): the button
  sends a 500 ms F1 ON/OFF pulse and never latches F1 on. If the hall camera is
  active, the button's ON is harmless (F1 is already on) and its OFF is skipped,
  so the hall camera keeps its full duration and its own revert sends the final
  F1 OFF. Pressing `Show Hall Camera` during a button pulse just sends F1 ON
  again (idempotent); the pulse then leaves F1 on for the hall camera.
- No channel-2 door unlock is implemented or exposed.

Configuration (file defaults; Home Assistant overrides them at runtime):

```ini
video_secondary_enabled=0   # 1 enables the MQTT command and the HA button
video_secondary_max_ms=5000 # 1000..15000
```

Home Assistant exposes them as the `Hall Camera Enabled (experimental)` switch
(`camera/secondary/enabled/set` = `ON|OFF`) and the `Hall Camera Duration`
number (`camera/secondary/max_ms/set` = `1000..15000`). Like the other
settings, HA publishes these commands retained, so the last value is replayed
after a daemon or WiBox restart; the accepted (clamped) value is republished on
`camera/secondary/enabled` and `camera/secondary/max_ms`. Turning the switch
off while the hall camera is shown restores the main panel immediately. A new
duration applies to the next request.

MQTT:

```text
wibox/<hostname>/camera/secondary/set     = ON | PRESS | <duration ms>  (command, never retained)
wibox/<hostname>/camera/secondary         = ON | OFF                    (retained state)
wibox/<hostname>/camera/secondary/reason  = retained reason for the last change
```

`camera/secondary/reason` values: `idle`, `active`, `reverted`, `line_closed`,
`revert_failed`, `refused:disabled`, `refused:line_not_open`,
`refused:already_active` and `refused:uart_error`. Retained commands are
ignored so a reconnect cannot replay a switch. When enabled, Home Assistant
discovery adds a `Show Hall Camera` button; when disabled, its retained
discovery config is cleared.

Intended use: keep a SIP call open about 5 s after the door is unlocked (the
Scrypted plugin hangs up N s after unlock, with `hangup_on_door_unlock=0` on the
WiBox), have an automation publish `camera/secondary/set = PRESS` about 5 s
after `door/unlocked`, and let the call end normally afterwards.

### Validation test

1. Turn on `Hall Camera Enabled (experimental)` in Home Assistant.
2. Start an established call with video (for example a SIP call to the WiBox)
   and watch the RTSP stream.
3. Publish `camera/secondary/set = PRESS` **once**.
4. Check that the RTSP image changes to the hall camera for at most 5 s and
   then returns to the entrance panel without the call dropping, and that
   `camera/secondary` goes `ON` → `OFF` with reason `reverted`.
5. End the call normally.

If the image does not change, your installation does not use F1 for the hall
camera (F1 may drive a lift, light or auxiliary door instead): turn
`Hall Camera Enabled (experimental)` off.

## Street Camera On Demand

Off by default (`monitor_enabled=0`). Opens the idle VDS line so the street
panel image reaches RTSP/HomeKit without a ring, like pressing the indoor
monitor's auto switch-on button, for a bounded time.

- `camera/main/set` = `ON` or `PRESS` sends `START_CALL` (`FB 14 01 20`); the
  line is marked active exactly as for any other line owner. After
  `monitor_max_seconds` (default `20`, clamped `5..60`) the daemon sends
  `STOP_CALL` (`FB 14 00 1F`). `OFF` stops early.
- Refused (logged, `wibox_main_camera_refusals_total`) when disabled
  (`refused:disabled`), when the line is already open, a ring is in progress or
  a SIP call exists (`refused:busy`), when a hold is already active
  (`refused:already_active`; a second press does not extend it) or on a UART
  error (`refused:uart_error`).
- Ends early:
  - a ring (`ALARM_REPORT`): `STOP_CALL` at once, then the ring is handled as
    usual (snapshot, SIP call), reason `ring`;
  - the line closed by anyone else (UART hang-up `FB 13 xx`, door-open clear,
    ...): no command, reason `line_closed`;
  - a SIP call established on the held line: the call takes the line over, no
    `STOP_CALL`, reason `handover`; the line closes when the call ends;
  - `OFF`, the feature turned off, or daemon shutdown: `STOP_CALL`.
- The hall camera (F1) works while the street camera holds the line.
- While a hold owns the line, the marker `/tmp/wibox-monitor-line` exists; it
  is removed however the hold ends. If the daemon restarts during a hold
  (crash, watchdog), it finds the marker at start-up and, with no call active,
  sends `STOP_CALL` once so the shared bus is not left busy.

**Shared-bus trade-off.** The VDS bus is shared with the whole building. While
the line is held, other indoor monitors cannot use it and a visitor pressing
the panel may get a busy tone instead of a ring (see
[Coexistence](coexistence.md)). If the MCU does report the ring, the line is
released immediately. Keep the duration short and do not automate frequent
holds.

```ini
monitor_enabled=0       # Street Camera On Demand Enabled (HA switch, config)
monitor_max_seconds=20  # Street Camera On Demand Duration (HA number, 5..60 s)
```

MQTT:

```text
wibox/<hostname>/camera/main/set          = ON | PRESS | OFF   (command, never retained)
wibox/<hostname>/camera/main/state        = ON | OFF           (retained)
wibox/<hostname>/camera/main/reason       = active | timeout | stopped | ring | line_closed |
                                            handover | disabled | shutdown | idle | startup |
                                            refused:<reason>
wibox/<hostname>/camera/main/enabled/set  = ON | OFF           (retained setting)
wibox/<hostname>/camera/main/max_seconds/set = 5..60           (retained setting)
```

After a daemon start, the first MQTT connect publishes retained
`camera/main/state` and `camera/secondary` `OFF` with reason `startup`, so a
stale `ON` from before the restart never survives.

Home Assistant discovery adds the `Show Street Camera` button (always shown;
refused while disabled) and the two settings as configuration entities. A
HomeKit switch can mirror `camera/main/state`; see
[HomeKit Via Scrypted](homekit_scrypted.md#10-street-camera-on-demand).

## Video Status Overlay

Off by default (`video_osd_status_enabled=0`). While the intercom line is
closed, and for a moment after it opens, the SoC encodes a plain blue picture;
SIP, RTSP and HomeKit viewers cannot tell it from a broken camera. With the
overlay on, the encoder's hardware OSD burns a small text band (white on a
semi-opaque black band, top-left, 24 px high) into the H.264 main stream:

| Line state | Band |
| --- | --- |
| Closed | `video_osd_text_idle` (default `No call`) |
| Just opened (any owner: panel/handset `START_CALL`, SIP call, RTSP line hold, street camera on demand) | `video_osd_text_connecting` (default `Connecting camera…`) for `video_osd_connecting_ms` |
| Open, after that time | nothing: the real video stays clean |
| Hall camera switched on or back while open | no change: only real line opens show the connecting text |

```ini
video_osd_status_enabled=0                    # Video Status Overlay (HA switch)
video_osd_connecting_ms=3000                  # Video Status Overlay Connecting Duration (0..15000 ms)
video_osd_text_idle=No call                   # Video Status Overlay Idle Text
video_osd_text_connecting=Connecting camera…  # Video Status Overlay Connecting Text
```

- Texts are UTF-8, at most 32 characters. A text set from Home Assistant is
  trimmed and then rejected if it is longer, is not valid UTF-8 or contains
  control characters; the previous text stays in use and is republished. In
  `sip_media.conf`, longer texts are cut at a character boundary. An empty text shows no band for that state. They are rendered at
  runtime with a built-in 8x8 bitmap font (public-domain font8x8, scaled 2x)
  covering printable ASCII, Latin-1 (`á à â ã ç é ê í ó ô õ ú ü ñ`, uppercase,
  ...) and `…`; anything else is drawn as `?`. Another language only needs the two
  texts changed.
- The panel's analogue signal has no "signal present" indicator in the SDK
  (`adi_vi.h` exposes none), so the connecting text uses a fixed timer.
- The band is drawn on OSD plane 0 / area 0, which belongs to stream 0 (the
  H.264 main stream used by SIP and RTSP). JPEG snapshots (stream 2) stay clean.
- The video worker applies changes from its capture loop; line changes reach it
  through a shared memory page (a few stores, no I/O), so the UART and SIP paths
  never wait on the OSD. With the overlay off the OSD hardware is not touched.
- If any `gadi_osd_*` call fails, the worker logs it once to
  `/tmp/wibox-video-worker.log` (`[OSD] ... failed`) and the overlay stays off
  for the rest of the daemon run; video and calls continue unaffected.
- Cost: about 2 KiB of code and 1.5 KiB of font data, one 4 KiB shared page,
  and up to 52 KiB of transient memory in the video worker while a new band is
  rendered (only when the text or state changes).

MQTT (all retained settings, `entity_category: config`):

```text
wibox/<hostname>/video/osd_status_enabled/set  = ON | OFF
wibox/<hostname>/video/osd_connecting_ms/set   = 0..15000
wibox/<hostname>/video/osd_text_idle/set       = <UTF-8 text, max 32 characters>
wibox/<hostname>/video/osd_text_connecting/set = <UTF-8 text, max 32 characters>
```

## Home Assistant / MQTT

The daemon publishes Home Assistant discovery using MQTT retained config
messages. The entities are grouped into the main **WiBox** device (door,
cameras, call state, snapshot) and three linked sub-devices: **SIP**, **Video**
and **Maintenance**. [Getting Started](getting_started.md#9-home-assistant)
lists them.

![WiBox Home Assistant device](img/homeassistant.png)

Default base topic:

```text
wibox/<hostname>
```

Commands:

```text
wibox/<hostname>/door/open/set = PRESS
wibox/<hostname>/f1/trigger/set = PRESS
wibox/<hostname>/camera/main/set = ON|PRESS|OFF            (street camera on demand)
wibox/<hostname>/camera/main/enabled/set = ON|OFF
wibox/<hostname>/camera/main/max_seconds/set = 5..60
wibox/<hostname>/camera/secondary/set = ON|PRESS|<ms>      (hall camera, only with video_secondary_enabled=1)
wibox/<hostname>/camera/secondary/enabled/set = ON|OFF
wibox/<hostname>/camera/secondary/max_ms/set = 1000..15000
wibox/<hostname>/snapshot/take/set = PRESS
wibox/<hostname>/snapshot/ring_delay_ms/set = 0..5000
wibox/<hostname>/video/enabled/set = ON|OFF
wibox/<hostname>/video/bitrate_kbps/set = 512..4096
wibox/<hostname>/video/osd_status_enabled/set = ON|OFF
wibox/<hostname>/video/osd_connecting_ms/set = 0..15000
wibox/<hostname>/video/osd_text_idle/set = <UTF-8 text, max 32 characters>
wibox/<hostname>/video/osd_text_connecting/set = <UTF-8 text, max 32 characters>
wibox/<hostname>/rtsp/enabled/set = ON|OFF
wibox/<hostname>/rtsp/intercom_line_enabled/set = ON|OFF
wibox/<hostname>/rtsp/intercom_line_max_seconds/set = 0..3600
wibox/<hostname>/rtsp/backchannel_enabled/set = ON|OFF
wibox/<hostname>/rtsp/backchannel_requires_line/set = ON|OFF
wibox/<hostname>/call/outgoing_enabled/set = ON|OFF
wibox/<hostname>/call/target_uri/set = sip:<user>@<host>[:<port>]
wibox/<hostname>/call/timeout_seconds/set = 10..120
wibox/<hostname>/call/hangup_on_door_unlock/set = ON|OFF
wibox/<hostname>/call/hangup_on_door_unlock_delay_ms/set = 0..30000
wibox/<hostname>/call_forward/enabled/set = ON|OFF
wibox/<hostname>/sip/allowed_peers/set = auto|any|A.B.C.D|A.B.C.D/N,...
wibox/<hostname>/sip/incoming_enabled/set = ON|OFF
wibox/<hostname>/sip/incoming_requires_ring_ms/set = 0..600000
wibox/<hostname>/sip/incoming_block_after_hangup_ms/set = 0..60000
wibox/<hostname>/health/audio_silence_recovery/set = ON|OFF
wibox/<hostname>/health/audio_silence_reboot/set = ON|OFF
wibox/<hostname>/vds/address/read/set = PRESS              (not retained)
wibox/<hostname>/vds/address/write_armed/set = ON|OFF      (not retained)
wibox/<hostname>/vds/address/write/set = 0..249            (not retained)
wibox/<hostname>/system/reboot/set = PRESS
wibox/<hostname>/developer/mode/set = ON|OFF
wibox/<hostname>/developer/simulate_ding/set = PRESS                (developer mode only)
wibox/<hostname>/developer/simulate_handset_answered/set = PRESS    (developer mode only)
wibox/<hostname>/developer/simulated_ding_opens_panel/set = ON|OFF
wibox/<hostname>/firmware/update/check/set = PRESS
wibox/<hostname>/firmware/update/install/set = PRESS
wibox/<hostname>/firmware/update/repo/set = <owner>/<repo>
```

Settings changed from Home Assistant are sent as retained `.../set` commands,
so the broker keeps them and replays them every time the daemon connects; the
value in `/mnt/mtd/sip_media.conf` only applies until then. Every command topic
advertised in discovery is subscribed (the host MQTT test checks this; before
this fix `call/hangup_on_door_unlock/set` was not, so that switch did nothing).

State topics:

```text
wibox/<hostname>/media/state                   (idle|ringing|established)
wibox/<hostname>/call/id
wibox/<hostname>/call/event                    (JSON, not retained)
wibox/<hostname>/uart/event                    (JSON, not retained)
wibox/<hostname>/door/unlocked                 (ON, then OFF)
wibox/<hostname>/camera/main/state
wibox/<hostname>/camera/main/reason
wibox/<hostname>/camera/main/enabled
wibox/<hostname>/camera/main/max_seconds
wibox/<hostname>/camera/secondary
wibox/<hostname>/camera/secondary/reason
wibox/<hostname>/camera/secondary/enabled
wibox/<hostname>/camera/secondary/max_ms
wibox/<hostname>/snapshot/image
wibox/<hostname>/snapshot/take/availability
wibox/<hostname>/snapshot/ring_delay_ms
wibox/<hostname>/video/enabled
wibox/<hostname>/video/bitrate_kbps
wibox/<hostname>/video/osd_status_enabled
wibox/<hostname>/video/osd_connecting_ms
wibox/<hostname>/video/osd_text_idle
wibox/<hostname>/video/osd_text_connecting
wibox/<hostname>/rtsp/enabled
wibox/<hostname>/rtsp/intercom_line_enabled
wibox/<hostname>/rtsp/intercom_line_max_seconds
wibox/<hostname>/rtsp/backchannel_enabled
wibox/<hostname>/rtsp/backchannel_requires_line
wibox/<hostname>/call/outgoing_enabled
wibox/<hostname>/call/outgoing_config/availability   (online while outgoing calls are enabled)
wibox/<hostname>/call/target_uri
wibox/<hostname>/call/timeout_seconds
wibox/<hostname>/call/hangup_on_door_unlock
wibox/<hostname>/call/hangup_on_door_unlock_delay_ms
wibox/<hostname>/call_forward/enabled
wibox/<hostname>/sip/allowed_peers
wibox/<hostname>/sip/incoming_enabled
wibox/<hostname>/sip/incoming_requires_ring_ms
wibox/<hostname>/sip/incoming_block_after_hangup_ms
wibox/<hostname>/health/audio_silence_recovery
wibox/<hostname>/health/audio_silence_reboot
wibox/<hostname>/health/state                  (OK|PROBLEM)
wibox/<hostname>/health/detail
wibox/<hostname>/vds/address                   (last FB 18 report, 250 = none)
wibox/<hostname>/vds/address/write_armed
wibox/<hostname>/developer/mode
wibox/<hostname>/developer/simulated_ding_opens_panel
wibox/<hostname>/developer/simulate_ding/availability
wibox/<hostname>/developer/simulate_handset_answered/availability
wibox/<hostname>/system/reboot/availability
wibox/<hostname>/wifi/rssi
wibox/<hostname>/firmware/version
wibox/<hostname>/firmware/commit
wibox/<hostname>/firmware/build_timestamp
wibox/<hostname>/firmware/update/available
wibox/<hostname>/firmware/update/version
wibox/<hostname>/firmware/update/repo
wibox/<hostname>/firmware/update/install/availability
```

`media/state` values:

```text
idle
ringing
established
```

Every call flow has one `call_id`. The retained `call/id` sensor contains the
active identifier and returns to `none` after a terminal event. Repeated rings
while the same flow is active reuse the identifier. A new flow always gets a
new identifier, including after a daemon reboot.

`call/event` is a stateless, non-retained JSON event discovered in Home
Assistant as `event.wibox_call_event`. It correlates physical panel rings,
developer simulations, SIP progress, physical handset answers, UART hangups,
door unlocks and timeouts without adding values to `media/state`.

Example:

```json
{
  "event_type": "physical_handset_answered",
  "call_id": "1a2b3c4d-00000001",
  "sequence": 3,
  "source": "physical_panel",
  "route": "physical_handset",
  "media_state": "idle",
  "reason": "PHYSICAL_HANDSET_ANSWERED",
  "terminal": true,
  "started_at": 1784000000,
  "ts": 1784000004
}
```

The host E2E matrix runs in GitHub Actions and covers answered SIP, disabled
outgoing SIP, immediate SIP failure, timeout, physical handset answer,
developer simulation, repeated ring, UART hangup and direct incoming SIP. The
MQTT integration test separately verifies discovery, retained `call/id` state
and non-retained structured events.

`door/unlocked` is a short pulse: `ON` then `OFF`.

`snapshot/take/set` captures one JPEG frame and publishes it to the MQTT Image
entity at `snapshot/image`. The image payload is base64-encoded JPEG
(`image_encoding=b64`) so Home Assistant can display the latest doorphone
snapshot directly. `snapshot/take/availability` is `offline` while a capture is
running or while `video_enabled=0`, so Home Assistant disables the
`Take Snapshot` button until the worker completes or video is enabled.

Snapshots require `video_enabled=1`. When no video worker is active, snapshots
use the standalone MJPEG path on
`stream_id=0` and capture D1 `688x576`. When RTSP/go2rtc or SIP video is already
active, the daemon keeps the `stream_id=0` H.264 D1 worker running and asks that
same worker to start `stream_id=2` MJPEG at `352x288` for the snapshot. This
avoids a second `/dev/gk_video` owner and keeps the RTSP/SIP video stream alive.
Small initial JPEG frames are discarded so the published snapshot is taken after
the panel video has settled.

Real outside-panel rings (`ALARM_REPORT`) also trigger an automatic snapshot.
The daemon waits for `Snapshot Delay After Ring` (`snapshot/ring_delay_ms`, default
`2000`, range `0..5000 ms`, step `500 ms`), then captures without sending
`START_CALL` or `STOP_CALL`; the physical panel has already opened the video
path for that ring. Manual snapshots still open a temporary panel context
because cold captures without it produce a blue frame.

The `Video Enabled`, `Video RTSP Enabled`, `Video Bitrate`, `SIP Outgoing Call Timeout`
and `Snapshot Delay After Ring` entities are runtime configuration overrides. Without
retained MQTT commands or file overrides, the built-in defaults are
`video_enabled=0`, `rtsp_enabled=0`, `video_bitrate_kbps=4096`,
`outgoing_call_timeout=60` and `ring_snapshot_delay_ms=2000`. The boot default
still comes from
`/mnt/mtd/sip_media.conf` when a key is present, but Home Assistant publishes
these command topics as retained MQTT messages, so the last selected value is
replayed after a daemon or WiBox reboot and takes priority over the file value.
The daemon republishes the accepted/clamped state separately.

Retained MQTT messages are only accepted for configuration topics. Retained
button/action topics such as `door/open/set`, `snapshot/take/set`,
`system/reboot/set`, `firmware/update/check/set` and `firmware/update/install/set`
are ignored so a broker reconnect or daemon restart cannot replay a door unlock,
snapshot, device reboot or firmware update.

`system/reboot/set` is exposed as the `Reboot Device` Home Assistant button.
After one non-retained `PRESS` is accepted, its availability is immediately
published as `offline` and duplicate requests are ignored until the device has
rebooted. The daemon performs `sync()` before requesting the system reboot.

Video resolution is not exposed over MQTT because only D1 `688x576` is currently
validated. If more modes are added, they should be exposed as a closed MQTT
select, never as a free-form text or number input.

`f1/trigger/set` sends a short F1 auxiliary-function pulse (ON, 500 ms, OFF).
On Fermax systems this is not the main door opener; it is intended for
installations wired with an additional F1 relay, for example an auxiliary door,
lights, lift control or (as in the reference installation) a hall camera video
switcher. It never latches F1 on; while the hall camera is active the pulse
leaves F1 on (see the hall camera section).

`developer/simulate_ding/set` writes the configured `ding_message` to
`/tmp/pipe_sip`, equivalent to `echo DING > /tmp/pipe_sip`. By default the
simulated ring only runs the normal ring path (media state, snapshot, SIP
routing, timeout): it does **not** send `START_CALL`, because on a real
building that occupies the shared line and turns the panel camera on with
nobody there. Set `developer_simulated_ding_opens_panel=1` (HA switch
**Developer Simulated DING Opens Panel**) to open the panel context as well, e.g.
on a bench. It does not
duplicate the doorbell logic in the MQTT handler; it triggers the existing local
control-pipe path. The command only runs while `developer/mode` is `ON`; when
developer mode is `OFF`, Home Assistant marks the button unavailable and direct
MQTT commands are ignored. Retained messages on both developer topics are
ignored, and developer mode defaults to `OFF` after daemon restart.

`call_forward/enabled` controls the physical Fermax call-forward/redirect state.
`ON` sends `FB 19 01 25` and should leave the WiBox LED blue. `OFF` sends
`FB 19 00 24` and should leave it green. The same state is updated when the
physical WiBox forward button reports `PUSH_STATE_0` / `PUSH_STATE_1`.

The update install button is only available when an update is available. It is
set unavailable immediately after an install request is accepted.

## Prometheus

If `prometheus_enabled=1`, scrape:

```text
http://<wibox-ip>:9617/metrics
```

Health endpoint:

```text
http://<wibox-ip>:9617/healthz
```

Current metric families:

```text
wibox_info
wibox_uptime_seconds
wibox_health
wibox_mqtt_connected
wibox_call_active
wibox_sip_call_active
wibox_video_active
wibox_video_enabled
wibox_ringing
wibox_rings_total
wibox_calls_started_total
wibox_video_sessions_started_total
wibox_door_unlocks_total
wibox_last_ring_timestamp_seconds
wibox_last_unlock_timestamp_seconds
wibox_wifi_rssi_dbm
wibox_uart_frames_total
wibox_uart_unknown_frames_total
wibox_uart_alarm_reports_total
wibox_uart_hangups_total
wibox_uart_stop_rings_total
wibox_uart_resets_total
wibox_uart_push_state_total
wibox_uart_f1_total
wibox_secondary_camera_switches_total
wibox_secondary_camera_refusals_total
wibox_main_camera_requests_total
wibox_main_camera_refusals_total
```

Some Prometheus gauges expose lower-level runtime state for monitoring even
though Home Assistant intentionally presents only the simpler `media_state`.

The runtime log is `/var/log/wibox-media-daemon.log`. In the production image
`app_watchdog.sh` rotates it to `/var/log/wibox-media-daemon.log.old` at 100 KB.
`/var` is RAM-backed on the WiBox, so this protects RAM usage and does not write
logs to flash.

## Local Test API

The daemon creates a FIFO:

```text
/tmp/pipe_sip
```

Examples:

```sh
echo DING > /tmp/pipe_sip
echo 'UART FB 11 00 1C' > /tmp/pipe_sip
echo 'UART FB 19 00 24' > /tmp/pipe_sip
echo 'AUDIO_TEST 192.0.2.50 4012 5' > /tmp/pipe_sip
echo 'VIDEO_TEST 192.0.2.50 4014 5' > /tmp/pipe_sip
```

`DING` simulates a doorbell from the local control pipe. It runs the same ring
path as a panel ring (`media/state`, outgoing SIP call, ring snapshot,
timeout) but, by default, does not send `START_CALL`: on a real building that
occupies the shared line and turns the panel camera on with nobody there.
Without an open line the ring snapshot shows the blue idle picture. Set
`developer_simulated_ding_opens_panel=1` to open the panel context as well, for
example on a bench.

`UART ...` injects a four-byte serial frame into the same handler used by
`/dev/ttySGK1`. For example, `UART FB 11 00 1C` follows the exact
`ALARM_REPORT` software path used by a real panel ring; that path assumes the
physical panel has already opened the video path.

`AUDIO_TEST` and `VIDEO_TEST` are bounded diagnostics. They start the panel call
context, run media to the supplied IP/port for the requested number of seconds,
then stop the panel context.

## Logs

Runtime log:

```text
/var/log/wibox-media-daemon.log
```

Firmware update log:

```text
/tmp/firmware_update.log
```

Both are RAM-backed and reset on reboot.

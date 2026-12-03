# HomeKit Via Scrypted

This guide connects a WiBox running `wibox-media` to Apple Home through
[Scrypted](https://www.scrypted.app/). The WiBox appears in the Home app as a
doorbell camera with a lock-screen ring notification, live video, two-way audio
and a door-open lock.

It is an alternative to the Home Assistant SIP route (Asterisk + SIP Core)
described in [Runtime](sip_media.md). The firmware is the same; only the client
side changes. Both routes can share the same MQTT broker, but a working install
normally uses one of them for answering calls.

## Contents

1. [Overview](#1-overview)
2. [Comparison With The SIP Route](#2-comparison-with-the-sip-route)
3. [Requirements](#3-requirements)
4. [Network And Firewall](#4-network-and-firewall)
5. [Setup](#5-setup)
6. [Behaviour And Limitations](#6-behaviour-and-limitations)
7. [Troubleshooting](#7-troubleshooting)
8. [Security Notes](#8-security-notes)
9. [Hall Camera (Experimental)](#9-hall-camera-experimental)
10. [Street Camera On Demand](#10-street-camera-on-demand)

## 1. Overview

The WiBox already exposes everything Scrypted needs:

- an RTSP stream (`rtsp://<wibox-ip>:8554/live`, H.264 D1 + PCMA audio);
- MQTT state and commands (`media/state`, `door/unlocked`, `door/open/set`);
- an incoming SIP endpoint that auto-answers and opens the panel line.

Scrypted turns these into one HomeKit doorbell:

| Scrypted device | Built from | Role |
|---|---|---|
| WiBox camera | RTSP Camera plugin, Type = Doorbell | Video and panel audio |
| Ring sensor | MQTT plugin script on `media/state` | Doorbell press (`BinarySensor`, `MotionSensor`) |
| Custom Doorbell Button | Dummy Switch plugin extension on the camera | Copies the ring sensor state to the camera |
| Custom Motion Sensor | Dummy Switch plugin extension on the camera | Optional: starts a HomeKit Secure Video clip on ring |
| Door lock | MQTT plugin script publishing `door/open/set` | Opens the street door from Home |
| WiBox Intercom | Plugin in [`integrations/scrypted-wibox`](../integrations/scrypted-wibox) | Talk-back: SIP call carrying the iPhone microphone |
| HomeKit | HomeKit plugin | Exposes the camera (standalone) and the lock (bridge) |

```mermaid
flowchart LR
    subgraph Building
        Panel[Outside panel] -- bus --> WiBox
    end
    subgraph LAN
        WiBox[WiBox<br/>wibox-media]
        Broker[(MQTT broker<br/>e.g. HA Mosquitto)]
        subgraph Scrypted
            Cam[RTSP Camera<br/>Type = Doorbell]
            Ring[MQTT ring sensor<br/>BinarySensor + MotionSensor]
            Btn[Custom Doorbell Button<br/>Custom Motion Sensor]
            Lock[MQTT door lock]
            Ic[WiBox Intercom plugin]
            HK[HomeKit plugin]
        end
        Hub[Apple home hub<br/>Apple TV / HomePod]
    end
    iPhone[iPhone / iPad / Mac<br/>Home app]

    WiBox -- "RTSP TCP 8554<br/>H.264 + PCMA" --> Cam
    WiBox -- "media/state, door/unlocked" --> Broker
    Broker -- "media/state" --> Ring
    Lock -- "door/open/set" --> Broker
    Broker -- "door/open/set" --> WiBox
    Ring --> Btn --> Cam
    Ic -- "SIP UDP 5060<br/>RTP UDP 8000" --> WiBox
    Cam --- Ic
    Cam --> HK
    Lock --> HK
    HK <--> Hub
    Hub <-->|"Apple relay (remote)"| iPhone
    HK <-->|local| iPhone
```

Ring flow: the panel ring reaches the WiBox as `ALARM_REPORT`. The WiBox
publishes `media/state = ringing`. The Scrypted ring sensor turns on, the
Custom Doorbell Button copies that to the camera, and the HomeKit plugin sends a
doorbell event. The Home app shows a lock-screen notification with a snapshot
and live view.

Talk-back flow: when the user taps the microphone in the live view, HomeKit
calls the WiBox Intercom plugin. The plugin places a SIP call to the WiBox, the
WiBox auto-answers and sends `START_CALL`, and the iPhone microphone goes to the
panel as PCMA RTP. Panel audio keeps flowing through the RTSP audio track.

## 2. Comparison With The SIP Route

| | HomeKit via Scrypted | Home Assistant SIP (Asterisk + SIP Core) |
|---|---|---|
| Remote access | Through the Apple home hub. No VPN, port forward, STUN or TURN | Needs a reachable Asterisk: VPN, or STUN/TURN for RTP behind CGNAT |
| Users and phones | Managed in the Apple Home app (invite people to the home) | SIP extensions and Asterisk config files |
| Ring notification | Native doorbell notification on the lock screen, with snapshot | Home Assistant push plus SIP Core; ringing needs the app in the foreground |
| Video | HomeKit live view; optional HomeKit Secure Video clips | SIP video or HA camera card |
| Two-way audio | Yes, after a ring (WiBox Intercom plugin) | Yes, as a SIP call |
| Door open | HomeKit lock (Face ID / passcode) | HA button or DTMF `#` |
| Platforms | Apple only (iOS, iPadOS, macOS, watchOS) | Any SIP client, any HA client |
| Extra hardware | Apple home hub (Apple TV or HomePod) | None |
| Firmware SIP role | WiBox receives calls (outgoing SIP off) | WiBox calls the SIP target |

## 3. Requirements

### WiBox

- `wibox-media` **v0.19.0** or later (tested with v0.19.1). The SIP scoping and
  ring guards, the hall and street camera commands and the status overlay
  used below first appeared in v0.19.0.
- MQTT configured and connected to a broker (see [Runtime](sip_media.md#home-assistant--mqtt)).
- These settings, from Home Assistant switches, retained MQTT
  (`wibox/<device-id>/.../set`) or `/mnt/mtd/sip_media.conf`:

| Setting | Value | Why |
|---|---|---|
| `video_enabled` | `1` (`Video Enabled` ON) | H.264 video in RTSP |
| `rtsp_enabled` | `1` (`Video RTSP Enabled` ON) | Scrypted reads `rtsp://<wibox-ip>:8554/live` |
| `rtsp_auth_user` / `rtsp_auth_pass` | a dedicated user and a random password | Scrypted keeps the stream open 24/7 |
| `video_bitrate_kbps` | `2048` | Enough for D1; the stream runs continuously |
| `sip_outgoing_call_enabled` | `0` (`SIP Outgoing Call Enabled` OFF) | No SIP target exists; a ring still publishes `ringing` |
| `hangup_on_door_unlock` | `0` (`Call Hang Up on Door Unlock` OFF) | Only when the plugin's **Hang Up After Door Unlock** delay is used |
| `sip_allowed_peers` | the Scrypted host IP (`SIP Allowed Peers`) | With outgoing SIP off, `auto` matches no host, so Scrypted's calls would get `403` |
| `sip_incoming_requires_ring_ms` | `90000` (`SIP Incoming Requires Ring Within`) | Firmware-side ring guard: no talk-back call opens the line outside a ring |
| `sip_incoming_block_after_hangup_ms` | `10000` (`SIP Incoming Blocked After Hang-up`) | Refuses the HomeKit re-dial right after the WiBox hangs up |

`rtsp_auth_*` are file-only settings. After editing `/mnt/mtd/sip_media.conf`,
restart the daemon (`killall wibox-media-daemon`; the watchdog starts it again)
and check the log for:

```text
rtsp: listening on rtsp://0.0.0.0:8554/live video=1 auth=1
```

With `sip_outgoing_call_enabled=0`, `media/state` stays `ringing` until the
handset answers or `outgoing_call_timeout` expires. Firmware before this change,
with outgoing SIP on and no SIP client registered, ended `ringing` after about
60 ms when the target answered `404`; now the ring continues. The ring sensor
script below handles both cases.

### Scrypted

- Scrypted **0.147** or later (tested with 0.147.0).
- Plugins: **RTSP Camera**, **MQTT** (tested with 0.0.87), **Dummy Switch**
  (`@scrypted/dummy-switch`, provides Custom Doorbell Button and Custom Motion
  Sensor), **HomeKit**, and **WiBox Intercom** from this repository.
- Node.js and npm on the machine you deploy the plugin from.

### Apple

- An Apple home hub (Apple TV or HomePod) for remote access, notifications away
  from home and HomeKit Secure Video.
- iCloud+ for HomeKit Secure Video (optional).
- iPhone, iPad or Mac with the Home app.

### MQTT

- A broker account for Scrypted. With the Home Assistant Mosquitto add-on, create
  a non-administrator, local-only Home Assistant user (Settings → People → Users)
  and use its **username** (login name), not its display name. Any broker works.

## 4. Network And Firewall

Example layout, with the WiBox isolated on an IoT VLAN:

| Host | Example address | VLAN |
|---|---|---|
| Scrypted | `192.0.2.10` | servers |
| MQTT broker | `192.0.2.20` | servers |
| WiBox | `203.0.113.50` | IoT |
| Apple home hub, iPhones | `198.51.100.x` | trusted |

Rules (allow, with return traffic for established flows):

| From | To | Port | Purpose |
|---|---|---|---|
| Scrypted | WiBox | TCP 8554 | RTSP video and audio |
| Scrypted | WiBox | UDP 5060 | SIP talk-back (WiBox Intercom) |
| Scrypted | WiBox | UDP 8000 | Talk-back RTP (fixed in the WiBox answer SDP) |
| WiBox | broker | TCP 1883 | MQTT |
| Scrypted | broker | TCP 1883 | MQTT |
| Apple home hub, iPhones | Scrypted | HomeKit (mDNS + HAP ports) | Usually same-VLAN or mDNS reflection |

No WiBox → Scrypted rule is needed. The plugin uses symmetric RTP (it sends from
the port it advertises), so WiBox SIP replies and RTP are return traffic.

HomeKit needs mDNS between Scrypted, the home hub and the iPhones. If they are on
different VLANs, enable mDNS reflection and allow the HomeKit ports that the
Scrypted HomeKit plugin shows for each accessory.

The SIP route rules (WiBox ↔ Asterisk SIP/RTP, phones → Asterisk RTP) are not
needed for this route. Remove them if you retire the SIP route
(see [Retiring The SIP Route](#59-retiring-the-sip-route)).

## 5. Setup

Placeholders: `<wibox-ip>`, `<scrypted-ip>`, `<broker-ip>`, `<device-id>` (the
WiBox MQTT id, as in `wibox/<device-id>/media/state`).

### 5.1 WiBox

1. Turn on `Video Enabled` and `Video RTSP Enabled` in Home Assistant (or publish
   retained `ON` to `wibox/<device-id>/video/enabled/set` and
   `wibox/<device-id>/rtsp/enabled/set`).
2. Edit `/mnt/mtd/sip_media.conf`:

   ```ini
   rtsp_auth_user=<rtsp-user>
   rtsp_auth_pass=<random-password>
   video_bitrate_kbps=2048
   ```

3. Restart the daemon and check `auth=1` in the log (see [Requirements](#wibox)).
4. Turn `SIP Outgoing Call Enabled` OFF (`wibox/<device-id>/call/outgoing_enabled/set` = `OFF`, retained).
5. Set `SIP Allowed Peers` to `<scrypted-ip>`, `SIP Incoming Requires Ring Within`
   to `90000` and `SIP Incoming Blocked After Hang-up` to `10000` (SIP device in
   Home Assistant). Without the peer, the WiBox answers Scrypted's talk-back calls
   with `403`.
6. If you will use the plugin's door-unlock delay (5.7), turn `Call Hang Up on Door Unlock`
   OFF (`wibox/<device-id>/call/hangup_on_door_unlock/set` = `OFF`, retained).

Expected: an RTSP client sees a **blue** image while nobody is at the door.
That is normal (see [Video Windows](#video-windows)).

### 5.2 Camera

1. Scrypted → Install Plugin → **RTSP Camera**.
2. Add Device → RTSP Camera. In **Settings → RTSP Camera → RTSP Stream URL** enter
   `rtsp://<rtsp-user>:<random-password>@<wibox-ip>:8554/live` and save. Do not put the
   URL in the device name.
3. **Edit → Type = Doorbell** and save, **before** HomeKit pairing. A camera paired
   as Camera stays a plain camera in Home and receives no doorbell events. Fixing it
   needs a re-pair (5.5).

### 5.3 Ring Sensor (MQTT)

1. Scrypted → Install Plugin → **MQTT**. Leave the plugin-level MQTT Broker section
   empty.
2. MQTT plugin → MQTT Devices → **Add MQTT Device** → template `empty-script.ts`,
   name it, for example, `Doorbell Ring`.
3. Device → Settings → General:
   - **Subscription URL**: `mqtt://<broker-ip>:1883/wibox/<device-id>/`. The
     trailing `/` is required: the plugin concatenates this path with the topic
     names in the script.
   - Username and password of the Scrypted broker account. Save.
4. Replace the script box content, save, and press ▶:

   ```js
   // Ring sensor: media/state = ringing -> BinarySensor (doorbell) + MotionSensor (HKSV).
   // Turns on 2 s after the ring so the HomeKit snapshot shows the panel image,
   // then holds for 30 s.
   const ON_DELAY_MS = 2000;
   const HOLD_MS = 30000;
   let onTimer, offTimer;

   mqtt.subscribe({
     'media/state': value => {
       if (value.text !== 'ringing') return;
       if (onTimer || device.binaryState) return;   // ignore repeats during one ring
       onTimer = setTimeout(() => {
         onTimer = undefined;
         device.binaryState = true;
         device.motionDetected = true;
         clearTimeout(offTimer);
         offTimer = setTimeout(() => {
           device.binaryState = false;
           device.motionDetected = false;
         }, HOLD_MS);
       }, ON_DELAY_MS);
     },
   });

   mqtt.handleTypes(ScryptedInterface.BinarySensor, ScryptedInterface.MotionSensor);
   ```

5. Plugins → MQTT → **Restart Plugin**. After every script change, restart the MQTT
   plugin; otherwise the old script instance keeps running next to the new one.
6. Device → Log must show `mqtt client connected` and a `media/state` message
   (`idle`, the retained value).

Why the timings:

- **2 s ON delay**: HomeKit takes the notification snapshot when the doorbell event
  arrives. The panel video reaches the WiBox shortly after the ring. Firing at once
  gives a blue snapshot; 2 s matches the firmware's own `ring_snapshot_delay_ms`.
- **Hold**: the HomeKit plugin sends the doorbell press only if `binaryState` is
  still `true` when its listener runs. A sub-100 ms pulse (outgoing SIP on, target
  answers 404) is read as `false`, and no notification arrives. A minimum of 5 s
  works for notifications; 30 s also keeps the HKSV motion window and the
  plugin's ring guard aligned with the ring.

### 5.4 Doorbell Button

1. Scrypted → Install Plugin → **Dummy Switch**.
2. Camera → Extensions → enable **Custom Doorbell Button** and **HomeKit** (leave the
   MQTT extension off on the camera).
3. Camera → Custom Doorbell Button → **Doorbell Button** = the ring sensor → save.
4. Plugins → **Dummy Switch → Restart Plugin**. The mixin attaches its listener only
   when it is created, so the selection does nothing until the plugin reloads.
5. Check: on a test ring (7.1), Camera → Events shows `binaryState: true`.

### 5.5 HomeKit Pairing

1. Camera → HomeKit → Pairing → **Standalone Accessory Mode** on. Cameras perform
   better as standalone accessories than behind the Scrypted bridge.
2. Plugins → HomeKit → **Restart Plugin**. The pairing code then appears under
   Camera → HomeKit → Pairing.
3. Home app → + → Add Accessory → scan the code. The accessory must show a
   **doorbell** icon. If it shows a camera icon, the Type was not Doorbell: re-pair.
4. In the wizard, set Streaming for "At Home" and "Away" to **Stream** for now
   (see 5.8 for recording).

Re-pair procedure (needed after changing the Type, or when the accessory is stale):

1. Camera → HomeKit → Pairing → Reset Pairing: type `RESET` and save.
2. Restart the HomeKit plugin.
3. Home app → the camera → settings → **Remove Camera From Home**.
4. Add it again with the new code.

Change streaming later in the Home app: camera live view → ⋯ → Camera Settings →
Streaming & Recording.

### 5.6 Door Lock

1. MQTT plugin → Add MQTT Device → `empty-script.ts`, for example `Street Door`.
   General: the same Subscription URL and credentials as the ring sensor.
2. Script:

   ```js
   // Street door lock: Unlock -> door/open/set (same command as the HA "Open Door" button).
   // Follows door/unlocked, so a door opened from HA or DTMF is also shown.
   device.lockState = 'Locked';
   let relock;

   function showUnlocked() {
     device.lockState = 'Unlocked';
     clearTimeout(relock);
     relock = setTimeout(() => device.lockState = 'Locked', 3000);
   }

   mqtt.subscribe({
     'door/unlocked': value => {
       if (value.text === 'ON') showUnlocked();
     },
   });

   mqtt.handleTypes(ScryptedInterface.Lock);

   export default {
     async unlock() {
       await mqtt.publish('door/open/set', 'PRESS');   // not retained: the WiBox ignores retained buttons
       showUnlocked();
     },
     async lock() {
       device.lockState = 'Locked';
     },
   };
   ```

3. Edit → **Type = Lock** (without it, the HomeKit extension is not offered) →
   Extensions → HomeKit on (bridge mode is fine) → restart the MQTT and HomeKit
   plugins.
4. In the Home app, put the lock in the same room as the doorbell. It then appears
   under the doorbell live view's nearby accessories. HomeKit asks for Face ID or the
   passcode to unlock.

### 5.7 WiBox Intercom Plugin (Talk-Back)

1. Open the firewall for UDP 5060 and 8000 ([Network](#4-network-and-firewall)).
2. Build and deploy from a checkout of this repository:

   ```sh
   cd integrations/scrypted-wibox
   npm ci
   npm test
   npx scrypted login <scrypted-ip>
   npm run scrypted-deploy <scrypted-ip>
   ```

3. Camera → Extensions → **WiBox Intercom** on. In the WiBox Intercom group:

   | Setting | Value |
   |---|---|
   | WiBox Host | `<wibox-ip>` |
   | Allow talk only after a ring | on (default) |
   | Ring Window | 90 s (default) |
   | Door Lock Device | the lock from 5.6 |
   | Hang Up After Door Unlock | 5 s (default) |

4. Restart the HomeKit plugin. The microphone button appears in the live view. A
   standalone accessory normally needs no re-pair; if the button does not appear,
   re-pair (5.5).

Ring guard: answering opens the shared building line, so talk-back is allowed only
within **Ring Window** seconds after this doorbell rang. Opening the live view alone
never calls the WiBox.

Door-unlock hang-up: when the lock reports `Unlocked` during a talk session, the
plugin keeps the call for **Hang Up After Door Unlock** seconds (so you see the
visitor go in), then hangs up and frees the line. Turn the WiBox
`Call Hang Up on Door Unlock` switch OFF for this. With it ON, the WiBox ends the
call itself after `Call Hang Up Delay After Door Unlock` (`0` = at once). That
firmware delay applies to MQTT unlocks, which include the HomeKit lock (it
publishes `door/open/set`), so it can replace the plugin delay when you do not use
the hall camera step ([9](#9-hall-camera-experimental)).

See the [plugin README](../integrations/scrypted-wibox/README.md) for every setting.

### 5.8 HomeKit Secure Video Clip On Ring (Optional)

Records a short clip in iCloud on each ring. Needs a home hub and iCloud+.

1. The ring sensor already exposes `MotionSensor` (5.3).
2. Camera → Extensions → enable **Custom Motion Sensor** → Motion Sensor = the ring
   sensor → save → restart the Dummy Switch plugin.
3. Restart the HomeKit plugin.
4. Home app → camera → Camera Settings → Streaming & Recording: set "At Home" and
   "Away" to **Stream & Allow Recording**. With "Stream" only, nothing is recorded.
   Do **not** use "Detect Activity": in that mode the live view is not available.
5. Recording options: record when motion is detected (the ring is the only motion
   source here).

### 5.9 Retiring The SIP Route

If this route replaces Asterisk + SIP Core:

- WiBox: `SIP Outgoing Call Enabled` OFF (5.1). Incoming SIP stays: the plugin uses it.
- Home Assistant: remove SIP Core (and its HACS resource), the Asterisk add-on and
  its config, and any TURN credential automation.
- Firewall: delete WiBox ↔ Asterisk SIP/RTP and phone → Asterisk RTP rules. Keep
  Scrypted → WiBox TCP 8554 / UDP 5060 / UDP 8000 and WiBox → broker MQTT.
- Revoke any TURN service keys created for the SIP route.

## 6. Behaviour And Limitations

### Video Windows

The WiBox captures whatever video is on the building line. It shows real video
only when the panel drives the line:

| Situation | Real video | Line opened by the WiBox |
|---|---|---|
| Idle, live view open | No, blue image | No |
| Ring (until handset answer or timeout) | Yes | No |
| Indoor monitor camera button pressed | Yes, for a few seconds | No |
| Talk-back call (plugin) | Yes, while the call lasts | Yes, `START_CALL` |

RTSP and HomeKit viewing never send `START_CALL`. An idle blue image is expected,
not a fault.

The firmware has an opt-in **Video RTSP Viewers Open Intercom Line** switch
(`rtsp_intercom_line_enabled`, off by default). **Keep it off with Scrypted.**
Scrypted keeps the RTSP stream open around the clock, so the line would be held
whenever the cap allows it, and while it is held the street panel answers a
doorbell press with a busy tone and no call happens
([Coexistence](coexistence.md)).

### Shared Building Line

The bus is shared by every flat. `START_CALL` occupies it, and the WiBox sends it
only when:

- the plugin's SIP call is answered (talk-back after a ring);
- a manual snapshot (`Take Snapshot`) or `AUDIO_TEST` / `VIDEO_TEST` runs;
- the simulated `DING` runs with `developer_simulated_ding_opens_panel=1`
  (off by default);
- the street camera is requested on demand ([10](#10-street-camera-on-demand)),
  for a bounded time;
- the opt-in RTSP line hold is on (keep it off with Scrypted, see above).

Keep it that way: do not disable the ring guard, and do not automate snapshots or
simulated rings. A real ring snapshot does not open the line.

### Notification Latency

The ring notification arrives about 2–3 s after the press: the 2 s ON delay plus
MQTT and HomeKit delivery. Through the home hub, away from home, add the Apple
relay delay. The delay buys a real snapshot instead of a blue one.

### Talk-Back

- Only after a ring, within the Ring Window (default 90 s).
- After a WiBox hang-up or a door unlock, the ring is used up, and new calls are
  refused for 10 s even with the ring guard off. HomeKit restarts talk-back
  immediately after a remote hang-up; this rule stops that redial from re-opening
  the line.
- Panel → iPhone audio comes from RTSP, so it has the RTSP + HomeKit transcoding
  delay (A-law → Opus).
- If the handset in the flat answers first, the panel line belongs to the handset.
- The firmware also offers an ONVIF RTSP audio backchannel for go2rtc (see
  [Runtime](sip_media.md#audio-backchannel-two-way-audio-over-rtsp)). Scrypted's
  RTSP camera does not request it, so its stream is unchanged, and talk-back here
  stays on SIP. During the plugin's SIP call the SIP audio owns the speaker and
  any backchannel audio is dropped.

## 7. Troubleshooting

### 7.1 Safe Test Method

Test Scrypted and HomeKit without touching the building line. Publish to the
broker what the WiBox publishes on a ring, retained like the WiBox does:

```sh
mosquitto_pub -h <broker-ip> -u <user> -P <password> -r \
  -t wibox/<device-id>/media/state -m ringing
sleep 5
mosquitto_pub -h <broker-ip> -u <user> -P <password> -r \
  -t wibox/<device-id>/media/state -m idle
```

Expected: the ring sensor turns on after 2 s, the camera shows `binaryState: true`,
and the Home app shows a doorbell notification (with a blue snapshot, since the
panel is not sending video).

**Do not use the simulated `DING`** (`echo DING > /tmp/pipe_sip` or the developer
`Developer Simulate Ding` button) for routine tests on firmware before v0.19.0.
There it sends `START_CALL` to open the panel context, which occupies the shared
line and keeps the panel camera on for a while. From v0.19.0 it only does that
when **Developer Simulated DING Opens Panel** is ON.

Talk-back cannot be tested this way unless the ring guard sees the ring, and it
then opens the real line. Test it at a real ring.

### 7.2 Symptoms

| Symptom | Cause | Fix |
|---|---|---|
| Home shows a camera, not a doorbell; no ring notifications | Camera Type was not Doorbell when paired | Set Type = Doorbell, then re-pair (5.5) |
| Ring sensor never changes; log shows topics like `wibox/<device-id>media/state` | Subscription URL without trailing `/` | Use `mqtt://<broker-ip>:1883/wibox/<device-id>/` |
| MQTT log keeps retrying `127.0.0.1:1883` | Stale client from an earlier config | Restart the MQTT plugin |
| Two reactions per ring after a script edit | Old script still running | Restart the MQTT plugin after every script change |
| Ring sensor turns on, camera Events show nothing | Doorbell Button selected but mixin not reloaded | Restart the Dummy Switch plugin |
| Camera shows `binaryState: true`, no notification | Pulse too short (outgoing SIP on and `404`) | Use the script in 5.3 (hold ≥ 5 s) |
| Notification snapshot is blue at a real ring | Event sent before the panel video arrived | Keep the 2 s ON delay |
| Live view is blue | Idle line, as designed | See [Video Windows](#video-windows) |
| Lock not offered to HomeKit | Device Type is not Lock | Edit → Type = Lock, restart MQTT and HomeKit plugins |
| No microphone button | HomeKit plugin built the accessory before the mixin | Restart the HomeKit plugin; re-pair if still missing |
| Talk fails: `talkback refused: no doorbell ring seen yet` | Ring guard, no ring | Expected outside a ring |
| Talk fails: `outside the 90s ring window` | Ring too old | Expected; raise Ring Window only if needed |
| Talk fails: `the WiBox ended the call less than 10 s ago` | Redial after a hang-up | Expected; needs a new ring |
| Talk-back times out (`INVITE timeout`) | UDP 5060 blocked, or wrong WiBox Host | Check firewall and host |
| Talk-back connects but the panel hears nothing | UDP 8000 blocked, or Local IP wrong behind NAT | Open UDP 8000; set Local IP Override |
| Call ends the moment the door opens | WiBox `Call Hang Up on Door Unlock` ON | Turn it OFF when using the plugin delay |
| No HKSV clips | Streaming mode is "Stream" | Set "Stream & Allow Recording" (5.8) |
| No live view, only events | Streaming mode is "Detect Activity" | Use "Stream" or "Stream & Allow Recording" |
| RTSP `401` in Scrypted | Wrong `rtsp_auth_*` in the URL | Match `/mnt/mtd/sip_media.conf`; restart the daemon after edits |

### 7.3 Logs

WiBox daemon log (`/var/log/wibox-media-daemon.log`, RAM-backed):

```text
rtsp: listening on rtsp://0.0.0.0:8554/live video=1 auth=1    # RTSP up with auth
UART code received: ALARM_REPORT [FB 11 00 1C]                # real ring
DING detected from serial alarm
Outgoing SIP call disabled - keeping media_state=ringing only  # outgoing SIP off
Snapshot ... capturing without temporary panel context         # ring snapshot, line not opened
Call established - sending START_CALL to intercom             # talk-back answered
Established call terminated - sending STOP_CALL to intercom   # talk-back ended
Unlocking door from mqtt                                       # lock used
Physical handset answered - ending remote ringing state        # flat handset answered
MQTT sip_outgoing_call_enabled set to 0
MQTT hangup_on_door_unlock set to 0
```

An RTSP client connecting or disconnecting produces no `START_CALL` line. If you
see `START_CALL` without a talk-back, look for a simulated `DING`, manual
snapshot or test command just before it.

Scrypted logs:

- Ring sensor device → Log: `mqtt client connected`, `mqtt message media/state ringing`.
- Camera → Events: `binaryState: true` on a ring.
- Camera → Log (WiBox Intercom lines):

  ```text
  doorbell ring seen; talkback allowed for 90 seconds
  talkback starting -> sip:wibox@<wibox-ip>:5060
  SIP: -> BYE (stopIntercom)
  door unlocked during talk session; hanging up in 5s
  WiBox ended the call; talkback disabled until the next ring
  WiBox talkback refused: ...
  ```

- HomeKit plugin → Log: `intercom failed to start` when the plugin refused talk-back.

## 8. Security Notes

- **RTSP**: enable Basic auth (`rtsp_auth_user`, `rtsp_auth_pass`) with a random
  password. It is plaintext on the LAN, so also restrict TCP 8554 to the Scrypted
  host.
- **SIP has no authentication.** Anyone who can reach UDP 5060 can call the WiBox,
  and an answered call opens the building line. Allow UDP 5060 and 8000 only from
  the Scrypted host, and set `SIP Allowed Peers` to the Scrypted host IP: the
  WiBox then answers `403` to every other host
  ([SIP Peer Scoping](sip_media.md#sip-peer-scoping)).
- **MQTT**: use a dedicated, non-administrator broker account for Scrypted and
  another for the WiBox. Anyone who can publish `door/open/set` can open the door;
  restrict broker ACLs if your broker supports them.
- **Door lock**: HomeKit requires device authentication to unlock. Share the home
  only with people who may open the door; Home app permissions apply.
- Never expose RTSP, SIP, RTP or the broker to the internet. Remote access goes
  through the Apple home hub.

## 9. Hall Camera (Experimental)

Some buildings have a second (hall) camera on the same line. When the indoor
monitor shows it, the WiBox already captures it, so it appears in the same
HomeKit live view without extra setup.

Where the hall camera is a video switcher on the F1 auxiliary output, the WiBox
can switch to it itself. Turn on `Hall Camera Enabled (experimental)` (Video
device in Home Assistant). Then `camera/secondary/set` = `PRESS` turns F1 on for
`Hall Camera Duration` (default 5 s) and back off. It works only while the line
is already open (a talk-back call or a street camera hold); otherwise the
firmware refuses it and nothing reaches the line. Check your installation with
the [validation test](sip_media.md#validation-test) first: on some buildings F1
drives a light, a lift or another door instead. Channel 2 (`PANEL2`, frame
`FB 14 11 30`) is not the hall camera and ends an open call; the daemon never
sends it.

### Hall Camera Switch

1. MQTT plugin → Add MQTT Device → `empty-script.ts`, for example
   `Hall Camera`. General: the same Subscription URL and credentials as the
   ring sensor.
2. Script:

   ```js
   // Hall camera: switch -> camera/secondary/set, state <- camera/secondary.
   device.on = false;

   mqtt.subscribe({
     'camera/secondary': value => {
       device.on = value.text === 'ON';
     },
   });

   mqtt.handleTypes(ScryptedInterface.OnOff);

   export default {
     async turnOn() {
       await mqtt.publish('camera/secondary/set', 'PRESS');   // refused unless the line is open
     },
     async turnOff() {
       device.on = false;   // the WiBox switches back by itself after Hall Camera Duration
     },
   };
   ```

3. Edit → **Type = Switch** → Extensions → HomeKit on (bridge mode is fine) →
   restart the MQTT and HomeKit plugins. Put it in the same room as the doorbell.

During a talk-back call, turn it on from the live view's nearby accessories. It
turns off by itself when the WiBox switches back (`camera/secondary` `OFF`, reason
`reverted`).

### Show The Hall After Opening The Door

To watch the visitor go in, and then see the hall, in the same live view: the
lock opens the door, shows the hall camera 5 s later, and the plugin hangs up
after both.

1. Replace the door lock script (5.6) with:

   ```js
   // Street door lock + hall camera: unlock -> door/open/set, hall camera 5 s later.
   device.lockState = 'Locked';
   let relock, hall;

   function showUnlocked() {
     device.lockState = 'Unlocked';
     clearTimeout(relock);
     relock = setTimeout(() => device.lockState = 'Locked', 3000);
   }

   mqtt.subscribe({
     'door/unlocked': value => {
       if (value.text === 'ON') showUnlocked();
     },
   });

   mqtt.handleTypes(ScryptedInterface.Lock);

   export default {
     async unlock() {
       await mqtt.publish('door/open/set', 'PRESS');
       showUnlocked();
       clearTimeout(hall);
       hall = setTimeout(() => mqtt.publish('camera/secondary/set', 'PRESS'), 5000);
     },
     async lock() {
       device.lockState = 'Locked';
     },
   };
   ```

2. Doorbell camera → WiBox Intercom → **Hang Up After Door Unlock** = `11` s
   (5 s street, 5 s hall, 1 s margin).
3. WiBox: `Call Hang Up on Door Unlock` OFF, so the firmware does not end the
   call first.

If no call is open when the door opens (for example, opened from Home without
talking), the hall request is refused and nothing happens on the line.

## 10. Street Camera On Demand

HomeKit only shows the panel image while the VDS line is open. To look at the
street without a ring, turn on `Street Camera On Demand Enabled` in Home
Assistant (or `monitor_enabled=1`) and add a switch that drives
`camera/main/set`. The Home Assistant **Show Street Camera** button sends
`PRESS` to the same topic, with the same effect as `ON`. The WiBox opens the line for `monitor_max_seconds` (default
20 s, 5-60) and closes it itself; the switch follows `camera/main/state`, so it
turns off on its own when the hold ends (timeout, ring, hang-up, SIP call).

The bus is shared with the whole building: while the line is held, other
indoor monitors cannot use it and a visitor pressing the panel may get a busy
tone. The WiBox releases the line at once when a ring is reported, and refuses
to open it while the line, a ring or a SIP call is in progress. Keep the
duration short.

1. MQTT plugin → Add MQTT Device → `empty-script.ts`, for example
   `Street Camera`. General: the same Subscription URL and credentials as the
   ring sensor.
2. Script:

   ```js
   // Street camera on demand: switch -> camera/main/set, state <- camera/main/state.
   device.on = false;

   mqtt.subscribe({
     'camera/main/state': value => {
       device.on = value.text === 'ON';
     },
   });

   mqtt.handleTypes(ScryptedInterface.OnOff);

   export default {
     async turnOn() {
       await mqtt.publish('camera/main/set', 'ON');    // not retained: the WiBox ignores retained commands
     },
     async turnOff() {
       await mqtt.publish('camera/main/set', 'OFF');
     },
   };
   ```

3. Edit → **Type = Switch** → Extensions → HomeKit on (bridge mode is fine) →
   restart the MQTT and HomeKit plugins.
4. Put the switch in the same room as the doorbell. Turn it on, then open the
   doorbell live view. If it turns straight off, check `camera/main/reason`
   (`refused:disabled`, `refused:busy`, ...).

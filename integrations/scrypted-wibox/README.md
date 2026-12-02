# WiBox Intercom (Scrypted plugin)

Adds two-way-audio talkback (`Intercom`) to an existing Scrypted camera for a Fermax WiBox
running the `wibox-media` firmware. It works as a mixin, so the camera device and its HomeKit
pairing stay as they are.

This plugin is one part of the HomeKit route. The complete setup (camera, ring sensor, door
lock, HomeKit pairing, network rules and troubleshooting) is in
[HomeKit via Scrypted](../../docs/homekit_scrypted.md).

Talkback places a SIP call to the WiBox (`sip:wibox@<host>:5060`, UDP, no auth) and sends
PCMA (payload type 8), 8 kHz mono, 20 ms (160-byte) RTP packets. The WiBox auto-answers, and
answering opens the panel line (MCU `START_CALL`). The call ends with BYE (`STOP_CALL`) when
the talk session stops. Panel audio still reaches the iPhone through the camera's RTSP audio
track. RTP that the WiBox sends on the SIP call is received and dropped.

## Build and deploy

```sh
npm ci
npm test               # fake WiBox UA on 127.0.0.1
npm run build          # out/plugin.zip (used by deploy) + dist/plugin.zip (production)
npx scrypted login <scrypted-ip>
npm run scrypted-deploy <scrypted-ip>
```

`npm test` compiles `src/wibox-sip.ts`, `src/ring-guard.ts` and `test/` into `.test-out/`
and runs them with `node --test`. The ffmpeg tests are skipped when `ffmpeg` is not in `PATH`.

## Enable it on the camera

1. In Scrypted, open the WiBox camera (an RTSP Camera with Type = Doorbell).
2. In **Extensions**, enable **WiBox Intercom**.
3. Fill in the **WiBox Intercom** settings group. At minimum, set the **WiBox Host**.
4. Restart the HomeKit plugin (see [HomeKit notes](#homekit-notes)).

## Settings

- **WiBox Host** (default: empty): Required. IP or hostname of the WiBox.
- **WiBox SIP Port** (default 5060)
- **Local SIP Port** (default 0): 0 means ephemeral.
- **Local IP Override** (default: empty): The IP sent in Via, Contact and SDP. When empty, the plugin uses the interface the kernel routes to the WiBox.
- **Max Talk Duration** (default 120 s): Hangs up automatically when reached.
- **Mic Gain** (default 0 dB): Applied with ffmpeg `volume`.
- **Allow talk only after a ring** (default on): See [Ring guard](#ring-guard-shared-building-line).
- **Ring Window** (default 90 s): How long after a ring talkback is allowed.
- **Door Lock Device** (default: empty): A Scrypted `Lock` that opens this door. When it reports `Unlocked` during a talk session, the plugin hangs up after the delay below.
- **Hang Up After Door Unlock** (default 5 s): Keeps video and audio for this long after the door opens, then hangs up and frees the building line. 0 means immediately.

Settings are read again on every `startIntercom`, and the doorbell and lock listeners are
registered again on every settings change, so changes need no plugin reload.

When you use **Door Lock Device**, turn the WiBox **Call Hang Up on Door Unlock** switch
(`hangup_on_door_unlock`) OFF. Otherwise the WiBox hangs up as soon as the door opens and the
plugin's delay never applies.

## Ring guard (shared building line)

Answering a SIP call opens the building panel line. Opening it outside a ring would occupy
the shared line. With **Allow talk only after a ring** on (the default), `startIntercom`
refuses, with a log line and an error, unless this camera reported `binaryState = true`
(a doorbell press) within the last **Ring Window** seconds. The Custom Doorbell Button mixin
(Dummy Switch plugin) provides that `binaryState`. If no device feeds `binaryState` to the
camera, talkback is always refused while the guard is on.

A ring is used up when the call ends from the door side:

- **WiBox hang-up (remote BYE):** for example, the WiBox hangs up on door unlock or the panel
  ends the call. HomeKit restarts talkback right after a remote BYE (measured: 23 ms later).
  To prevent that redial from re-opening the line, the plugin consumes the ring. Then, for
  10 s, it refuses every new call, even with the ring guard off.
- **Door Lock Device unlock:** the plugin consumes the ring when the door opens, hangs up
  after the configured delay, and applies the same 10 s no-redial rule.

A new doorbell ring is needed to talk again.

## Network

Allow **Scrypted → WiBox**:

- UDP 5060 (SIP)
- UDP 8000 (the WiBox audio RTP port, fixed in its answer SDP)

Allow the return traffic for both ("allow established/related", or your firewall's default
for return traffic). The plugin sends RTP from the same local port that it advertises in the
SDP (symmetric RTP). So the WiBox's RTP and SIP replies to Scrypted are return traffic of
flows that Scrypted started, and no WiBox → Scrypted rule is needed.

Note: the firmware sends its RTP to the INVITE's source IP, not to the SDP `c=` address. With
a correct Local IP (no NAT between the two), the two are the same.

## HomeKit notes

The HomeKit plugin reads `device.interfaces.includes('Intercom')` only when it builds the
accessory (`types/camera.ts`, `twoWayAudio`). It restarts on its own only when a device is
added to or removed from HomeKit, not when another mixin adds an interface (`main.ts`,
`systemManager.listen`). After you enable this mixin:

1. **Restart the HomeKit plugin** (Plugins → HomeKit → Restart). This is required.
2. If the Home app still shows no microphone button, remove the accessory and pair it again.
   For a standalone accessory, a restart is normally enough.

HomeKit calls `startIntercom` when the first return-audio packet arrives from the iPhone.
It calls `stopIntercom` when that talkback stream closes. If HomeKit starts talkback outside
the ring window, the ring guard refuses it, and HomeKit logs `intercom failed to start`.
Opening the live view alone does not call the WiBox.

## Latency

The panel → iPhone audio path is: WiBox RTSP → Scrypted rebroadcast → HomeKit transcode.
The WiBox also sends panel audio on the SIP call (PCMA RTP to our port). Using that stream
could save the RTSP buffering, but HomeKit takes audio from the camera stream, not from the
intercom. So this plugin drops the SIP RTP.

## Files

- `src/main.ts`: the MixinProvider and mixin (settings, ring guard, door-lock hang-up, start
  and stop).
- `src/wibox-sip.ts`: the SIP UAC (INVITE/ACK/BYE, 5 s INVITE timeout), the ffmpeg →
  A-law → RTP packetizer, and `TalkSession`.
- `src/ring-guard.ts`: the ring-window check and ring consumption.
- `test/wibox-sip.test.ts`: tests with a fake WiBox UA that uses the firmware's fixed SDP.

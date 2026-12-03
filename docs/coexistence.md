# Sharing The Bus With The Original Intercom

> Adapted from [`cmos486/wibox-media`](https://github.com/cmos486/wibox-media)
> (`docs/coexistence.md`, GPL-3.0). Notes taken on 2026-09-11 against a bench
> built from a real Fermax installation: outdoor panel (Citiline 98549), the
> original indoor monitor and a WiBox on the same bus. The raw daemon logs are
> kept in that repository under `docs/captures/`.

The question: the WiBox goes into a flat where people use the intercom every
day. Can it break it?

## A Real Call On The Bus

Only two frames reach the module for an ordinary call answered on the
original monitor:

```text
FB 11 00 1C   ALARM_REPORT                the panel is calling
FB 23 00 2E   PHYSICAL_HANDSET_ANSWERED   somebody picked up the monitor
```

The daemon then stands down: the monitor has the call, so the module stops
ringing (`media_state` returns to `idle`).

**The module does not see the rest of the call.** Opening the door from the
original monitor produces no frame, and neither does hanging up. A door opened
at the monitor never appears in Home Assistant; only doors opened through the
WiBox do.

## Holding The Bus Blocks The Doorbell

VDS carries one conversation at a time. While the module holds the line, the
panel answers a button press with a single short busy beep and **the call does
not happen at all**: no frame arrives, nothing rings and nothing is logged.
That is the bus working as designed; the same happens when a neighbour talks.

Release is immediate (`STOP_CALL`) and the next call works straight away.

In WiBox Media the line is held only during an answered call, a short door-open
or snapshot panel context, and, if you enable them, the street camera on demand
(`camera/main/set`, at most `monitor_max_seconds` and released at the next
ring) and the RTSP line hold (`rtsp_intercom_line_enabled`, **off by
default**). The RTSP audio backchannel
never opens the line. With the line hold enabled, the worst case is a dead
doorbell for `rtsp_intercom_line_max_seconds`, once, after which the line stays
released until every RTSP client has disconnected. That is why the line hold
must stay off when anything keeps RTSP open permanently (Scrypted, an NVR, an
always-on go2rtc stream).

## The MCU Protects A Call In Progress

Asking for the line while somebody talks on the original monitor does not cut
them off. The MCU refuses within about a millisecond:

```text
Sent intercom command: START_CALL [FB 14 01 20]
UART code received: HANG_UP_1 [FB 13 01 1F]     <- refusal
```

The protection lives in the Fermax MCU, below this firmware, so it holds even
when the daemon's call tracking is wrong. (It can be wrong here:
`PHYSICAL_HANDSET_ANSWERED` clears the daemon's call state while the
conversation goes on.) The RTSP line hold backs off after a refusal (5 s,
15 s, 60 s, 300 s) and picks the line up once the conversation ends. The
person at the monitor noticed nothing.

So `FB 13 01 1F` is the MCU **declining a busy bus**, not a door opening (see
[UART Codes](codes.md)).

## Cold Boot

On the cmos486 bench, from power to fully operational took about 63 s (RTSP
listening, MQTT connected, watchdog loaded). The VDS address and the call
divert flag live in the MCU and survive a power cut.

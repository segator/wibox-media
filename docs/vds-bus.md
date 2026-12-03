# The Fermax VDS Bus

> Adapted from [`cmos486/wibox-media`](https://github.com/cmos486/wibox-media)
> (`docs/vds-bus.md`, GPL-3.0). The findings come from their bench built from
> a real Fermax installation (Citiline panel, original indoor monitor and a
> WiBox on the same wires). The procedures below were changed to match WiBox
> Media: the RTSP line hold is off by default and writing the VDS address needs
> an explicit arm in Home Assistant.

Read this before installing the firmware in a flat that people use every day.

## What VDS Is

Fermax VDS is a digital intercom bus. Every door station and every monitor in
the building shares the same pair of wires, and they take turns.

1. **Everything is addressed.** A street-panel button puts the flat's number on
   the bus. Every monitor hears it; only the one with that number rings.
2. **Only one conversation fits at a time.** While two devices talk, the bus is
   busy for everybody else, and the panel answers a new press with a short
   busy beep.

The WiBox is not a new flat. It is a **clone of the monitor next to it**: same
address, so whatever calls that monitor also calls the WiBox.

```text
street panel --+-- monitor (flat 1)
               +-- WiBox   (flat 1)   same address, on purpose
```

## The Address Lives In The MCU

The WiBox has two processors: the Linux side (camera, WiFi, this firmware) and
a closed Fermax MCU that owns the bus. **The VDS address is stored in the MCU,
not in a file.** Consequences:

- It survives reboots, power cuts, firmware updates and switching between this
  firmware and the stock one.
- It is not in your flash backups.
- **A wrong address fails silently.** The MCU filters the bus: a street call for
  another address produces no UART frame, no log line and no Home Assistant
  event. The stock firmware behaves the same way.

If doorbell calls never arrive but everything else works, check the address
first.

## Reading The Address

Home Assistant shows the last address the MCU reported in **VDS Address**.
Press **VDS Address Read** to ask for it (it sends `FB 10 04`); the MCU replies
with three frames:

```text
FB 18 01 24    stored address: 1
FB 16 00 21    MCU state
FB 19 01 25    call divert active
```

`FB 18 FA` means **250**: no address programmed.

The daemon never sends the query on its own. On an empty MCU the query frame
itself would store address 4, so **VDS Address Read is refused while the last
report was 250**.

## Setting The Address

### Route A: Fermax pairing (PB2)

Short press **PB2**: the power LED blinks red quickly. Within 10 s press the
**door-release button on the monitor**. The MCU copies the address it hears.

On the cmos486 bench this never captured an address with a LOFT monitor, even
with the stock firmware: that monitor only sends its door-release frame during
a call. Other monitors (VEO) pair fine.

Entering pairing mode turns call divert off, and with divert off the module
reports no calls. This firmware turns it back on when pairing mode ends.

### Route B: Write it from Home Assistant

The rule behind this route: **`FB 10 <addr>` stores the address only while the
MCU holds none.** Against a programmed MCU the same frame is a harmless status
query. So the order matters: clear first, then write.

1. In Home Assistant turn on **VDS Address Write Armed**. The arm is not
   retained, lapses after 120 s and allows one write.
2. Press **PB2 five times** (short presses). The MCU clears the address,
   reports `FB 18 FA` (250) and sends `CMD_RESET`. While the arm is on, the
   daemon does **not** reboot on `CMD_RESET`. A reboot would run the Sofia
   warm-up, which writes its own configured address back into the empty MCU.
3. Enter the flat's address in **VDS Address Write** (0-249). The daemon sends
   `FB 10 <addr>`, then a read-back, and disarms.
4. Check **VDS Address**, then make a real call from the street panel.

If the arm lapsed or a write was refused, the log says why. A write against a
programmed MCU does nothing: clear it first.

Five PB2 presses also clear the saved WiFi on some units. Keep serial or the
setup access point at hand.

## Why Audio And Video Need The Line Open

A monitor does not receive the panel camera and microphone all the time. The
panel is bridged onto a terminal only while it has a call up, or when it asks
for one on purpose (Fermax "auto switch-on", `START_CALL`).

| Line closed | Line open |
|-------------|-----------|
| Blue "no signal" picture | Real camera image |
| Faint hiss, about -44 dBFS | Panel audio, over 100x louder |
| Talk-back reaches nobody | Talk-back comes out of the panel |

In WiBox Media the line opens for a ring that is answered (SIP established), the
MQTT door-open panel context, a snapshot with panel context, the developer
simulated DING (only with its opt-in setting) and the street camera on demand
(`camera/main/set`, off by default, released after `monitor_max_seconds` or at
the next ring).

`rtsp_intercom_line_enabled` (**Video RTSP Viewers Open Intercom Line**) also opens
it while RTSP clients are connected. It is **off by default**, because holding
the line occupies the bus: the street panel gets a busy tone and **doorbell
calls do not happen at all** (see [Coexistence](coexistence.md)). Never enable
it when a consumer keeps RTSP open around the clock (Scrypted, an NVR, an
always-on go2rtc stream). When enabled it is bounded:

- the line is released the moment the last viewer disconnects;
- `rtsp_intercom_line_max_seconds` (default 180) is a hard cap, after which the
  line stays released until every client has disconnected;
- refusals by the MCU back off: 5 s, 15 s, 60 s, 300 s.

## Wiring

The WiBox connects to the monitor's connector J1, labelled `+ L - V M Ct F1`:

| Pin | Purpose |
|-----|---------|
| `+` `-` | Power |
| `L` | VDS data bus |
| `V` `M` | Video coax (signal and shield) |
| `Ct` | Call-in signal |
| `F1` | Fermax auxiliary function |

The cmos486 bench worked with `+`, `-`, `L` and the coax only; `Ct` and `F1`
were unconnected.

## LEDs

Only the right (power) LED follows the Fermax table:

| Colour | Meaning |
|--------|---------|
| Red, slow blink | No VDS address programmed |
| Red, fast blink | Pairing mode |
| Green | Address set, call divert off |
| Blue | Call divert active, or a call in progress |

The left LED is driven by this firmware (WiFi state), not by the MCU. When the
LEDs and the log disagree, believe the log.

## Frames

The module and the MCU exchange four-byte frames on `/dev/ttySGK1`:

```text
FB <command> <data> <checksum>
```

The full list is in [UART Codes](codes.md). The two that matter most:

```text
FB 11 00 1C    somebody is ringing from the street
FB 23 00 2E    somebody picked up the original monitor
```

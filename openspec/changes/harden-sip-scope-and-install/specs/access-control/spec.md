# Access-control delta

## MODIFIED Requirements

### Requirement: Main door unlock

The daemon SHALL unlock the main door when it receives DTMF `#` inside the
established SIP dialog (RTP telephone-event from the negotiated remote address,
or in-dialog SIP INFO) or a non-retained MQTT `PRESS` on `door/open/set`. It
SHALL send `FB 12 01 1E` to the intercom MCU. Out-of-dialog SIP INFO SHALL NOT
unlock the door.

#### Scenario: MQTT opens the main door

- GIVEN MQTT is connected
- WHEN a non-retained `PRESS` is received on `door/open/set`
- THEN the daemon sends the main unlock UART command once
- AND records the unlock in events and metrics

#### Scenario: DTMF opens the main door

- GIVEN a SIP call is active
- WHEN DTMF `#` arrives by RTP telephone-event or SIP INFO
- THEN the daemon invokes the same main unlock operation

#### Scenario: DTMF outside the call is ignored

- GIVEN no SIP call is established with the sender
- WHEN SIP INFO with `#` or RTP from another address arrives
- THEN the door is not unlocked

## ADDED Requirements

### Requirement: Delayed hang-up after door unlock

When `hangup_on_door_unlock=1` and `hangup_on_door_unlock_delay_ms` (default 0,
Home Assistant number) is greater than zero, the daemon SHALL end the SIP call
that was active at the MQTT unlock after that delay, and SHALL NOT end a
different call that started meanwhile. With 0 it SHALL hang up immediately.

#### Scenario: Visitor stays visible after the door opens

- GIVEN an established call and `hangup_on_door_unlock_delay_ms=5000`
- WHEN the user opens the door from Home Assistant or HomeKit
- THEN the door unlocks immediately
- AND the WiBox hangs up 5 s later

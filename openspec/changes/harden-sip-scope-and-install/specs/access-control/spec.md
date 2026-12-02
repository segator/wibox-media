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

# HomeKit integration delta

## ADDED Requirements

### Requirement: Talk-back only after a doorbell ring

The WiBox Intercom plugin SHALL place a SIP call to the WiBox only when the
camera reported a doorbell ring within the configured ring window, while the
ring guard is enabled (the default). Opening the live view SHALL NOT call the
WiBox.

#### Scenario: Talk-back without a ring

- GIVEN the ring guard is enabled and no ring has been seen
- WHEN HomeKit starts talk-back
- THEN the plugin refuses with an error
- AND no SIP INVITE is sent to the WiBox

#### Scenario: Talk-back within the ring window

- GIVEN the camera reported `binaryState = true` 30 s ago
- AND the ring window is 90 s
- WHEN HomeKit starts talk-back
- THEN the plugin sends an INVITE offering PCMA to the WiBox

#### Scenario: Talk-back after the ring window

- GIVEN the last ring was 120 s ago and the ring window is 90 s
- WHEN HomeKit starts talk-back
- THEN the plugin refuses with an error naming the ring window

### Requirement: No redial after the call ends from the door side

When the WiBox ends the call with BYE, or a configured door lock reports
`Unlocked` during a talk session, the plugin SHALL consume the current ring and
SHALL refuse every talk-back start for 10 s, even with the ring guard disabled.

#### Scenario: HomeKit restarts talk-back after a WiBox hang-up

- GIVEN an established talk-back call
- WHEN the WiBox sends BYE
- THEN the plugin answers 200 OK and ends the session
- AND a talk-back start within 10 s is refused without an INVITE
- AND a later start requires a new ring

### Requirement: Delayed hang-up after door unlock

With a door lock device configured, when that lock reports `Unlocked` during a
talk session, the plugin SHALL keep the call for the configured delay
(default 5 s) and then hang up with BYE.

#### Scenario: Door opened during a conversation

- GIVEN an established talk-back call and a configured door lock
- WHEN the lock reports `Unlocked`
- THEN the call stays up for the configured delay
- AND the plugin then sends BYE and frees the building line

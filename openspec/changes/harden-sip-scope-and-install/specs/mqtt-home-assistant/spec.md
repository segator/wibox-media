# MQTT-Home-Assistant delta

## MODIFIED Requirements

### Requirement: Retained runtime configuration

Retained commands SHALL be accepted for video enable, RTSP enable, bitrate,
outgoing SIP enable and target, call timeout, ring snapshot delay,
call-forward state, hang-up on door unlock and its delay, SIP allowed peers,
SIP incoming calls, both incoming-call guards and the developer simulated-DING
panel switch. The effective state SHALL be republished separately. Every
command topic advertised in discovery SHALL be subscribed.

#### Scenario: Outgoing SIP is disabled

- GIVEN a retained OFF command is accepted
- WHEN state is republished
- THEN the outgoing SIP switch is OFF
- AND target/timeout configuration availability is offline
- AND future physical rings still publish `media_state=ringing`

#### Scenario: Hang-up on door unlock is switched off in Home Assistant

- GIVEN the daemon connects to the broker
- WHEN Home Assistant publishes `call/hangup_on_door_unlock/set=OFF` (retained)
- THEN the daemon applies it and republishes `call/hangup_on_door_unlock=OFF`

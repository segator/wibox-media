# MQTT-home-assistant delta

## ADDED Requirements

### Requirement: Secondary camera MQTT contract

The daemon SHALL accept non-retained `camera/secondary/set` commands with
`ON`, `PRESS` or a positive duration in ms, SHALL ignore retained commands,
SHALL publish retained `camera/secondary` (`ON`/`OFF`) and
`camera/secondary/reason`, and SHALL publish a `Show Hall Camera` button through
discovery only while `video_secondary_enabled` is ON.

#### Scenario: Enabled discovery and command

- GIVEN `video_secondary_enabled=1`
- WHEN the daemon connects to MQTT
- THEN Home Assistant discovery contains the `Show Hall Camera` button
- AND a non-retained `PRESS` or duration payload reaches the daemon
- AND a retained or invalid payload is ignored

#### Scenario: Settings changed from Home Assistant

- GIVEN the `Hall Camera Enabled` switch and `Hall Camera Duration` number
- WHEN Home Assistant publishes retained `camera/secondary/enabled/set` or
  `camera/secondary/max_ms/set`
- THEN the daemon is subscribed to both topics and applies the value
- AND republishes the accepted, clamped value as retained state

#### Scenario: Refusal is visible

- GIVEN a secondary camera request is refused
- WHEN the daemon publishes the outcome
- THEN `camera/secondary/reason` contains `refused:<reason>`

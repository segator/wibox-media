# MQTT-home-assistant delta

## ADDED Requirements

### Requirement: Street camera MQTT contract

The daemon SHALL accept non-retained `camera/main/set` commands (`ON`/`PRESS`
to show, `OFF` to stop), SHALL ignore retained commands, SHALL publish retained
`camera/main/state` (`ON`/`OFF`) and `camera/main/reason`, SHALL discover a
`Show Street Camera` button, and SHALL expose `monitor_enabled` and
`monitor_max_seconds` as retained configuration entities. The button SHALL
carry no `entity_category` and both settings SHALL use `entity_category: config`.

#### Scenario: Discovery and command

- WHEN the daemon connects to MQTT
- THEN discovery contains the `Show Street Camera` button and both settings
- AND `camera/main/set` is subscribed
- AND a retained `camera/main/set` payload is ignored

#### Scenario: State mirrored by a switch

- GIVEN a HomeKit or Home Assistant switch mirrors `camera/main/state`
- WHEN a hold starts or ends for any reason
- THEN `camera/main/state` is republished as retained `ON` or `OFF`

# MQTT-home-assistant delta

## ADDED Requirements

### Requirement: cmos486-derived settings are Home Assistant entities

`rtsp_intercom_line_enabled`, `rtsp_intercom_line_max_seconds`,
`rtsp_backchannel_enabled`, `rtsp_backchannel_requires_line`,
`audio_silence_recovery_enabled` and `audio_silence_reboot_enabled` SHALL be
discovered as switches or numbers whose retained `/set` topics are
subscribed, applied and republished as retained state.

#### Scenario: Retained setting replayed

- GIVEN a retained `rtsp/intercom_line_enabled/set = ON`
- WHEN the daemon connects
- THEN the value is applied and `rtsp/intercom_line_enabled = ON` is published

### Requirement: VDS entities never replay a write

The `VDS Address Write` number and `VDS Address Write Armed` switch SHALL be
discovered with `retain:false`, and retained commands on them or on
`Read VDS Address` SHALL be ignored.

#### Scenario: Stale retained write

- GIVEN a retained `vds/address/write/set`
- WHEN the daemon connects
- THEN the write callback is not invoked

### Requirement: Health entities

The daemon SHALL publish a `Health` problem binary sensor (`OK`/`PROBLEM`)
and a `Health Detail` sensor.

#### Scenario: Startup

- WHEN the daemon connects
- THEN `health/state = OK` is published

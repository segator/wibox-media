# MQTT-home-assistant delta

## MODIFIED Requirements

### Requirement: Home Assistant discovery coverage

Discovery SHALL include door, F1, reboot, developer controls, snapshots, UART
and call events, media and call ID, firmware metadata, door pulse, WiFi RSSI,
video, RTSP, outgoing SIP configuration, timeout, ring delay, call-forward, the
firmware update repository and, when enabled, firmware-update entities.

#### Scenario: Discovery is published

- GIVEN MQTT connects
- WHEN retained discovery is sent
- THEN every enabled capability entity belongs to the main device or to one of
  its linked sub-devices
- AND disabled firmware-update entities are removed

## ADDED Requirements

### Requirement: Home Assistant sub-devices

Discovery SHALL keep Open Door, F1 Function, Show Hall Camera, Show Street
Camera, Take Snapshot, Media State, Door Unlocked, Snapshot and Health on the
main device `wibox_<id>`. SIP, call-forward, outgoing-call and call hang-up
entities SHALL use `<name> SIP` (`wibox_<id>_sip`); video, RTSP, backchannel,
audio-silence, hall/street camera settings, snapshot delay and status overlay
entities SHALL use `<name> Video` (`wibox_<id>_video`); developer, firmware,
VDS, reboot, WiFi RSSI, call ID, call/UART event and health-detail entities
SHALL use `<name> Maintenance` (`wibox_<id>_maintenance`). Each sub-device
SHALL carry `via_device` = the main identifier and the main device's
manufacturer and model. `unique_id`, topics, names and `entity_category` SHALL
NOT change.

#### Scenario: Entities are grouped into sub-devices

- GIVEN MQTT connects
- WHEN retained discovery is sent
- THEN each entity carries the device identifier of its group
- AND every sub-device links to the main device with `via_device`
- AND existing Home Assistant entity IDs are preserved

### Requirement: Firmware update repository setting

The daemon SHALL expose `firmware_update_repo` as the `Firmware Update
Repository` text entity (`entity_category: config`, Maintenance sub-device) on
`firmware/update/repo`. A value SHALL be trimmed and accepted only as GitHub
`owner/repo`: owner 1-39 of `[A-Za-z0-9-]` not starting or ending with `-`,
repo 1-100 of `[A-Za-z0-9._-]`, not `.` or `..` and without `..`, with no
scheme, URL, spaces or extra slashes. An accepted value SHALL be saved to
`sip_media.conf` and SHALL trigger a firmware update check; a rejected value or
a failed save SHALL be logged and SHALL keep and republish the previous value.

#### Scenario: Valid repository

- WHEN `acme/wibox-fork` is set
- THEN it is saved to `sip_media.conf`, published and a check runs

#### Scenario: Invalid repository

- WHEN `https://github.com/owner/repo` is set
- THEN it is rejected and the previous value is republished

### Requirement: Camera state after restart

On MQTT connect after a daemon start, the daemon SHALL publish retained
`camera/main/state` and `camera/secondary` as `OFF` with reason `startup`
unless that camera is actually active.

#### Scenario: Stale retained ON

- GIVEN the broker retains `camera/main/state` = `ON` from before a restart
- WHEN the restarted daemon connects
- THEN `camera/main/state` = `OFF` and `camera/main/reason` = `startup` are
  published as retained

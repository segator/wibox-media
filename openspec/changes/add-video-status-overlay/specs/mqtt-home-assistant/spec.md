# MQTT-home-assistant delta

## ADDED Requirements

### Requirement: Video status overlay entities

The daemon SHALL expose `Video Status Overlay` (switch),
`Video Status Overlay Connecting Duration` (number, 0-15000 ms),
`Video Status Overlay Idle Text` and `Video Status Overlay Connecting Text`
(text, max 32 characters) as retained settings applied at runtime.

#### Scenario: Overlay settings from Home Assistant

- WHEN Home Assistant sets an overlay text or switch
- THEN the daemon applies it to the running video worker
- AND republishes the stored value as retained state

#### Scenario: Invalid overlay text from Home Assistant

- WHEN Home Assistant sets an overlay text that, after trimming surrounding
  whitespace, is longer than 32 characters, is not valid UTF-8 or contains a
  control character
- THEN the daemon keeps the previous text
- AND republishes the previous text as retained state

## MODIFIED Requirements

### Requirement: Home Assistant entity grouping

Discovery SHALL leave only everyday actions (Open Door, F1 Function, Take
Snapshot, Show Hall Camera, Show Street Camera) and live state (Media State, Door Unlocked,
Snapshot) without an `entity_category`. Settings, developer tools, reboot and
firmware-update actions, the VDS address read/arm/write controls and the RTSP
line/backchannel, audio-silence, street-camera-on-demand and video status
overlay settings SHALL use `entity_category: config`;
firmware metadata, WiFi RSSI, Health, Health Detail, the VDS Address read-back
sensor, Call ID and the UART/call event entities SHALL use
`entity_category: diagnostic`, because Home Assistant does not accept `config`
on sensors. Renames SHALL keep `unique_id` and topics
unchanged.

#### Scenario: Device page is grouped

- GIVEN MQTT connects
- WHEN retained discovery is sent
- THEN each entity carries the category above
- AND existing Home Assistant entity IDs are preserved

# Proposal: Home Assistant sub-devices and line recovery

## Intent

The WiBox Home Assistant device page lists more than 60 entities on one device.
Split settings and diagnostics into linked sub-devices so the main device only
shows everyday actions. Add a UI-managed firmware update repository, and make
start-up and reconnects recover from a daemon restart that happened while the
hall camera relay or a street-camera hold was active.

## Scope

- Discovery: main device `WiBox <id>` (door, F1, Show Hall/Street Camera, Take
  Snapshot, Media State, Door Unlocked, Snapshot, Health) plus `WiBox <id> SIP`,
  `WiBox <id> Video` and `WiBox <id> Maintenance` with `via_device` = main
  identifier. `unique_id`, topics, names and `entity_category` unchanged.
- `Firmware Update Repository` text (Maintenance, config) for
  `firmware_update_repo`: validated `owner/repo`, saved to `sip_media.conf`,
  then a firmware update check.
- Start-up: F1 OFF once after UART init; `STOP_CALL` once when the
  `/tmp/wibox-monitor-line` marker of a street-camera hold survived a restart
  and no call is active.
- MQTT connect: retained camera states `OFF` with reason `startup` unless active.
- Video status overlay: a hall camera switch no longer re-shows the
  connecting text (amends the pending `add-video-status-overlay` change).

## Non-goals

- No entity renames, topic or `unique_id` changes.
- No change to the firmware updater itself.

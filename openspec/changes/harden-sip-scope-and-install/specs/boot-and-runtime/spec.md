# Boot-and-runtime delta

## ADDED Requirements

### Requirement: Configurable periodic reboot

The boot sequence SHALL install the periodic reboot cron entry from
`/mnt/mtd/reboot_schedule`. A missing or empty file SHALL keep the default
Saturday 03:15 reboot; `off` SHALL disable it; a five-field cron schedule SHALL
replace it; an invalid value SHALL fall back to the default with a warning.

#### Scenario: Reboot is disabled

- GIVEN `/mnt/mtd/reboot_schedule` contains `off`
- WHEN the WiBox boots
- THEN root's crontab has no reboot entry

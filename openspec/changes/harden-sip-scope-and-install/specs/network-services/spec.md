# Network-services delta

## MODIFIED Requirements

### Requirement: Administrative SSH

The custom image SHALL provide Dropbear SSH on TCP 22 with password or key
authentication and persistent host keys under `/mnt/mtd/dropbear`. After a STA
or AP interface transition, the firmware SHALL wait for the previous Dropbear
process to exit, retry startup up to three times and verify that a replacement
listener process exists. Root telnet SHALL start only when Dropbear is missing
or fails to start, or when `/mnt/mtd/telnet_enabled` exists.

#### Scenario: Custom firmware boots normally

- GIVEN Dropbear is present
- WHEN startup succeeds
- THEN SSH becomes available
- AND boot telnet is not started

#### Scenario: WiBox enters AP provisioning mode

- GIVEN Dropbear started before final WiFi configuration
- WHEN the AP interface and address are established
- THEN Dropbear is restarted and verified with bounded retries
- AND SSH is reachable through `192.168.111.1`

#### Scenario: Dropbear fails to start

- GIVEN `dropbear -R` fails
- WHEN boot continues
- THEN telnetd is started as a recovery fallback

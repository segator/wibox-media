# Intercom-UART delta

## ADDED Requirements

### Requirement: VDS address read and guarded write

The daemon SHALL decode `FB 18 xx` as the MCU's VDS address (250 =
unprogrammed) and publish it. It SHALL send `FB 10 04` only on an explicit
read request, refused while the last report was 250. It SHALL send
`FB 10 xx` only when a write arrives while the non-retained write arm is
active; the arm SHALL lapse after 120 s and after one attempt. Nothing SHALL
be sent at boot.

#### Scenario: Unarmed write

- GIVEN the write arm is off
- WHEN a VDS address write arrives
- THEN no frame is sent

#### Scenario: Armed write

- GIVEN the write arm is on
- WHEN address 2 is written
- THEN `FB 10 02` and a read-back `FB 10 04` are sent and the arm turns off

#### Scenario: Reset while armed

- GIVEN `CMD_RESET` arrives
- WHEN the write arm is on
- THEN the daemon does not reboot; otherwise it reboots as before

### Requirement: Call forwarding restored after address programming

When `PUSH_STATE_0` arrives paired with `MCU_STATE_1` (address programming
entered), the daemon SHALL re-enable call forwarding on `MCU_STATE_0`.

#### Scenario: Programming mode exits

- GIVEN programming mode turned call forwarding off
- WHEN the MCU reports `MCU_STATE_0`
- THEN `ENABLE_PUSH_STATE` is sent

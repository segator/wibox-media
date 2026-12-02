# Firmware-updates delta

## MODIFIED Requirements

### Requirement: Character-device MTD flash

Routine OTA SHALL unmount `/usr`, erase and write `/dev/mtd4` through the MTD
character device, respecting MTD geometry and the updater image-size limit of
`0x00b10000` bytes. Before erasing, the updater SHALL lock its memory with
`mlockall()` and SHALL abort without touching flash if that fails. Downloaded
and `--image` files SHALL be valid cramfs images (magic, signature, superblock
size not larger than the file).

#### Scenario: Image exceeds the safe limit

- GIVEN an update image is empty or too large for the supported partition
- WHEN installation is requested
- THEN installation fails before erase

#### Scenario: Local image is not cramfs

- GIVEN `--image` names a file with the right MD5 but no cramfs header
- WHEN the updater starts
- THEN it exits before entering the OTA guard

#### Scenario: Memory cannot be locked

- GIVEN `mlockall()` fails
- WHEN flashing is about to start
- THEN no erase is issued and the OTA guard is cleared

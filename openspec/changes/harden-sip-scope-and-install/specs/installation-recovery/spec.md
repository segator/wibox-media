# Installation-recovery delta

## MODIFIED Requirements

### Requirement: Partition-size safety

Release images SHALL fit the `mtd4` capacity of `0x00b10000` bytes. The build
SHALL pad the image with `0xff` to a 64 KiB multiple plus one spare 64 KiB block
(capped at the partition size), and image verification SHALL reject images that
exceed the partition, lack cramfs magic, have a superblock size larger than the
file, or lack the padding.

#### Scenario: An image is too large

- GIVEN an image exceeds the `/usr` partition
- WHEN build or recovery validation checks its size
- THEN the image is rejected

#### Scenario: First install by dd

- GIVEN a padded release image
- WHEN it is written with `dd` to `/dev/mtdblock4`
- THEN the whole cramfs reaches flash even if the final partial block is not flushed

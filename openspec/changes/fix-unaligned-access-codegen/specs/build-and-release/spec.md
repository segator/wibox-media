# Delta for Build and Release

## ADDED Requirements

### Requirement: No unaligned-access code generation

Code compiled for the device SHALL be built without unaligned memory access
(`-mno-unaligned-access`). Firmware verification SHALL reject any ELF file in
the image that carries the `Tag_CPU_unaligned_access` attribute.

#### Scenario: A binary is built with unaligned access enabled

- GIVEN an image contains an ELF file whose attributes include
  `Tag_CPU_unaligned_access`
- WHEN `make verify-image` runs
- THEN verification fails and lists the offending files

#### Scenario: The compiler wrapper loses the flag

- GIVEN the build image's compiler wrapper does not pass `-mno-unaligned-access`
- WHEN the host regression suite runs or the build image is built
- THEN the check fails before a firmware image is produced

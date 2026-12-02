# Delta for Build and Release

## MODIFIED Requirements

### Requirement: Pinned build environment

Firmware builds SHALL use the project Docker build tool so cramfs, zlib and the
ARM11/uClibc toolchain remain compatible with the device. The base build image
SHALL be reproducible from public, pinned inputs and publishable by the
repository's own CI.

#### Scenario: A contributor builds firmware

- GIVEN the Docker build tool exists
- WHEN `make build` runs
- THEN the base image is prepared, runtime binaries are built, patches are applied
- AND a cramfs image is written under `release/`

#### Scenario: The base build image is rebuilt from public inputs

- GIVEN no private registry credentials are available
- WHEN the build-image workflow runs
- THEN the toolchain, PJSIP and headers come from pinned public sources
- AND the image is published to the repository owner's container registry

## ADDED Requirements

### Requirement: Cross-built binary ABI

Cross-built runtime binaries SHALL be dynamic 32-bit EABI5 ARM executables for
ARMv6K with the soft-float calling convention, use `/lib/ld-uClibc.so.0` and
depend only on libraries the firmware provides.

#### Scenario: A toolchain change alters the target ABI

- GIVEN the daemon or updater was built with a different architecture, float ABI,
  interpreter or an unexpected shared-library dependency
- WHEN `make verify-abi` runs
- THEN verification fails and names the binary and the mismatch

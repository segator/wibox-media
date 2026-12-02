# Proposal: Own Firmware Build Image

## Intent

Make firmware builds reproducible from public inputs. The base image the build
used, `ghcr.io/segator/wibox-build:latest`, is private, so neither contributors
nor this repository's CI can build firmware without credentials.

## Scope

- Add `build-image/`, a Docker definition for the base build image that uses
  only public inputs: the crosstool-NG uClibc toolchain image
  `ghcr.io/duhow/wibox-crosstool` pinned by digest, PJSIP 2.11.1 source pinned
  by SHA-256, Debian bullseye pinned to a snapshot, and a reconstructed
  `libap.so` interface header.
- Reproduce the layout the project expects: `/opt/4.6.1/usr/bin` compiler names,
  `/opt/pjproject-2.11.1` library names, `/opt/gk710x/ap` headers.
- Default the compiler drivers to the vendor target flags
  (`-march=armv6k -mfpu=vfp -mfloat-abi=softfp`).
- Publish the image to `ghcr.io/<owner>/wibox-build` from a workflow.
- Default the firmware workflow to the repository owner's image.
- Link `libap.so` from the bundled minimal SDK instead of the image.
- Add `make verify-abi`, which checks that the daemon and updater keep the
  device ELF/ABI shape, and run it in the firmware workflow.

## Non-goals

- No daemon, updater, boot script or configuration behavior change.
- No change to the cramfs base image, patches or packaged files.
- No rebuild of the vendor gcc 4.6.1 toolchain.
- No firmware flashing or device deployment.

## Safety

Binaries from the new toolchain are a different compiler build than the vendor
toolchain. The CI ABI check guards architecture, float ABI, interpreter and
shared-library dependencies, but a self-built image must still be validated
on a WiBox with the volatile `deploy-runtime` workflow before it is flashed.

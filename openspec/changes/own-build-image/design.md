# Design: Own Firmware Build Image

## Context

The project Dockerfile layers cramfs tools onto `BASE_IMAGE`. The private
upstream base image held the GK710x vendor toolchain (crosstool-NG 1.18.0,
gcc 4.6.1, uClibc, NPTL) at `/opt/4.6.1/usr`, PJSIP 2.11.1 at
`/opt/pjproject-2.11.1` and the GK710x audio-processing headers at
`/opt/gk710x/ap`. The released v0.18.1 daemon is a dynamic EABI5 ARM
executable with `Tag_CPU_arch v6K`, `Tag_FP_arch VFPv2`, the base (softfp)
calling convention and interpreter `/lib/ld-uClibc.so.0`.

This component only builds artifacts. It neither observes device state nor
controls hardware.

## Technical Approach

### Toolchain

Copy `/arm-goke-linux-uclibcgnueabi` from `ghcr.io/duhow/wibox-crosstool`
(crosstool-NG 1.24.0, gcc 4.9.4, binutils 2.32, uClibc 0.9.33.2 with NPTL,
Linux 3.4 headers), pinned by digest. It already uses the
`arm-goke-linux-uclibcgnueabi-` prefix. `/opt/4.6.1/usr/bin` holds symlinks to
every tool. The C/C++ drivers go through a wrapper that adds
`-march=armv6k -mfpu=vfp -mfloat-abi=softfp`, the vendor defaults. The
toolchain runtime is built soft-float for arm926ej-s; soft and softfp share
the base AAPCS, so the objects link and run on the ARM11 core.

### PJSIP

Build PJSIP 2.11.1 from the GitHub tag tarball (SHA-256 pinned) with
`--host=arm-goke-linux-uclibcgnueabi`, default `config_site.h` and media
features disabled. Only `pjlib`, `pjlib-util` and `pjsip` are linked by the
daemon; their archives keep the `-arm-goke-linux-uclibcgnueabi.a` suffix.

### Audio-processing header

`user_wrappers/audio_process.h` is reconstructed from the DWARF types in the
released daemon and from the `libap.so` exports. The struct size is guarded at
compile time.

### Publication

`.github/workflows/build-image.yml` builds on `ubuntu-24.04`, runs a toolchain
and PJSIP smoke test, and pushes `sha-<short>`, the branch name and `latest`
with `GITHUB_TOKEN` (`packages: write`). The OCI source label links the
package to the repository, so the firmware workflow pulls it with its own
`GITHUB_TOKEN`. The `WIBOX_BUILD_IMAGE` repository variable can still override
the image.

## Differences From the Vendor Toolchain

| Aspect | Vendor (v0.18.1) | Own image |
| --- | --- | --- |
| gcc | 4.6.1 (crosstool-NG 1.18.0) | 4.9.4 (crosstool-NG 1.24.0) |
| uClibc | vendor 0.9.33.x build, NPTL | 0.9.33.2, NPTL |
| Target flags | armv6k, VFPv2, softfp | armv6k, VFPv2, softfp (wrapper) |
| Runtime libs (crt, libgcc) | ARM11 build | arm926ej-s soft-float build |
| PJSIP config | unknown | 2.11.1 defaults |

## Risks and Mitigations

- Risk: the daemon references a uClibc or libgcc_s symbol the device lacks.
  Mitigation: compare dynamic symbols against the released daemon and test with
  `make deploy-runtime` before flashing.
- Risk: PJSIP configuration differs from the private image. Mitigation: the
  defaults are used and the host SIP tests plus a device call test cover them.
- Risk: the reconstructed `audio_process.h` drifts from `libap.so`. Mitigation:
  the layout comes from the shipped binary and is size-checked at compile time.
- Risk: the upstream crosstool image disappears. Mitigation: it is pinned by
  digest and our published image keeps a copy of the toolchain.

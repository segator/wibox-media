# Development

This page is for contributors building or testing the firmware from source.
Normal users should install a GitHub Release image.

## Build Tool

Build the Docker tool image once:

```bash
make docker
```

The firmware build uses `wibox-build-tool:latest`, which wraps the pinned build
environment needed for compatible cramfs/zlib behavior.

`make docker` layers cramfs tools on a base build image passed as
`BASE_IMAGE`:

```bash
docker build --build-arg BASE_IMAGE=ghcr.io/acseven/wibox-build:latest \
  -t wibox-build-tool:latest .
```

## Base Build Image

The base image is defined in `build-image/` and uses only public inputs:

| Input | Source |
| --- | --- |
| Cross toolchain | `ghcr.io/duhow/wibox-crosstool`, pinned by digest: crosstool-NG 1.24.0, gcc 4.9.4, binutils 2.32, uClibc 0.9.33.2 (NPTL), Linux 3.4 headers |
| PJSIP | `pjproject` 2.11.1 GitHub tarball, SHA-256 pinned, built for `arm-goke-linux-uclibcgnueabi` |
| `user_wrappers/audio_process.h` | reconstructed `libap.so` interface (`build-image/gk710x-ap`) |
| Host packages | Debian bullseye from `snapshot.debian.org` (20260610) |

It keeps the layout the build scripts expect:

```text
/opt/4.6.1/usr/bin/arm-goke-linux-uclibcgnueabi-*   toolchain (symlinks)
/opt/pjproject-2.11.1/{pjlib,pjlib-util,pjsip}/lib  lib*-arm-goke-linux-uclibcgnueabi.a
/opt/gk710x/ap/user_wrappers/audio_process.h
```

`libap.so` and `libadi.a` come from `third_party/gk710x-sdk-min`, mounted at
`/sdk` during the build.

The compiler drivers (`-gcc`, `-cc`, `-g++`, `-c++`) are wrappers that add
the vendor toolchain defaults: `-march=armv6k -mfpu=vfp -mfloat-abi=softfp`,
plus `-mno-unaligned-access`. The output matches the stock firmware: ARMv6K
code, VFPv2 and the soft-float calling convention.

`-mno-unaligned-access` is required. From gcc 4.7 on, ARMv6 code may use
unaligned word and halfword loads and stores (ELF attribute
`Tag_CPU_unaligned_access: v6`). gcc 4.6.1, the vendor compiler, never
generates them. On the GK7102S (ARM1176, kernel `3.4.43-gk`) such code
intermittently corrupts the bytes next to an unaligned store. The kernel logs
no alignment fault. Firmware v0.19.0 was built without the flag: its Dropbear
sent a server-to-client cipher list starting with `,hacha20-poly1305` instead
of `chacha20-poly1305`, and OpenSSH clients refused to connect. The same
Dropbear source and options, rebuilt with the flag, worked on the device. A
replay of Dropbear's buffer code on the device showed the corruption in some
runs without the flag and in none with it. `make verify-image` fails if any
ELF file in the image carries the attribute (stock binaries never do).
`make verify-abi` checks the daemon and updater. The build image refuses to
build if the wrapper or PJSIP enable unaligned access.

Known differences from the original vendor toolchain (crosstool-NG 1.18.0,
gcc 4.6.1):

- gcc 4.9.4 instead of 4.6.1, with binutils 2.32;
- the toolchain's own runtime (crt files, libgcc) is built soft-float for
  arm926ej-s (ARMv5TE), which runs on the ARM11 core and shares the softfp
  calling convention;
- PJSIP uses upstream defaults, because the private image's `config_site.h` is
  unknown.

`make verify-abi` checks the built daemon and updater: ELF32 ARM EABI5,
`Tag_CPU_arch v6K`, no VFP-register arguments, no
`Tag_CPU_unaligned_access`, interpreter `/lib/ld-uClibc.so.0`, and only
allowed `NEEDED` libraries. The firmware
workflow runs it after `make verify-image`.

The `Build image` workflow (`.github/workflows/build-image.yml`) rebuilds the
image when `build-image/` changes on `main` or `ci/**` branches, or on manual
dispatch. It pushes these tags with `GITHUB_TOKEN`:

```text
ghcr.io/<owner>/wibox-build:latest
ghcr.io/<owner>/wibox-build:sha-<short-sha>
ghcr.io/<owner>/wibox-build:<branch>
```

The firmware workflow uses the `WIBOX_BUILD_IMAGE` repository variable when it
is set. Otherwise it uses `ghcr.io/<owner>/wibox-build:latest`.

Before flashing an image built with a new toolchain, validate the daemon on a
WiBox with `make deploy-runtime`.

## Local Build

```bash
make build
```

This runs:

```text
prepare-base -> extracts ./mtd4 into ./cramfs when build libraries are needed
build-media  -> builds wibox-media-daemon and firmware_update
extract      -> refreshes ./cramfs from ./mtd4 for image packaging
patch        -> applies scripts/??_*.sh
pack         -> writes release/image-YYMMDD-HHMM and release/latest
```

The generated image is:

```text
release/latest
```

## Tests And Verification

Host regression tests:

```bash
make test
```

Image verification:

```bash
make verify-image
```

`make build` pads the cramfs image with `scripts/pad_image.sh`.
`verify-image` first runs `scripts/check_image_header.sh --require-padding`
(size <= `0x00b10000`, cramfs magic/signature, superblock size and padding;
no Docker needed), then extracts the image.

Full local verification:

```bash
make verify
```

`make verify` intentionally stays local: host tests plus image verification.

## Device Development

Against a running WiBox with custom firmware:

```bash
make deploy-runtime
make verify-device
make device-status
```

Defaults:

```text
WIBOX_IP=192.168.0.196
WIBOX_USER=root
WIBOX_PASS=qv2008
```

Override them on the command line:

```bash
make deploy-runtime WIBOX_IP=192.168.0.50 WIBOX_PASS=secret
```

`deploy-runtime` uploads the current daemon to `/tmp/wibox-media-test` and runs
it without flashing. A reboot restores the daemon from `/usr`.

## Releases

Release Please owns version bumps and changelog updates. Tags are plain semver
tags such as `v0.5.1`.

The firmware workflow builds an image on pull requests and pushes to `main`.
When a GitHub Release is published, it attaches:

```text
wibox-media-${VERSION}.img
MD5SUMS
SHA256SUMS
```

The on-device updater consumes the release image and `MD5SUMS`.

GitHub only starts the firmware workflow for a published release when the
release was not created with `GITHUB_TOKEN`. Release Please uses the
`RELEASE_PLEASE_TOKEN` secret when it exists, and `GITHUB_TOKEN` otherwise. In
the second case, attach the image by running the firmware workflow on the tag:

```sh
gh workflow run firmware.yml --ref vX.Y.Z -f tag=vX.Y.Z -f upload_to_release=true
```

## What Should Not Be Reintroduced

The production image should not contain:

- legacy listener scripts;
- web UI runtime scripts;
- `mosquitto_pub` / `mosquitto_sub`;
- `ipctool`;
- SSH client tools such as `dbclient` and `scp`;
- `dropbearconvert`;
- `audio_bridge` or `video_rtp_bridge` runtime binaries;
- `sip_media` compatibility binary;
- shell updater wrappers such as `update_firmware.sh`.

`scripts/verify_image.sh` enforces these invariants.

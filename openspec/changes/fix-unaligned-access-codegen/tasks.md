# Tasks

## 1. Specify the Requirement

- [x] 1.1 Require device binaries to be built without unaligned memory access.

## 2. Fix the Build Image

- [x] 2.1 Pass `-mno-unaligned-access` from the compiler wrapper.
- [x] 2.2 Fail the build-image Docker build when the wrapper or PJSIP enable
  unaligned access.

## 3. Verification

- [x] 3.1 `make verify-image` rejects any image ELF file with
  `Tag_CPU_unaligned_access` (checked against an affected build and the v0.18.1 image).
- [x] 3.2 `make verify-abi` rejects the daemon or updater when built with
  unaligned access.
- [x] 3.3 The runtime contract test requires the wrapper flag and both checks.
- [x] 3.4 Hardware validation: the rebuilt Dropbear (same options as
  production, port 2222, run from `/tmp`) sends correct KEXINIT lists to
  OpenSSH and handles several commands per connection and 270 KB uploads.
- [x] 3.5 Hardware validation of the full release image after an explicitly
  approved OTA install (SSH, daemon, cameras, doorbell, door): the fixed
  build installed from Home Assistant. OpenSSH logs in, and the daemon, RTSP, SIP,
  MQTT and Prometheus are up with health OK. The user confirmed the update.

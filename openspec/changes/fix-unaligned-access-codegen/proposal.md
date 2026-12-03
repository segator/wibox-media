# Proposal: Fix Unaligned-Access Code Generation

## Intent

Stop the build image from generating unaligned memory accesses, which corrupt
data on the GK7102S. Make firmware verification reject any binary built that
way.

## Problem

The public toolchain (gcc 4.9.4) allows unaligned word and halfword accesses
for ARMv6 by default (`-munaligned-access`). The vendor toolchain (gcc 4.6.1)
does not. On the device (ARM1176, kernel `3.4.43-gk`), code built this way
intermittently corrupts the bytes next to an unaligned store, and the kernel
logs no alignment fault. In a build made without the flag, Dropbear sent its
server-to-client cipher list as `,hacha20-poly1305@openssh.com,...`, so OpenSSH
clients could not connect. The same Dropbear source and options, rebuilt with
`-mno-unaligned-access`, worked on the device. A replay of Dropbear's buffer
code on the device showed corruption in 4 of 200 runs without the flag and in
none with it. The daemon and the updater were built with the same flags.

## Scope

- Add `-mno-unaligned-access` to the build image's compiler wrapper, so the
  daemon, updater, Dropbear and PJSIP are all built without unaligned access.
- Reject ELF files carrying `Tag_CPU_unaligned_access` in `make verify-image`
  (whole image) and `make verify-abi` (daemon and updater). Make the build
  image itself fail to build if the wrapper or PJSIP enable unaligned access.
- Document the requirement in `docs/development.md`.

## Non-goals

- No change to daemon behavior, configuration, MQTT, SIP, media or UART.
- No Dropbear version change.
- No firmware flashing as part of this change. The release and OTA install are
  separate, explicitly approved steps.

## Safety

This changes only how the code is compiled, not what it does. The fixed
Dropbear was checked on a WiBox from `/tmp` on a spare port. The production
server and the firmware partitions were not touched.

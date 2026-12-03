#!/bin/sh
# Compiler driver wrapper installed under /opt/4.6.1/usr/bin.
#
# The public crosstool-NG toolchain defaults to arm926ej-s / soft-float. The
# vendor GK710x toolchain (crosstool-NG 1.18.0, gcc 4.6.1) defaulted to
# ARMv6K with VFPv2 and the soft-float calling convention (softfp). Passing the
# same defaults here keeps the produced objects ABI- and attribute-compatible
# with the stock firmware and with libap.so / libadi.a. softfp and soft share
# the base AAPCS calling convention, so the soft-float runtime libraries link
# cleanly.
#
# -mno-unaligned-access: gcc 4.7 and later emit unaligned word and halfword
# loads/stores for ARMv6 and later by default (ELF attribute
# Tag_CPU_unaligned_access: v6); gcc 4.6.1 never did. On the GK7102S
# (ARM1176, kernel 3.4.43-gk) code built that way intermittently corrupts the
# bytes next to an unaligned store, without any alignment fault. Firmware
# A build made without it shipped a Dropbear whose KEXINIT cipher list arrived
# garbled, so SSH was unusable. scripts/verify_image.sh rejects any ELF file carrying the
# attribute.
set -eu
tool=$(basename "$0")
exec "${WIBOX_CROSS_ROOT:-/arm-goke-linux-uclibcgnueabi}/bin/${tool}" \
  -march=armv6k -mfpu=vfp -mfloat-abi=softfp -mno-unaligned-access "$@"

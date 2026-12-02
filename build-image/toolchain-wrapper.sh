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
set -eu
tool=$(basename "$0")
exec "${WIBOX_CROSS_ROOT:-/arm-goke-linux-uclibcgnueabi}/bin/${tool}" \
  -march=armv6k -mfpu=vfp -mfloat-abi=softfp "$@"

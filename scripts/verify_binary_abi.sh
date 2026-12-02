#!/bin/sh
# Check that cross-built runtime binaries keep the ELF/ABI shape of the
# vendor-toolchain builds that run on the WiBox (GK7102S, ARM11, uClibc).
set -eu

DOCKER_IMAGE="${DOCKER_IMAGE:-wibox-build-tool:latest}"
BINARIES="${BINARIES:-include/bin/wibox-media-daemon include/bin/firmware_update}"

for bin in ${BINARIES}; do
  if [ ! -f "${bin}" ]; then
    echo "[!] Missing ${bin}; run make build-media first." >&2
    exit 1
  fi
done

docker run --rm --entrypoint /bin/bash -v "$(pwd)":/build -w /build \
  -e BINARIES="${BINARIES}" "${DOCKER_IMAGE}" --noprofile --norc -euc '
  R=arm-goke-linux-uclibcgnueabi-readelf
  allowed=" libap.so libpthread.so.0 librt.so.0 libm.so.0 libgcc_s.so.1 libc.so.0 libdl.so.0 libssl.so.1.1 libcrypto.so.1.1 "
  status=0
  fail() { echo "[!] $1: $2" >&2; status=1; }
  for bin in ${BINARIES}; do
    hdr=$($R -h "$bin")
    attrs=$($R -A "$bin")
    interp=$($R -l "$bin" | sed -n "s/.*Requesting program interpreter: \(.*\)]/\1/p")
    needed=$($R -d "$bin" | sed -n "s/.*(NEEDED).*\[\(.*\)\]/\1/p" | tr "\n" " ")
    cpu=$(printf "%s\n" "$attrs" | sed -n "s/^ *Tag_CPU_arch: //p")
    fp=$(printf "%s\n" "$attrs" | sed -n "s/^ *Tag_FP_arch: //p")
    echo "== $bin"
    echo "   class=$(printf "%s\n" "$hdr" | sed -n "s/^ *Class: *//p") machine=$(printf "%s\n" "$hdr" | sed -n "s/^ *Machine: *//p")"
    echo "   flags=$(printf "%s\n" "$hdr" | sed -n "s/^ *Flags: *//p")"
    unaligned=$(printf "%s\n" "$attrs" | sed -n "s/^ *Tag_CPU_unaligned_access: //p")
    echo "   interpreter=${interp:-<static>} cpu_arch=${cpu:-?} fp_arch=${fp:-none} unaligned_access=${unaligned:-none}"
    echo "   needed=${needed}"
    printf "%s\n" "$hdr" | grep -q "Class: *ELF32" || fail "$bin" "not ELF32"
    printf "%s\n" "$hdr" | grep -q "Machine: *ARM" || fail "$bin" "not ARM"
    printf "%s\n" "$hdr" | grep -q "Version5 EABI" || fail "$bin" "not EABI5"
    printf "%s\n" "$hdr" | grep -q "hard-float" && fail "$bin" "hard-float ABI"
    printf "%s\n" "$attrs" | grep -q "Tag_ABI_VFP_args: VFP registers" && fail "$bin" "VFP register calling convention"
    [ "$interp" = "/lib/ld-uClibc.so.0" ] || fail "$bin" "interpreter is ${interp:-none}"
    [ "$cpu" = "v6K" ] || fail "$bin" "Tag_CPU_arch is ${cpu:-none}, expected v6K"
    [ -z "$unaligned" ] || fail "$bin" "built with unaligned access (${unaligned}); needs -mno-unaligned-access"
    for lib in $needed; do
      case "$allowed" in *" $lib "*) ;; *) fail "$bin" "unexpected NEEDED $lib" ;; esac
    done
  done
  exit $status
'
echo "[*] Binary ABI OK"

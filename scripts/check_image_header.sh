#!/bin/sh
# Validate a /usr (mtd4) cramfs image before it is published or flashed.
# Usage: check_image_header.sh [--require-padding] IMAGE
#
# Checks: size <= mtd4 partition (0x00b10000), cramfs magic and signature,
# superblock size <= file size. With --require-padding the file must also be
# a 64 KiB multiple with at least one spare 64 KiB block after the
# filesystem (or fill the partition), see scripts/pad_image.sh and issue #57.
set -eu

PARTITION_SIZE="${WIBOX_MTD4_SIZE:-11599872}"
BLOCK=65536
REQUIRE_PADDING=0

if [ "${1:-}" = "--require-padding" ]; then
  REQUIRE_PADDING=1
  shift
fi
IMAGE="${1:-}"

fail() {
  echo "[!] ${IMAGE}: $*" >&2
  exit 1
}

[ -n "${IMAGE}" ] || { echo "usage: $0 [--require-padding] IMAGE" >&2; exit 2; }
[ -f "${IMAGE}" ] || fail "missing image"

SIZE=$(wc -c < "${IMAGE}" | tr -d ' ')
[ "${SIZE}" -gt 64 ] || fail "image too small (${SIZE} bytes)"
[ "${SIZE}" -le "${PARTITION_SIZE}" ] ||
  fail "image is ${SIZE} bytes, larger than mtd4 (${PARTITION_SIZE} bytes)"

MAGIC=$(od -An -tx1 -N4 "${IMAGE}" | tr -d ' \n')
[ "${MAGIC}" = "453dcd28" ] || fail "not a cramfs image (magic ${MAGIC})"

SIGNATURE=$(dd if="${IMAGE}" bs=1 skip=16 count=16 2>/dev/null)
[ "${SIGNATURE}" = "Compressed ROMFS" ] || fail "cramfs signature missing"

# Superblock size is a little-endian u32 at offset 4.
set -- $(od -An -tu1 -j4 -N4 "${IMAGE}")
FS_SIZE=$(( $1 + $2 * 256 + $3 * 65536 + $4 * 16777216 ))
[ "${FS_SIZE}" -ge 64 ] || fail "invalid cramfs superblock size ${FS_SIZE}"
[ "${FS_SIZE}" -le "${SIZE}" ] ||
  fail "cramfs superblock size ${FS_SIZE} exceeds file size ${SIZE} (truncated)"

if [ "${REQUIRE_PADDING}" = 1 ] && [ "${SIZE}" -ne "${PARTITION_SIZE}" ]; then
  [ $(( SIZE % BLOCK )) -eq 0 ] ||
    fail "size ${SIZE} is not a multiple of ${BLOCK} (run scripts/pad_image.sh)"
  [ $(( SIZE - FS_SIZE )) -ge "${BLOCK}" ] ||
    fail "no spare ${BLOCK}-byte block after the filesystem (run scripts/pad_image.sh)"
fi

echo "[*] Image header OK: ${IMAGE} size=${SIZE} cramfs_size=${FS_SIZE}"

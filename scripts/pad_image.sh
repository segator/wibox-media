#!/bin/sh
# Pad a cramfs /usr image with 0xff to a 64 KiB multiple plus one extra
# 64 KiB block. cramfs ignores trailing data and erased NOR flash reads 0xff,
# so the padding is inert, but it guarantees that the real end of the
# filesystem is flushed when the image is written with dd to /dev/mtdblock4
# (see upstream issue #57). Never exceeds the mtd4 partition size.
# Usage: pad_image.sh IMAGE
set -eu

PARTITION_SIZE="${WIBOX_MTD4_SIZE:-11599872}"
BLOCK=65536
IMAGE="${1:-}"

[ -n "${IMAGE}" ] && [ -f "${IMAGE}" ] || { echo "usage: $0 IMAGE" >&2; exit 2; }

SIZE=$(wc -c < "${IMAGE}" | tr -d ' ')
if [ "${SIZE}" -gt "${PARTITION_SIZE}" ]; then
  echo "[!] ${IMAGE} is ${SIZE} bytes, larger than mtd4 (${PARTITION_SIZE})" >&2
  exit 1
fi

TARGET=$(( (SIZE + BLOCK - 1) / BLOCK * BLOCK + BLOCK ))
if [ "${TARGET}" -gt "${PARTITION_SIZE}" ]; then
  TARGET="${PARTITION_SIZE}"
fi
PAD=$(( TARGET - SIZE ))
if [ "${PAD}" -gt 0 ]; then
  dd if=/dev/zero bs=1024 count=$(( (PAD + 1023) / 1024 )) 2>/dev/null |
    LC_ALL=C tr '\000' '\377' | head -c "${PAD}" >> "${IMAGE}"
fi

NEW_SIZE=$(wc -c < "${IMAGE}" | tr -d ' ')
[ "${NEW_SIZE}" -eq "${TARGET}" ] || {
  echo "[!] padding failed: expected ${TARGET} bytes, got ${NEW_SIZE}" >&2
  exit 1
}
echo "[*] Padded ${IMAGE}: ${SIZE} -> ${NEW_SIZE} bytes (+${PAD} x 0xff)"

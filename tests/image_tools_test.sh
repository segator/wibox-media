#!/bin/sh
# Host test for scripts/pad_image.sh and scripts/check_image_header.sh.
set -eu

TMP_DIR=$(mktemp -d)
trap 'rm -rf "$TMP_DIR"' EXIT INT TERM

byte() {
    printf "\\$(printf '%03o' "$1")"
}

# make_image PATH FILE_SIZE FS_SIZE [MAGIC_HEX]
make_image() {
    path="$1"; file_size="$2"; fs_size="$3"; magic="${4:-453dcd28}"
    {
        for hex in $(echo "$magic" | sed 's/../& /g'); do
            byte $((0x$hex))
        done
        byte $((fs_size & 255))
        byte $(((fs_size >> 8) & 255))
        byte $(((fs_size >> 16) & 255))
        byte $(((fs_size >> 24) & 255))
        dd if=/dev/zero bs=8 count=1 2>/dev/null
        printf 'Compressed ROMFS'
    } > "$path"
    head -c $((file_size - 32)) /dev/zero >> "$path"
}

size_of() { wc -c < "$1" | tr -d ' '; }

expect_fail() {
    if "$@" >/dev/null 2>&1; then
        echo "expected failure: $*" >&2
        exit 1
    fi
}

PAD=scripts/pad_image.sh
CHECK=scripts/check_image_header.sh

# Issue #57 example size: 4,988,928 bytes -> 77 blocks (rounded up) + 1 spare block.
IMG="$TMP_DIR/release.img"
make_image "$IMG" 4988928 4988928
sh "$CHECK" "$IMG" >/dev/null
expect_fail sh "$CHECK" --require-padding "$IMG"
sh "$PAD" "$IMG" >/dev/null
[ "$(size_of "$IMG")" -eq $((78 * 65536)) ]
sh "$CHECK" --require-padding "$IMG" >/dev/null
# Padding is 0xff and the header is untouched.
[ "$(tail -c 1 "$IMG" | od -An -tx1 | tr -d ' \n')" = "ff" ]
[ "$(od -An -tx1 -N4 "$IMG" | tr -d ' \n')" = "453dcd28" ]

# Already block-aligned images still get one spare block.
IMG="$TMP_DIR/aligned.img"
make_image "$IMG" 131072 131072
sh "$PAD" "$IMG" >/dev/null
[ "$(size_of "$IMG")" -eq 196608 ]

# Padding never exceeds the partition; a full-partition image is accepted.
IMG="$TMP_DIR/near-full.img"
WIBOX_MTD4_SIZE=262144 make_image "$IMG" 250000 250000
WIBOX_MTD4_SIZE=262144 sh "$PAD" "$IMG" >/dev/null
[ "$(size_of "$IMG")" -eq 262144 ]
WIBOX_MTD4_SIZE=262144 sh "$CHECK" --require-padding "$IMG" >/dev/null

# Oversized images are rejected by both tools.
IMG="$TMP_DIR/too-big.img"
make_image "$IMG" 300000 300000
expect_fail env WIBOX_MTD4_SIZE=262144 sh "$PAD" "$IMG"
expect_fail env WIBOX_MTD4_SIZE=262144 sh "$CHECK" "$IMG"

# Wrong magic (e.g. a squashfs rootfs) and truncated cramfs are rejected.
IMG="$TMP_DIR/squashfs.img"
make_image "$IMG" 4096 4096 68737173
expect_fail sh "$CHECK" "$IMG"
IMG="$TMP_DIR/truncated.img"
make_image "$IMG" 4096 8192
expect_fail sh "$CHECK" "$IMG"
expect_fail sh "$CHECK" "$TMP_DIR/missing.img"
expect_fail sh "$PAD" "$TMP_DIR/missing.img"

echo "RESULT image_tools PASS"

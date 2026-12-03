#!/bin/sh
# Host test for boot-time policy: configurable periodic reboot and the
# bounded telnet fallback in include/run.sh.
set -eu

TMP_DIR=$(mktemp -d)
trap 'rm -rf "$TMP_DIR"' EXIT INT TERM
SCHED=include/bin/reboot_schedule.sh
CONF="$TMP_DIR/reboot_schedule"

expect_line() {
    expected="$1"
    shift
    actual=$(sh "$SCHED" "$@" 2>/dev/null)
    if [ "$actual" != "$expected" ]; then
        echo "reboot_schedule $*: expected '$expected' got '$actual'" >&2
        exit 1
    fi
}

# Default is unchanged: Saturday 03:15.
expect_line "15 3 * * 6 reboot" "$TMP_DIR/missing"
: > "$CONF"
expect_line "15 3 * * 6 reboot" "$CONF"
printf '# comment only\n\n' > "$CONF"
expect_line "15 3 * * 6 reboot" "$CONF"

# Custom schedule, with comments and surrounding whitespace.
printf '# nightly\n  30 4 * * *   # every day\n' > "$CONF"
expect_line "30 4 * * * reboot" "$CONF"
printf '0 2 1,15 * */2\n' > "$CONF"
expect_line "0 2 1,15 * */2 reboot" "$CONF"

# Disabled.
for value in off disabled 0 OFF; do
    printf '%s\n' "$value" > "$CONF"
    expect_line "" "$CONF"
done

# Invalid values fall back to the default and warn.
for value in "reboot now" "1 2 3 4" "1 2 3 4 5 6" "a b c d e" "1 2 3 4 5;rm"; do
    printf '%s\n' "$value" > "$CONF"
    expect_line "15 3 * * 6 reboot" "$CONF"
    sh "$SCHED" "$CONF" 2>&1 >/dev/null | grep -q 'invalid schedule'
done

# run.sh: cron uses the helper; no hard-coded reboot line remains.
grep -q '/usr/bin/reboot_schedule.sh /mnt/mtd/reboot_schedule' include/run.sh
if grep -q '^15 3 \* \* 6 reboot' include/run.sh; then
    echo "run.sh still hard-codes the weekly reboot" >&2
    exit 1
fi

# run.sh: telnetd never starts before Dropbear and only as fallback/opt-in.
dropbear_line=$(grep -n 'dropbear -R' include/run.sh | head -1 | cut -d: -f1)
first_telnet=$(grep -n 'telnetd &' include/run.sh | head -1 | cut -d: -f1)
[ -n "$dropbear_line" ] && [ -n "$first_telnet" ]
[ "$first_telnet" -gt "$dropbear_line" ]
grep -q '/mnt/mtd/telnet_enabled' include/run.sh
grep -q 'SSH_STARTED" != 1' include/run.sh
if grep -q 'killall telnetd' include/run.sh; then
    echo "run.sh still relies on killing an always-started telnetd" >&2
    exit 1
fi

echo "RESULT boot_scripts PASS"

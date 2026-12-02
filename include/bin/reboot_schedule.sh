#!/bin/sh
# Print the crontab line for the periodic maintenance reboot.
#
# Configuration file (default /mnt/mtd/reboot_schedule), first non-comment
# line:
#   missing or empty   default weekly reboot, Saturday 03:15
#   off | disabled | 0 no periodic reboot (prints nothing)
#   M H DoM Mon DoW    a five-field cron schedule, e.g. "30 4 * * 0"
# An invalid value falls back to the default and logs a warning on stderr.
# Usage: reboot_schedule.sh [config_file]

DEFAULT_SCHEDULE="15 3 * * 6"
CONFIG="${1:-/mnt/mtd/reboot_schedule}"
SCHEDULE=""

if [ -f "$CONFIG" ]; then
    SCHEDULE=$(sed -e 's/#.*//' -e 's/^[[:space:]]*//' -e 's/[[:space:]]*$//' "$CONFIG" |
        grep -v '^$' | head -n 1)
fi

case "$SCHEDULE" in
    "")
        SCHEDULE="$DEFAULT_SCHEDULE"
        ;;
    off|OFF|disabled|DISABLED|0)
        exit 0
        ;;
esac

# Exactly five fields made only of cron characters.
set -f
# shellcheck disable=SC2086
set -- $SCHEDULE
set +f
VALID=1
[ "$#" -eq 5 ] || VALID=0
for FIELD in "$@"; do
    case "$FIELD" in
        *[!0-9*/,-]*|'') VALID=0 ;;
    esac
done
if [ "$VALID" != 1 ]; then
    echo "reboot_schedule: invalid schedule '$SCHEDULE' in $CONFIG; using default" >&2
    set -f
    # shellcheck disable=SC2086
    set -- $DEFAULT_SCHEDULE
    set +f
fi

echo "$1 $2 $3 $4 $5 reboot"

#!/bin/sh

# Generic application watchdog script
# Usage: app_watchdog.sh <app_name> <app_path> [log_file] [restart_delay] [max_log_size_kb]

APP_NAME="$1"
APP_PATH="$2"
LOG_FILE="${3:-/var/log/${APP_NAME}.log}"
RESTART_DELAY="${4:-5}"
LOG_MAX_SIZE="${5:-100}"  # KB
OTA_GUARD="${WIBOX_OTA_GUARD_PATH:-/tmp/wibox-firmware-update-critical}"
LOG_ROTATE_INTERVAL="${WIBOX_LOG_ROTATE_INTERVAL_SECONDS:-300}"
APP_PID=""
# The script(1) pipeline below reports tee's status, not the daemon's, so the
# wrapped command records the real exit status here.
RC_FILE="${WIBOX_WATCHDOG_RC_PATH:-/tmp/${APP_NAME}.exitstatus}"

case "$LOG_ROTATE_INTERVAL" in
    ''|*[!0-9]*|0) LOG_ROTATE_INTERVAL=300 ;;
esac

# Validation
if [ -z "$APP_NAME" ] || [ -z "$APP_PATH" ]; then
    echo "Usage: $0 <app_name> <app_path> [log_file] [restart_delay] [max_log_size_kb]"
    echo "Example: $0 wibox-media-daemon /usr/bin/wibox-media-daemon"
    echo "Example: $0 my_app /usr/bin/my_app /var/log/custom.log 10 200"
    exit 1
fi

# Check if application exists
if [ ! -f "$APP_PATH" ]; then
    echo "Error: Application $APP_PATH not found!"
    exit 1
fi

# Make sure log directory exists
LOG_DIR=$(dirname "$LOG_FILE")
mkdir -p "$LOG_DIR"

# Background log rotation function
log_rotator() {
    # A background shell function inherits the parent script name. Give this
    # helper a distinct process name so it cannot be mistaken for a second
    # application watchdog in ps/process monitoring.
    printf '%s\n' "wibox-logrotate" > /proc/self/comm 2>/dev/null || true

    while true; do
        sleep "$LOG_ROTATE_INTERVAL"

        if [ -f "$LOG_FILE" ]; then
            # Check file size (in KB)
            LOG_SIZE=$(du -k "$LOG_FILE" | cut -f1)
            if [ $LOG_SIZE -gt $LOG_MAX_SIZE ]; then
                # Copy current log to backup
                cp "$LOG_FILE" "${LOG_FILE}.old"

                # Truncate original log (atomic operation)
                > "$LOG_FILE"

                echo "$(date): Log rotated by background process (was ${LOG_SIZE}KB)" >> "$LOG_FILE"
            fi
        fi
    done
}

# Start background log rotator
log_rotator &
LOG_ROTATOR_PID=$!

# Trap to clean up background process when script exits
cleanup() {
    trap - EXIT INT TERM
    echo "$(date): Cleaning up background processes..." >> "$LOG_FILE"
    if [ -n "${APP_PID:-}" ]; then
        kill "$APP_PID" 2>/dev/null || true
    fi
    kill "$LOG_ROTATOR_PID" 2>/dev/null || true
    exit 0
}

trap cleanup EXIT INT TERM

wait_for_ota_guard() {
    announced=0
    while [ -f "$OTA_GUARD" ]; do
        GUARD_STATE=$(sed -n 's/^state=//p' "$OTA_GUARD" 2>/dev/null | head -1)
        GUARD_PID=$(sed -n 's/^pid=//p' "$OTA_GUARD" 2>/dev/null | head -1)

        # PREPARE means flash has not been touched. If its updater vanished,
        # remove the stale guard and recover the daemon automatically.
        if [ "$GUARD_STATE" = "PREPARE" ]; then
            case "$GUARD_PID" in
                ''|*[!0-9]*) ;;
                *)
                    if ! kill -0 "$GUARD_PID" 2>/dev/null; then
                        echo "$(date): Removing stale pre-flash OTA guard (PID $GUARD_PID)" >> "$LOG_FILE"
                        rm -f "$OTA_GUARD"
                        break
                    fi
                    ;;
            esac
        fi

        if [ "$announced" = 0 ]; then
            echo "$(date): OTA guard active state=${GUARD_STATE:-unknown}; application restart paused" >> "$LOG_FILE"
            announced=1
        fi
        sleep 1
    done
    if [ "$announced" = 1 ] && [ ! -f "$OTA_GUARD" ]; then
        echo "$(date): OTA guard cleared; application restart resumed" >> "$LOG_FILE"
    fi
}

# Turn a shell exit status into a readable description. Statuses above 128
# mean the process was killed by signal (status - 128), e.g. 134 = SIGABRT.
describe_exit() {
    code="$1"
    case "$code" in
        ''|*[!0-9]*)
            echo "code unknown (exit status not recorded)"
            return
            ;;
    esac
    if [ "$code" -gt 128 ] && [ "$code" -lt 192 ]; then
        sig=$((code - 128))
        name=$(kill -l "$sig" 2>/dev/null || true)
        case "$name" in
            ''|*[!A-Z0-9+-]*) name="" ;;
            SIG*) ;;
            *) name="SIG$name" ;;
        esac
        echo "code $code (killed by signal $sig${name:+ $name})"
    else
        echo "code $code"
    fi
}

# Initial log entries
echo "Starting $APP_NAME watchdog (PID: $$)..." >> "$LOG_FILE"
echo "App path: $APP_PATH" >> "$LOG_FILE"
echo "Log file: $LOG_FILE" >> "$LOG_FILE"
echo "Restart delay: ${RESTART_DELAY}s" >> "$LOG_FILE"
echo "Max log size: ${LOG_MAX_SIZE}KB" >> "$LOG_FILE"
echo "Log rotator PID: $LOG_ROTATOR_PID" >> "$LOG_FILE"

# Main watchdog loop
while true; do
    wait_for_ota_guard
    echo "$(date): Starting $APP_NAME" >> "$LOG_FILE"

    # Start the application with logging (busybox compatible with immediate flushing)
    # Method 1: Try script command for line buffering (creates PTY)
    rm -f "$RC_FILE"
    if [ "${WIBOX_WATCHDOG_DIRECT:-0}" != "1" ] && command -v script >/dev/null 2>&1; then
        # script creates a pseudo-terminal which forces line buffering
        # Filter out carriage returns (^M) that script can introduce
        script -q -c "$APP_PATH; echo \$? > '$RC_FILE'" /dev/null 2>&1 | tr -d '\r' | tee -a "$LOG_FILE" >/dev/null &
        APP_PID=$!
        USE_RC_FILE=1
    else
        # Method 2: Direct redirection (no tee delay, but no console output)
        $APP_PATH >> "$LOG_FILE" 2>&1 &
        APP_PID=$!
        USE_RC_FILE=0
    fi

    # Wait for the process to finish
    wait $APP_PID
    EXIT_CODE=$?
    if [ "$USE_RC_FILE" = 1 ]; then
        EXIT_CODE=$(cat "$RC_FILE" 2>/dev/null | tr -d ' \r\n')
        rm -f "$RC_FILE"
    fi

    # If we get here, the app crashed or exited
    echo "$(date): $APP_NAME (PID: $APP_PID) exited with $(describe_exit "$EXIT_CODE"), restarting in ${RESTART_DELAY}s..." >> "$LOG_FILE"
    if [ ! -f "$OTA_GUARD" ]; then
        sleep "$RESTART_DELAY"
    fi
done

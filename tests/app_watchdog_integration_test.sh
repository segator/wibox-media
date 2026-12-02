#!/bin/sh
set -eu

TMP_DIR=$(mktemp -d)
WATCHDOG_PID=""

cleanup() {
    if [ -n "$WATCHDOG_PID" ]; then
        kill "$WATCHDOG_PID" 2>/dev/null || true
        wait "$WATCHDOG_PID" 2>/dev/null || true
    fi
    rm -rf "$TMP_DIR"
}
trap cleanup EXIT INT TERM

APP="$TMP_DIR/fake-app.sh"
cat > "$APP" <<'EOF'
#!/bin/sh
echo start >> "$APP_START_FILE"
sleep "${APP_SLEEP_SECONDS:-0.05}"
exit "${APP_EXIT_CODE:-7}"
EOF
chmod +x "$APP"

# Poll a condition instead of assuming timing: CI runners can be slow, so
# every wait has a generous deadline and reports what it was waiting for.
WAIT_SECONDS="${WIBOX_TEST_WAIT_SECONDS:-15}"

wait_until() {
    attempts=0
    limit=$((WAIT_SECONDS * 20))
    while [ "$attempts" -lt "$limit" ]; do
        if "$@"; then
            return 0
        fi
        attempts=$((attempts + 1))
        sleep 0.05
    done
    echo "timed out after ${WAIT_SECONDS}s waiting for: $*" >&2
    [ -n "${LOG:-}" ] && [ -f "$LOG" ] && sed 's/^/  log: /' "$LOG" >&2
    return 1
}

has_lines() {
    [ -f "$1" ] && [ "$(wc -l < "$1" | tr -d ' ')" -ge "$2" ]
}

wait_for_lines() {
    wait_until has_lines "$1" "$2"
}

log_has() {
    grep -q "$1" "$LOG" 2>/dev/null
}

wait_for_log() {
    wait_until log_has "$1"
}

file_missing() {
    [ ! -e "$1" ]
}

stop_watchdog() {
    kill "$WATCHDOG_PID" 2>/dev/null || true
    wait "$WATCHDOG_PID" 2>/dev/null || true
    WATCHDOG_PID=""
}

if WIBOX_WATCHDOG_DIRECT=1 sh include/bin/app_watchdog.sh missing \
    "$TMP_DIR/not-found" "$TMP_DIR/missing.log" 0 1 >/dev/null 2>&1; then
    echo "missing application was accepted" >&2
    exit 1
fi

STARTS="$TMP_DIR/restart.starts"
LOG="$TMP_DIR/restart.log"
GUARD="$TMP_DIR/restart.guard"
APP_START_FILE="$STARTS" WIBOX_WATCHDOG_DIRECT=1 \
WIBOX_OTA_GUARD_PATH="$GUARD" WIBOX_LOG_ROTATE_INTERVAL_SECONDS=60 \
    sh include/bin/app_watchdog.sh fake "$APP" "$LOG" 0 64 &
WATCHDOG_PID=$!
wait_for_lines "$STARTS" 2
wait_for_log 'exited with code 7, restarting'
stop_watchdog

STARTS="$TMP_DIR/prepare.starts"
LOG="$TMP_DIR/prepare.log"
GUARD="$TMP_DIR/prepare.guard"
printf 'state=PREPARE\npid=999999\n' > "$GUARD"
APP_START_FILE="$STARTS" WIBOX_WATCHDOG_DIRECT=1 \
WIBOX_OTA_GUARD_PATH="$GUARD" WIBOX_LOG_ROTATE_INTERVAL_SECONDS=60 \
    sh include/bin/app_watchdog.sh fake "$APP" "$LOG" 0 64 &
WATCHDOG_PID=$!
wait_for_lines "$STARTS" 1
wait_until file_missing "$GUARD"
wait_for_log 'Removing stale pre-flash OTA guard'
stop_watchdog

STARTS="$TMP_DIR/flashing.starts"
LOG="$TMP_DIR/flashing.log"
GUARD="$TMP_DIR/flashing.guard"
printf 'state=FLASHING\npid=999999\n' > "$GUARD"
APP_START_FILE="$STARTS" WIBOX_WATCHDOG_DIRECT=1 \
WIBOX_OTA_GUARD_PATH="$GUARD" WIBOX_LOG_ROTATE_INTERVAL_SECONDS=60 \
    sh include/bin/app_watchdog.sh fake "$APP" "$LOG" 0 64 &
WATCHDOG_PID=$!
# The watchdog has seen the guard once it logs the pause; no app may start.
wait_for_log 'OTA guard active state=FLASHING'
[ ! -e "$STARTS" ]
[ -e "$GUARD" ]
rm -f "$GUARD"
wait_for_lines "$STARTS" 1
wait_for_log 'OTA guard cleared; application restart resumed'
stop_watchdog

STARTS="$TMP_DIR/rotation.starts"
LOG="$TMP_DIR/rotation.log"
GUARD="$TMP_DIR/rotation.guard"
dd if=/dev/zero of="$LOG" bs=1024 count=3 2>/dev/null
APP_START_FILE="$STARTS" APP_SLEEP_SECONDS=5 WIBOX_WATCHDOG_DIRECT=1 \
WIBOX_OTA_GUARD_PATH="$GUARD" WIBOX_LOG_ROTATE_INTERVAL_SECONDS=1 \
    sh include/bin/app_watchdog.sh fake "$APP" "$LOG" 0 1 &
WATCHDOG_PID=$!
# The rotator copies to .old, truncates, then logs: wait for the last step.
wait_for_log 'Log rotated by background process'
[ -s "$LOG.old" ]
stop_watchdog

# A crash by signal is reported as such, not as a clean exit.
CRASH_APP="$TMP_DIR/crash-app.sh"
printf '%s\n' '#!/bin/sh' 'echo start >> "$APP_START_FILE"' 'kill -ABRT $$' > "$CRASH_APP"
chmod +x "$CRASH_APP"
STARTS="$TMP_DIR/crash.starts"
LOG="$TMP_DIR/crash.log"
APP_START_FILE="$STARTS" WIBOX_WATCHDOG_DIRECT=1 \
WIBOX_OTA_GUARD_PATH="$TMP_DIR/crash.guard" WIBOX_LOG_ROTATE_INTERVAL_SECONDS=60 \
    sh include/bin/app_watchdog.sh fake "$CRASH_APP" "$LOG" 0 64 &
WATCHDOG_PID=$!
wait_for_lines "$STARTS" 2
wait_for_log 'exited with code 134 (killed by signal 6 SIGABRT)'
stop_watchdog

# Through script(1) the pipeline status is tee's; the real status must win.
if command -v script >/dev/null 2>&1 &&
   script -q -c true /dev/null >/dev/null 2>&1; then
    STARTS="$TMP_DIR/script.starts"
    LOG="$TMP_DIR/script.log"
    APP_START_FILE="$STARTS" WIBOX_WATCHDOG_RC_PATH="$TMP_DIR/script.rc" \
    WIBOX_OTA_GUARD_PATH="$TMP_DIR/script.guard" WIBOX_LOG_ROTATE_INTERVAL_SECONDS=60 \
        sh include/bin/app_watchdog.sh fake "$APP" "$LOG" 0 64 &
    WATCHDOG_PID=$!
    wait_for_lines "$STARTS" 2
    wait_for_log 'exited with code 7, restarting'
    if grep -q 'exited with code 0' "$LOG"; then
        echo "script mode logged tee status instead of the app status" >&2
        exit 1
    fi
    stop_watchdog
else
    echo "SKIP app_watchdog script(1) mode: script -c unavailable"
fi

echo "RESULT app_watchdog_integration PASS"

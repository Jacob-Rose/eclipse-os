#!/usr/bin/env bash
# Compile and upload in one go. ./upload.sh [obelisk|whiteboard|jacket] [deploy|dev] [-p PORT]
#
# One command rather than compile-then-upload because `arduino-cli upload` on
# its own sends whatever the sketch's build cache last held - which, now that
# the relic and the mode are build flags, may be a different sculpture's
# firmware than the one you just asked for. Without -p it takes the first
# board of the relic's kind on the bus (see firmware_find_port), and resets it
# into the bootloader over USB - no BOOTSEL button.
set -u
export PATH="$HOME/.local/bin:$PATH"
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
. "$REPO/tools/firmware-env.sh" "$@"

firmware_check_secrets "$REPO"
firmware_find_port
firmware_describe
echo "port:   $PORT"
echo
# The core's uf2conv.py looks for the bootloader drive under both /run/media
# and /var/run/media; where /var/run links to /run (most distros) it finds the
# one drive twice, writes it, then fails writing it again after the board has
# rebooted. So a failure after a "Wrote" line, with the board's port back, is
# the success it looks like.
LOG="$(mktemp)"
trap 'rm -f "$LOG"' EXIT
cd "$REPO" && arduino-cli compile "${BUILD_ARGS[@]}" --upload -p "$PORT" --verbose eclipse-os.ino 2>&1 | tee "$LOG"
STATUS=${PIPESTATUS[0]}
if [ "$STATUS" -ne 0 ] && grep -q "^Wrote [0-9]* bytes to .*NEW.UF2" "$LOG"; then
    for _ in $(seq 20); do
        [ -e "$PORT" ] && break
        sleep 0.5
    done
    if [ -e "$PORT" ]; then
        echo
        echo "upload ok: the image was written and $PORT is back (the error above is uf2conv finding the drive twice)"
        exit 0
    fi
fi
exit "$STATUS"

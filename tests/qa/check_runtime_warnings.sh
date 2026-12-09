#!/usr/bin/env bash
set -euo pipefail

KDROP_BIN="${1:?Usage: check_runtime_warnings.sh <path-to-kdrop>}"
TMP_ROOT="$(mktemp -d)"
trap 'rm -rf "$TMP_ROOT"' EXIT

for loc in C pl_PL.UTF-8; do
    RUN_DIR="$TMP_ROOT/$loc"
    mkdir -p "$RUN_DIR/runtime" "$RUN_DIR/cfg" "$RUN_DIR/data"
    chmod 700 "$RUN_DIR/runtime"
    LOG_FILE="$RUN_DIR/stderr.log"

    set +e
    XDG_RUNTIME_DIR="$RUN_DIR/runtime" \
    XDG_CONFIG_HOME="$RUN_DIR/cfg" \
    XDG_DATA_HOME="$RUN_DIR/data" \
    QT_QPA_PLATFORM=offscreen \
    LC_ALL="$loc" \
    dbus-run-session -- timeout 3s "$KDROP_BIN" --mock >"$LOG_FILE" 2>&1
    rc=$?
    set -e

    if [ "$rc" -ne 124 ]; then
        echo "Unexpected exit code $rc for locale $loc" >&2
        cat "$LOG_FILE" >&2
        exit 1
    fi

    if grep -E "QString::arg: Argument missing|Created graphical object was not placed in the graphics scene|ReferenceError|TypeError" "$LOG_FILE"; then
        echo "Detected forbidden runtime warnings for locale $loc" >&2
        exit 1
    fi
done

echo "Runtime warning check passed for C and pl_PL.UTF-8."

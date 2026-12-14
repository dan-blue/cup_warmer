#!/usr/bin/env bash
set -e
cd -- "$(dirname -- "$0")"

if (( $# > 1 )); then
    echo "Usage: $0 [serial-port]" >&2
    exit 2
fi

port=${1:-${ESPPORT:-}}
if [[ -n "$port" ]]; then
    exec bash scripts/run-idf.sh -p "$port" flash
fi
# With no explicit port, ESP-IDF detects the attached Espressif device.
exec bash scripts/run-idf.sh flash

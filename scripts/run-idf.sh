#!/usr/bin/env bash
set -e

# Both entry points run here from the project root. Use a dedicated build
# directory because the existing build/ cache came from the alarm_clock checkout.
if command -v idf.py >/dev/null && [[ -n "${IDF_PATH:-}" ]]; then
    idf.py -B build/firmware "$@"
else
    activation="$HOME/.espressif/tools/activate_idf_v6.1.sh"
    if [[ ! -r "$activation" ]]; then
        echo "Activate ESP-IDF v6.1 and run the script again." >&2
        exit 1
    fi
    # The Espressif installer checks the shell name when its script is sourced.
    exec bash -ec 'source "$1" && shift && idf.py -B build/firmware "$@"' bash "$activation" "$@"
fi

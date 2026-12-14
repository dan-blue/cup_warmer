#!/usr/bin/env bash
set -eo pipefail
cd -- "$(dirname -- "$0")"

graph=()
if [[ ${1:-} == --graph ]]; then
    graph=(--graph)
    shift
fi
if (( $# > 1 )) || [[ ${1:-} == -* ]]; then
    echo "Usage: $0 [--graph] [serial-port]" >&2
    [[ ${1:-} == --help ]]
    exit
fi

port=${1:-${ESPPORT:-}}
options=()
if [[ -n "$port" ]]; then
    options=(-p "$port")
fi
bash scripts/run-idf.sh "${options[@]}" monitor | python3 -u scripts/temperature_graph.py "${graph[@]}"

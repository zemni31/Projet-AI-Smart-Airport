#!/bin/bash
# Usage : ./run_demo.sh [multi]            (mode autonome avec node_b en C)
#         ./run_demo.sh --real-ia [multi]  (mode integre avec ../ia/risk_server.py)
cd "$(dirname "$0")" || exit 1
make -s || exit 1

REAL_IA=0
if [ "$1" = "--real-ia" ]; then
    REAL_IA=1
    shift
fi

cleanup() {
    kill $PIDS 2>/dev/null
    wait 2>/dev/null
}
trap cleanup EXIT INT TERM

./node_p & PIDS="$!"
if [ "$REAL_IA" -eq 1 ]; then
    (cd ../ia && python3 risk_server.py --port 5002) & PIDS="$PIDS $!"
    sleep 1.2
else
    ./node_b & PIDS="$PIDS $!"
fi
./node_c & PIDS="$PIDS $!"
sleep 0.5

./node_a "$@"
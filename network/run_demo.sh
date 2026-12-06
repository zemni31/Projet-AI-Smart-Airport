#!/bin/bash
# Demo complete sur une machine : lance P, B, C puis A, et nettoie a la fin.
# Usage : ./run_demo.sh          (TU701 seul)
#         ./run_demo.sh multi    (TU701 + TU703)

cd "$(dirname "$0")" || exit 1
make -s || exit 1

cleanup() {
    kill "$PID_P" "$PID_B" "$PID_C" 2>/dev/null
    wait 2>/dev/null
}
trap cleanup EXIT INT TERM

./node_p & PID_P=$!
./node_b & PID_B=$!
./node_c & PID_C=$!
sleep 0.5

./node_a "$@"
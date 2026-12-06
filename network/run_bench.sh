#!/bin/bash
# Mesure la latence TCP a 10, 100 et 1000 msg/s -> latency.csv
cd "$(dirname "$0")" || exit 1
make -s || exit 1
rm -f latency.csv

cleanup() {
    kill "$PID" 2>/dev/null
    wait 2>/dev/null
}
trap cleanup EXIT INT TERM

./bench_server >/dev/null & PID=$!
sleep 0.5
# Usage : ./bench <msg_par_seconde> <nb_messages> [taille_padding]
./bench 10   100
./bench 100  1000
./bench 1000 5000
./bench 1000 5000 300     # messages plus lourds (~350 octets)

echo "Resultats enregistres dans latency.csv" 
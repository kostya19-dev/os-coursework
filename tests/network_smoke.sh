#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
pid=''
cleanup() {
    [ -n "$pid" ] && kill "$pid" 2>/dev/null || true
    rm -rf "$tmp"
}
trap cleanup EXIT
./build/udp_load receive 39571 2 > "$tmp/receiver.txt" &
pid=$!
i=0
until grep -q 'готов' "$tmp/receiver.txt"; do
    i=$((i + 1))
    [ "$i" -lt 100 ] || { echo 'Приёмник не запустился.' >&2; exit 1; }
    sleep 0.02
done
./build/udp_load send 127.0.0.1 39571 100 64 1000
wait "$pid"
pid=''
cat "$tmp/receiver.txt"
grep -q 'Принято: 100;' "$tmp/receiver.txt"

#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
ctl=./build/netrxctl
load=./build/udp_load
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
f="$tmp/stats"
header='# netrx_stats_v1 cpu snapshot_ns entries completed total_ns max_ns avg_ns orphan_exits repeated_entries rejected active overwritten'

printf '%s\n0 1000 2 2 100 60 50 0 0 0 0 0\n1 1000 1 1 200 200 200 0 0 0 0 0\n' "$header" > "$f"
out=$(LC_ALL=C "$ctl" "$f")
echo "$out" | grep -q 'среднее: 100.000 нс' || { echo "Неверное среднее: $out" >&2; exit 1; }

bad() {
    printf '%b' "$1" > "$f"
    if "$ctl" "$f" >/dev/null 2>&1; then
        echo "Не отклонён файл: $1" >&2
        exit 1
    fi
}
bad ''
bad "$header\n"
bad "$header\n0 1\n"
bad "$header\n0 1 1 1 10 10 9 0 0 0 0 0\n"
bad "$header\n-1 1 0 0 0 0 0 0 0 0 0 0\n"
bad "$header\n0 1 0 0 0 0 0 0 0 0 0 0\n0 1 0 0 0 0 0 0 0 0 0 0\n"

printf '%s\n0 1 0 0 0 0 0 0 0 0 0 0\n' "$header" > "$f"
"$ctl" "$f" >/dev/null

for args in 'send bad 5001 1 10 0' 'receive -1 1' 'send 127.0.0.1 5001 1 1401 0'; do
    set +e
    "$load" $args >/dev/null 2>&1
    code=$?
    set -e
    [ "$code" -eq 2 ] || { echo "udp_load $args: код $code" >&2; exit 1; }
done
echo 'Проверки чтения статистики, взвешенного среднего и ошибочных аргументов — пройдены.'

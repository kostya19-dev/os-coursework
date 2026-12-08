#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
REPEATS=${REPEATS:-5}
PORT=${PORT:-39573}
if [ "$(id -u)" -ne 0 ]; then
    echo 'Требуются права администратора.' >&2
    exit 1
fi
if [ -e /sys/module/netrx_monitor ]; then
    echo 'Модуль уже загружен; серия не будет изменять чужой сеанс.' >&2
    exit 1
fi
out="results/series-$(date +%Y%m%d-%H%M%S)"
mkdir -p "$out"
loaded=0
receiver_pid=''
cleanup() {
    if [ -n "$receiver_pid" ]; then
        kill "$receiver_pid" 2>/dev/null || true
        wait "$receiver_pid" 2>/dev/null || true
    fi
    if [ "$loaded" -eq 1 ]; then rmmod netrx_monitor; fi
}
trap cleanup EXIT

{
    echo "kernel: $(uname -r)"
    echo "date: $(date -Is)"
    lscpu | grep -E '^(Architecture|CPU\(s\)|Model name|Thread|Core|Socket|Hypervisor)'
    grep MemTotal /proc/meminfo
    grep -E 'PRETTY_NAME' /etc/os-release
} > "$out/environment.txt"

netrx_sum() { awk '/NET_RX:/ { s = 0; for (i = 2; i <= NF; ++i) s += $i; print s }' /proc/softirqs; }

stats_sum() {
    awk '!/^#/ { n += $4; t += $5; if ($6 > m) m = $6; e += $3; o += $8; r += $9; j += $10;
                 if ($4 > 0) u += 1 }
         END { printf "%d %d %d %d %d %d %d %d", n, t, m, e, o, r, j, u }' "$1"
}

printf 'series\tmode\tsize\tpause_us\tcount\trepeat\tsent\tsend_s\treceived\tsoftirq_netrx\tcompleted\ttotal_ns\tmax_ns\tentries\torphan\trepeated\trejected\tcpus\n' \
    > "$out/summary.tsv"

run=0
experiment() {
    local series=$1 mode=$2 size=$3 pause=$4 count=$5 rep=$6 dir sent send_s received s0 s1 st
    run=$((run + 1))
    dir=$(printf '%s/run-%03d' "$out" "$run")
    mkdir -p "$dir"
    case $mode in
        stats) insmod kernel/netrx_monitor.ko record_events=0; loaded=1 ;;
        log) insmod kernel/netrx_monitor.ko record_events=1; loaded=1 ;;
    esac
    s0=$(netrx_sum)
    ./build/udp_load receive "$PORT" 600 > "$dir/receiver.txt" &
    receiver_pid=$!
    for _ in $(seq 100); do grep -q 'готов' "$dir/receiver.txt" && break; sleep 0.02; done
    ./build/udp_load send 127.0.0.1 "$PORT" "$count" "$size" "$pause" > "$dir/sender.txt"
    sleep 0.2
    kill -TERM "$receiver_pid" 2>/dev/null || true
    wait "$receiver_pid" 2>/dev/null || true
    receiver_pid=''
    s1=$(netrx_sum)
    if [ "$mode" != off ]; then
        cat /proc/netrx_monitor/stats > "$dir/stats.txt"
        [ "$mode" = log ] && cat /proc/netrx_monitor/events > "$dir/events.txt"
        rmmod netrx_monitor
        loaded=0
        st=$(stats_sum "$dir/stats.txt")
    else
        st='0 0 0 0 0 0 0 0'
    fi
    sent=$(sed -n 's/^Передано: \([0-9]*\);.*время: \([0-9.]*\) с\./\1 \2/p' "$dir/sender.txt")
    received=$(sed -n 's/^Принято: \([0-9]*\);.*/\1/p' "$dir/receiver.txt")
    printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$series" "$mode" "$size" "$pause" \
        "$count" "$rep" "${sent% *}" "${sent#* }" "$received" "$((s1 - s0))" \
        "$(echo "$st" | tr ' ' '\t')" >> "$out/summary.tsv"
}

insmod kernel/netrx_monitor.ko record_events=1
loaded=1
cat /proc/netrx_monitor/stats > "$out/background-before.txt"
sleep "${BACKGROUND_S:-10}"
cat /proc/netrx_monitor/stats > "$out/background-after.txt"
cat /proc/netrx_monitor/events > "$out/background-events.txt"
rmmod netrx_monitor
loaded=0

for rep in $(seq "$REPEATS"); do
    for size in 64 512 1400; do experiment size log "$size" 0 100000 "$rep"; done
    for pause in 1000 100 10; do experiment rate log 512 "$pause" 5000 "$rep"; done
    for mode in off stats log; do experiment overhead "$mode" 512 0 300000 "$rep"; done
done
printf 'Серии завершены. Результаты: %s\n' "$out"

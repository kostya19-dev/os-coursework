#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
if [ "$(id -u)" -ne 0 ]; then
    echo 'Требуются права администратора.' >&2
    exit 1
fi
if [ -e /sys/module/netrx_monitor ]; then
    echo 'Модуль уже загружен. Проверка не будет изменять чужой сеанс наблюдения.' >&2
    exit 1
fi
out="results/kernel-$(date +%Y%m%d-%H%M%S)"
mkdir -p "$out"
loaded=0
receiver_pid=''
cleanup() {
    if [ -n "$receiver_pid" ]; then
        kill "$receiver_pid" 2>/dev/null || true
        wait "$receiver_pid" 2>/dev/null || true
    fi
    if [ "$loaded" -eq 1 ]; then
        rmmod netrx_monitor
    fi
}
trap cleanup EXIT
uname -a > "$out/environment.txt"
lscpu >> "$out/environment.txt"
insmod kernel/netrx_monitor.ko record_events=1
loaded=1
cat /proc/netrx_monitor/stats > "$out/before.txt"
cat /proc/softirqs > "$out/softirqs-before.txt"
./build/udp_load receive 39572 3 > "$out/receiver.txt" &
receiver_pid=$!
for i in {1..50}; do
    if grep -q 'готов' "$out/receiver.txt"; then break; fi
    sleep 0.02
done
grep -q 'готов' "$out/receiver.txt"
./build/udp_load send 127.0.0.1 39572 1000 256 1000 > "$out/sender.txt"
wait "$receiver_pid"
receiver_pid=''
cat /proc/netrx_monitor/stats > "$out/after.txt"
cat /proc/softirqs > "$out/softirqs-after.txt"
cat /proc/netrx_monitor/events > "$out/events.txt"
./build/netrxctl "$out/after.txt" > "$out/summary.txt"
./build/check_kernel "$out" | tee "$out/check.txt"
rmmod netrx_monitor
loaded=0
test ! -e /proc/netrx_monitor
insmod kernel/netrx_monitor.ko record_events=0
loaded=1
cat /proc/netrx_monitor/events > "$out/events-disabled.txt"
if grep -qE '^[0-9]' "$out/events-disabled.txt"; then
    echo 'Ошибка: журнал не отключён.' >&2
    exit 1
fi
rmmod netrx_monitor
loaded=0
printf 'Проверка загрузки, событий, статистики и выгрузки пройдена. Результаты: %s\n' "$out"

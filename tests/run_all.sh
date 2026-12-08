#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
if [ "$(id -u)" -ne 0 ]; then
    echo 'Запустите через sudo: sudo bash tests/run_all.sh' >&2
    exit 1
fi
owner=${SUDO_USER:-root}
as_user() { sudo -u "$owner" "$@"; }

echo '== Сборка'
as_user make clean >/dev/null 2>&1 || true
as_user make
echo '== Проверки без загрузки модуля'
as_user make test
as_user make smoke
echo '== Испытание модуля'
bash tests/integration.sh
echo '== Серии опытов (несколько минут)'
bash tests/series.sh
d=$(ls -d results/series-* | tail -1)
sh tests/aggregate.sh "$d" > "$d/aggregate.tsv"
{
    echo "os: $(. /etc/os-release && echo "$PRETTY_NAME")"
    echo "kernel: $(uname -r)"
    echo "gcc: $(gcc -dumpfullversion)"
    grep -E '^CONFIG_(PREEMPT|HZ=|PREEMPT_RT)' "/boot/config-$(uname -r)" 2>/dev/null || true
    lscpu
    free -m
} > results/system.txt
chown -R "$owner" results
echo "Готово. Результаты: results/ (свод: $d/aggregate.tsv)"

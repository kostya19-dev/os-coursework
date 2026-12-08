#!/bin/sh
set -eu
LC_ALL=C
export LC_ALL
dir=${1:?Укажите каталог серии}
awk -F'\t' 'NR > 1 {
    key = $1 "\t" $2 "\t" $3 "\t" $4
    if (!(key in n)) order[++k] = key
    n[key]++
    t = $8; st[key] += t; st2[key] += t * t
    rate = $11 / $8; rt[key] += rate
    if ($11 > 0) { a = $12 / $11; av[key] += a; av2[key] += a * a }
    if ($13 > mx[key]) mx[key] = $13
    mxs[key] += $13
    if (!(key in mn) || $13 < mn[key]) mn[key] = $13
    lost[key] += $7 - $9
    bad[key] += $15 + $16 + $17
    sq[key] += $10 - $11
}
END {
    print "series\tmode\tsize\tpause_us\tn\tsend_s_mean\tsend_s_sd\tcalls_per_s\tavg_ns_mean\tavg_ns_sd\tmax_ns_min\tmax_ns_mean\tmax_ns_max\tlost\tviolations\tsoftirq_minus_completed"
    for (i = 1; i <= k; ++i) {
        key = order[i]; c = n[key]
        ms = st[key] / c; ss = sqrt((st2[key] - c * ms * ms) / (c > 1 ? c - 1 : 1))
        ma = av[key] / c; sa = (ma > 0) ? sqrt((av2[key] - c * ma * ma) / (c > 1 ? c - 1 : 1)) : 0
        printf "%s\t%d\t%.4f\t%.4f\t%.0f\t%.0f\t%.0f\t%d\t%.0f\t%d\t%d\t%d\t%d\n", key, c, ms, ss,
            rt[key] / c, ma, sa, mn[key], mxs[key] / c, mx[key], lost[key], bad[key], sq[key]
    }
}' "$dir/summary.tsv"

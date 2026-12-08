#include <assert.h>
#include <stdio.h>
#include "rx_account.h"
int main(void)
{
    struct rx_account a = {0}, b = {0};
    rx_u64 dt = 0;
    assert(rx_end(&a, 10, &dt) == 0 && a.orphan_exits == 1);
    rx_begin(&a, 100); rx_begin(&b, 120);
    assert(rx_end(&a, 140, &dt) == 1 && dt == 40);
    assert(rx_end(&b, 220, &dt) == 1 && dt == 100);
    rx_begin(&a, 200);
    assert(rx_end(&a, 260, &dt) == 1 && dt == 60);
    assert(a.completed == 2 && a.total_ns == 100 && a.max_ns == 60);
    assert(a.total_ns / a.completed == 50);
    rx_begin(&a, 300); rx_begin(&a, 310);
    assert(a.repeated_entries == 1);
    assert(rx_end(&a, 310, &dt) == 1 && dt == 0);
    rx_begin(&a, 500);
    assert(rx_end(&a, 499, &dt) == -1 && a.rejected == 1 && !a.active);
    a.total_ns = RX_U64_MAX - 1;
    rx_begin(&a, 600);
    assert(rx_end(&a, 602, &dt) == -1 && a.total_ns == RX_U64_MAX - 1);
    a.completed = RX_U64_MAX;
    rx_begin(&a, 700);
    assert(rx_end(&a, 700, &dt) == -1 && a.completed == RX_U64_MAX);
    a.entries = RX_U64_MAX;
    rx_begin(&a, 800);
    assert(a.entries == RX_U64_MAX);
    puts("Проверки: пары, независимость процессоров, среднее, максимум, нулевая длительность, непарные события и переполнение — пройдены.");
    return 0;
}

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <inttypes.h>
#include <string.h>
#include <errno.h>
#include <locale.h>
#include <ctype.h>

int main(int argc, char **argv)
{
    const char *path = argc == 2 ? argv[1] : "/proc/netrx_monitor/stats";
    char line[1024], extra;
    FILE *input;
    unsigned int cpu, active, rows = 0, last_cpu = 0;
    uint64_t stamp, entries, n, total, maximum, avg, orphan, repeated, rejected, lost;
    long double sum_n = 0, sum_time = 0;
    uint64_t global_max = 0;
    setlocale(LC_ALL, "");
    if (argc > 2) {
        fprintf(stderr, "Использование: %s [файл_статистики]\n", argv[0]);
        return 2;
    }
    input = fopen(path, "r");
    if (!input) {
        fprintf(stderr, "Не удалось открыть %s: %s\n", path, strerror(errno));
        return 1;
    }
    if (!fgets(line, sizeof(line), input) ||
        strncmp(line, "# netrx_stats_v1 ", 17) != 0)
        goto invalid;
    printf("Процессор  Начала  Завершения  Среднее, нс  Максимум, нс  Нарушения  Вытеснено\n");
    while (fgets(line, sizeof(line), input)) {
        int fields;
        for (const unsigned char *p = (const unsigned char *)line; *p; ++p)
            if (!isdigit(*p) && !isspace(*p))
                goto invalid;
        fields = sscanf(line, "%u %" SCNu64 " %" SCNu64 " %" SCNu64
                            " %" SCNu64 " %" SCNu64 " %" SCNu64 " %" SCNu64
                            " %" SCNu64 " %" SCNu64 " %u %" SCNu64 " %c",
                            &cpu, &stamp, &entries, &n, &total, &maximum, &avg,
                            &orphan, &repeated, &rejected, &active, &lost, &extra);
        if (fields != 12 || (rows && cpu <= last_cpu) || active > 1 || n > entries ||
            avg != (n ? total / n : 0) || maximum > total ||
            (n && avg > maximum) || (!n && (total || maximum)))
            goto invalid;
        printf("%9u  %6" PRIu64 "  %10" PRIu64 "  %11" PRIu64
               "  %12" PRIu64 "  %" PRIu64 "/%" PRIu64 "/%" PRIu64
               "  %" PRIu64 "%s\n", cpu, entries, n, avg, maximum,
               orphan, repeated, rejected, lost, active ? "  выполняется" : "");
        sum_n += n;
        sum_time += total;
        if (maximum > global_max)
            global_max = maximum;
        last_cpu = cpu;
        ++rows;
    }
    if (ferror(input) || !rows)
        goto invalid;
    fclose(input);
    if (sum_n)
        printf("Всего завершений: %.0Lf; среднее: %.3Lf нс; максимум: %" PRIu64 " нс.\n",
               sum_n, sum_time / sum_n, global_max);
    else
        printf("Завершённых измерений пока нет.\n");
    printf("Нарушения: завершение без начала / повторное начало / отклонённая пара.\n");
    return 0;
invalid:
    fprintf(stderr, "Ошибка: неполный или некорректный файл статистики.\n");
    fclose(input);
    return 1;
}

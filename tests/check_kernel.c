#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_CPUS 1024
#define STATS_FIELDS 12

struct row {
    int present;
    uint64_t v[STATS_FIELDS];
};

static int fail(const char *message)
{
    fprintf(stderr, "Ошибка: %s\n", message);
    return 1;
}

static int read_stats(const char *dir, const char *name, struct row *rows)
{
    char path[4096], line[1024];
    FILE *f;
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    f = fopen(path, "r");
    if (!f)
        return -1;
    while (fgets(line, sizeof(line), f)) {
        uint64_t v[STATS_FIELDS];
        if (line[0] == '#')
            continue;
        if (sscanf(line, "%" SCNu64 " %" SCNu64 " %" SCNu64 " %" SCNu64
                         " %" SCNu64 " %" SCNu64 " %" SCNu64 " %" SCNu64
                         " %" SCNu64 " %" SCNu64 " %" SCNu64 " %" SCNu64,
                   &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7],
                   &v[8], &v[9], &v[10], &v[11]) != STATS_FIELDS ||
            v[0] >= MAX_CPUS) {
            fclose(f);
            return -1;
        }
        rows[v[0]].present = 1;
        memcpy(rows[v[0]].v, v, sizeof(v));
    }
    fclose(f);
    return 0;
}

enum { CPU, STAMP, ENTRIES, DONE, TOTAL, MAXIMUM, AVG, ORPHAN, REPEAT, REJECT, ACTIVE, LOST };

static int check_stats(const char *dir)
{
    static struct row before[MAX_CPUS], after[MAX_CPUS];
    uint64_t growth = 0;
    if (read_stats(dir, "before.txt", before) || read_stats(dir, "after.txt", after))
        return fail("не удалось прочитать before.txt или after.txt");
    for (int c = 0; c < MAX_CPUS; ++c) {
        const uint64_t *b = after[c].v, *a = before[c].v;
        if (before[c].present != after[c].present)
            return fail("наборы процессоров до и после различаются");
        if (!after[c].present)
            continue;
        if (b[DONE] > b[ENTRIES] || b[AVG] != (b[DONE] ? b[TOTAL] / b[DONE] : 0) ||
            b[MAXIMUM] > b[TOTAL] || (b[DONE] && b[AVG] > b[MAXIMUM]))
            return fail("нарушены соотношения показателей");
        if (b[REPEAT] || b[REJECT])
            return fail("есть повторные начала или отклонённые пары");
        if (b[DONE] < a[DONE])
            return fail("число завершений уменьшилось");
        growth += b[DONE] - a[DONE];
    }
    if (!growth)
        return fail("нет завершённых обработок за время нагрузки");
    printf("Прирост завершённых обработок: %" PRIu64 "\n", growth);
    return 0;
}

static int check_events(const char *dir)
{
    static struct { int seen; uint64_t seq, stamp; unsigned kind; } prev[MAX_CPUS];
    char path[4096], line[256];
    unsigned long pairs = 0;
    FILE *f;
    snprintf(path, sizeof(path), "%s/events.txt", dir);
    f = fopen(path, "r");
    if (!f)
        return fail("не удалось открыть events.txt");
    while (fgets(line, sizeof(line), f)) {
        unsigned cpu, kind;
        uint64_t seq, stamp, dt;
        if (line[0] == '#')
            continue;
        if (sscanf(line, "%u %" SCNu64 " %" SCNu64 " %u %" SCNu64,
                   &cpu, &seq, &stamp, &kind, &dt) != 5 || cpu >= MAX_CPUS) {
            fclose(f);
            return fail("повреждённая строка журнала");
        }
        if (prev[cpu].seen) {
            if (seq != prev[cpu].seq + 1 || stamp < prev[cpu].stamp) {
                fclose(f);
                return fail("нарушен порядок записей журнала");
            }
            if (kind == 2 && prev[cpu].kind == 1) {
                if (dt != stamp - prev[cpu].stamp) {
                    fclose(f);
                    return fail("длительность не равна разности отметок");
                }
                ++pairs;
            }
        }
        prev[cpu].seen = 1;
        prev[cpu].seq = seq;
        prev[cpu].stamp = stamp;
        prev[cpu].kind = kind;
    }
    fclose(f);
    if (!pairs)
        return fail("в журнале нет полных пар");
    printf("Полных пар в журнале: %lu\n", pairs);
    return 0;
}

static int check_snapshot(const char *proc_path)
{
    static char first[1 << 16], second[1 << 16];
    size_t n1, n2;
    FILE *f = fopen(proc_path, "rb");
    if (!f)
        return fail("не удалось открыть файл статистики модуля");
    setvbuf(f, NULL, _IONBF, 0);
    n1 = fread(first, 1, 17, f);
    n1 += fread(first + n1, 1, sizeof(first) - n1, f);
    rewind(f);
    n2 = fread(second, 1, sizeof(second), f);
    fclose(f);
    if (n1 != n2 || memcmp(first, second, n1))
        return fail("повторное чтение вернуло другие данные");
    return 0;
}

int main(int argc, char **argv)
{
    const char *proc_path = argc == 3 ? argv[2] : "/proc/netrx_monitor/stats";
    if (argc < 2 || argc > 3) {
        fprintf(stderr, "Использование: %s каталог [файл_статистики]\n", argv[0]);
        return 2;
    }
    if (check_stats(argv[1]) || check_events(argv[1]) || check_snapshot(proc_path))
        return 1;
    puts("Проверки статистики, пар событий и неизменяемой копии пройдены.");
    return 0;
}

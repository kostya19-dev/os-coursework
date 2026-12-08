#include <linux/module.h>
#include <linux/interrupt.h>
#include <linux/tracepoint.h>
#include <linux/percpu.h>
#include <linux/spinlock.h>
#include <linux/timekeeping.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>
#include <linux/cpu.h>
#include <linux/math64.h>
#include "rx_account.h"

#define RX_EVENTS 256U
#define RX_MEMORY_LIMIT (32UL * 1024 * 1024)
static bool record_events = true;
module_param(record_events, bool, 0444);
MODULE_PARM_DESC(record_events, "Записывать последние события (256 на процессор)");

struct rx_event {
    u64 sequence, time_ns, duration_ns;
    unsigned int kind;
};
struct rx_cpu {
    raw_spinlock_t lock;
    struct rx_account account;
    struct rx_event *events;
    u64 event_sequence, overwritten;
    unsigned int head, used;
};
struct rx_snapshot_cpu {
    struct rx_account account;
    u64 time_ns, overwritten;
    unsigned int cpu, used;
};
struct rx_snapshot {
    unsigned int count;
    bool with_events;
    struct rx_snapshot_cpu *cpus;
    struct rx_event *events;
};
static struct rx_cpu __percpu *rx_cpus;
static struct tracepoint *tp_entry, *tp_exit;
static struct proc_dir_entry *rx_dir;
static bool enabled;

static void record_event(struct rx_cpu *cpu, unsigned int kind, u64 now, u64 dt)
{
    struct rx_event *event;
    if (!record_events)
        return;
    event = &cpu->events[cpu->head];
    event->sequence = ++cpu->event_sequence;
    event->time_ns = now;
    event->duration_ns = dt;
    event->kind = kind;
    cpu->head = (cpu->head + 1) % RX_EVENTS;
    if (cpu->used < RX_EVENTS)
        ++cpu->used;
    else
        rx_increment(&cpu->overwritten);
}

static void on_entry(void *unused, unsigned int vector)
{
    struct rx_cpu *cpu;
    unsigned long flags;
    u64 now;
    if (vector != NET_RX_SOFTIRQ || !smp_load_acquire(&enabled))
        return;
    now = ktime_get_ns();
    cpu = this_cpu_ptr(rx_cpus);
    raw_spin_lock_irqsave(&cpu->lock, flags);
    rx_begin(&cpu->account, now);
    record_event(cpu, 1, now, 0);
    raw_spin_unlock_irqrestore(&cpu->lock, flags);
}

static void on_exit(void *unused, unsigned int vector)
{
    struct rx_cpu *cpu;
    unsigned long flags;
    rx_u64 dt = 0;
    u64 now;
    int result;
    if (vector != NET_RX_SOFTIRQ || !smp_load_acquire(&enabled))
        return;
    now = ktime_get_ns();
    cpu = this_cpu_ptr(rx_cpus);
    raw_spin_lock_irqsave(&cpu->lock, flags);
    result = rx_end(&cpu->account, now, &dt);
    record_event(cpu, result == 1 ? 2 : result == 0 ? 3 : 4, now, dt);
    raw_spin_unlock_irqrestore(&cpu->lock, flags);
}

static void find_tracepoints(struct tracepoint *tp, void *unused)
{
    if (!strcmp(tp->name, "softirq_entry"))
        tp_entry = tp;
    else if (!strcmp(tp->name, "softirq_exit"))
        tp_exit = tp;
}

static void snapshot_free(struct rx_snapshot *snapshot)
{
    if (!snapshot)
        return;
    kvfree(snapshot->events);
    kvfree(snapshot->cpus);
    kfree(snapshot);
}

static struct rx_snapshot *snapshot_take(bool with_events)
{
    struct rx_snapshot *snapshot;
    unsigned int cpu_id, index = 0, i, oldest;
    unsigned long flags;
    snapshot = kzalloc(sizeof(*snapshot), GFP_KERNEL);
    if (!snapshot)
        return NULL;
    snapshot->count = num_possible_cpus();
    snapshot->with_events = with_events;
    snapshot->cpus = kvcalloc(snapshot->count, sizeof(*snapshot->cpus), GFP_KERNEL);
    if (!snapshot->cpus)
        goto fail;
    if (with_events && record_events) {
        snapshot->events = kvcalloc((size_t)snapshot->count * RX_EVENTS,
                                    sizeof(*snapshot->events), GFP_KERNEL);
        if (!snapshot->events)
            goto fail;
    }
    for_each_possible_cpu(cpu_id) {
        struct rx_cpu *cpu = per_cpu_ptr(rx_cpus, cpu_id);
        struct rx_snapshot_cpu *copy = &snapshot->cpus[index];
        copy->cpu = cpu_id;
        raw_spin_lock_irqsave(&cpu->lock, flags);
        copy->time_ns = ktime_get_ns();
        copy->account = cpu->account;
        copy->overwritten = cpu->overwritten;
        copy->used = cpu->used;
        if (snapshot->events) {
            oldest = (cpu->head + RX_EVENTS - cpu->used) % RX_EVENTS;
            for (i = 0; i < cpu->used; ++i)
                snapshot->events[(size_t)index * RX_EVENTS + i] =
                    cpu->events[(oldest + i) % RX_EVENTS];
        }
        raw_spin_unlock_irqrestore(&cpu->lock, flags);
        ++index;
    }
    return snapshot;
fail:
    snapshot_free(snapshot);
    return NULL;
}

static int snapshot_show(struct seq_file *m, void *unused)
{
    struct rx_snapshot *snapshot = m->private;
    unsigned int i, j;
    if (snapshot->with_events)
        seq_puts(m, "# netrx_events_v1 cpu sequence time_ns kind duration_ns\n");
    else
        seq_puts(m, "# netrx_stats_v1 cpu snapshot_ns entries completed total_ns max_ns avg_ns orphan_exits repeated_entries rejected active overwritten\n");
    for (i = 0; i < snapshot->count; ++i) {
        const struct rx_snapshot_cpu *copy = &snapshot->cpus[i];
        const struct rx_account *a = &copy->account;
        if (snapshot->with_events) {
            seq_printf(m, "# cpu=%u overwritten=%llu retained=%u enabled=%u\n",
                       copy->cpu, copy->overwritten, copy->used, record_events);
            for (j = 0; snapshot->events && j < copy->used; ++j) {
                const struct rx_event *e = &snapshot->events[(size_t)i * RX_EVENTS + j];
                seq_printf(m, "%u %llu %llu %u %llu\n", copy->cpu,
                           e->sequence, e->time_ns, e->kind, e->duration_ns);
            }
        } else {
            seq_printf(m, "%u %llu %llu %llu %llu %llu %llu %llu %llu %llu %u %llu\n",
                       copy->cpu, copy->time_ns, a->entries, a->completed,
                       a->total_ns, a->max_ns,
                       a->completed ? div64_u64(a->total_ns, a->completed) : 0,
                       a->orphan_exits, a->repeated_entries, a->rejected,
                       a->active, copy->overwritten);
        }
    }
    return 0;
}

static int snapshot_open(struct file *file, bool events)
{
    struct rx_snapshot *snapshot = snapshot_take(events);
    int result;
    if (!snapshot)
        return -ENOMEM;
    result = single_open(file, snapshot_show, snapshot);
    if (result)
        snapshot_free(snapshot);
    return result;
}
static int stats_open(struct inode *inode, struct file *file)
{
    return snapshot_open(file, false);
}
static int events_open(struct inode *inode, struct file *file)
{
    return snapshot_open(file, true);
}
static int snapshot_release(struct inode *inode, struct file *file)
{
    struct seq_file *m = file->private_data;
    snapshot_free(m->private);
    return single_release(inode, file);
}
static const struct proc_ops stats_ops = {
    .proc_open = stats_open, .proc_read = seq_read,
    .proc_lseek = seq_lseek, .proc_release = snapshot_release,
};
static const struct proc_ops events_ops = {
    .proc_open = events_open, .proc_read = seq_read,
    .proc_lseek = seq_lseek, .proc_release = snapshot_release,
};
static void storage_free(void)
{
    unsigned int cpu_id;
    if (!rx_cpus)
        return;
    for_each_possible_cpu(cpu_id)
        kfree(per_cpu_ptr(rx_cpus, cpu_id)->events);
    free_percpu(rx_cpus);
}
static int __init netrx_init(void)
{
    unsigned int cpu_id;
    int result;
    if (IS_ENABLED(CONFIG_PREEMPT_RT))
        return -EOPNOTSUPP;
    if (record_events && (size_t)num_possible_cpus() >
        RX_MEMORY_LIMIT / (RX_EVENTS * sizeof(struct rx_event)))
        return -E2BIG;
    rx_cpus = alloc_percpu(struct rx_cpu);
    if (!rx_cpus)
        return -ENOMEM;
    for_each_possible_cpu(cpu_id) {
        struct rx_cpu *cpu = per_cpu_ptr(rx_cpus, cpu_id);
        raw_spin_lock_init(&cpu->lock);
        if (record_events) {
            cpu->events = kcalloc(RX_EVENTS, sizeof(*cpu->events), GFP_KERNEL);
            if (!cpu->events) {
                result = -ENOMEM;
                goto free_storage;
            }
        }
    }
    for_each_kernel_tracepoint(find_tracepoints, NULL);
    if (!tp_entry || !tp_exit) {
        result = -ENOENT;
        goto free_storage;
    }
    result = tracepoint_probe_register(tp_exit, on_exit, NULL);
    if (result)
        goto free_storage;
    result = tracepoint_probe_register(tp_entry, on_entry, NULL);
    if (result)
        goto unregister_exit;
    rx_dir = proc_mkdir("netrx_monitor", NULL);
    if (!rx_dir || !proc_create("stats", 0444, rx_dir, &stats_ops) ||
        !proc_create("events", 0400, rx_dir, &events_ops)) {
        result = -ENOMEM;
        proc_remove(rx_dir);
        goto unregister_entry;
    }
    smp_store_release(&enabled, true);
    pr_info("netrx_monitor: наблюдение включено\n");
    return 0;
unregister_entry:
    tracepoint_probe_unregister(tp_entry, on_entry, NULL);
unregister_exit:
    tracepoint_probe_unregister(tp_exit, on_exit, NULL);
    tracepoint_synchronize_unregister();
free_storage:
    storage_free();
    return result;
}
static void __exit netrx_exit(void)
{
    smp_store_release(&enabled, false);
    tracepoint_probe_unregister(tp_entry, on_entry, NULL);
    tracepoint_probe_unregister(tp_exit, on_exit, NULL);
    tracepoint_synchronize_unregister();
    proc_remove(rx_dir);
    storage_free();
    pr_info("netrx_monitor: наблюдение выключено\n");
}
module_init(netrx_init);
module_exit(netrx_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Наблюдение за выполнением NET_RX_SOFTIRQ");
MODULE_AUTHOR("Атаев К. А., ИУ7-72Б");

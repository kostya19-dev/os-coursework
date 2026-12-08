#ifndef RX_ACCOUNT_H
#define RX_ACCOUNT_H
#ifdef __KERNEL__
#include <linux/types.h>
typedef u64 rx_u64;
#else
#include <stdint.h>
typedef uint64_t rx_u64;
#endif
#define RX_U64_MAX ((rx_u64)~(rx_u64)0)

struct rx_account {
    rx_u64 entries, completed, total_ns, max_ns;
    rx_u64 orphan_exits, repeated_entries, rejected;
    rx_u64 start_ns;
    unsigned int active;
};

static inline void rx_increment(rx_u64 *value)
{
    if (*value != RX_U64_MAX)
        ++*value;
}

static inline void rx_begin(struct rx_account *a, rx_u64 now)
{
    rx_increment(&a->entries);
    if (a->active)
        rx_increment(&a->repeated_entries);
    a->active = 1;
    a->start_ns = now;
}

static inline int rx_end(struct rx_account *a, rx_u64 now, rx_u64 *duration)
{
    if (!a->active) {
        rx_increment(&a->orphan_exits);
        return 0;
    }
    a->active = 0;
    if (now < a->start_ns) {
        rx_increment(&a->rejected);
        return -1;
    }
    *duration = now - a->start_ns;
    if (a->completed == RX_U64_MAX ||
        *duration > RX_U64_MAX - a->total_ns) {
        rx_increment(&a->rejected);
        return -1;
    }
    ++a->completed;
    a->total_ns += *duration;
    if (*duration > a->max_ns)
        a->max_ns = *duration;
    return 1;
}
#endif

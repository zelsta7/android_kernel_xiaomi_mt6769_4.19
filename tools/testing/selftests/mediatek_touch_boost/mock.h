/* SPDX-License-Identifier: GPL-2.0 */
/* Deterministic host mocks, not implementations of kernel synchronization. */
#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <sys/types.h>

#define __init
#define __user
#define GFP_KERNEL 0
#define WQ_MEM_RECLAIM 1
#define CLOCK_MONOTONIC 1
#define HRTIMER_MODE_REL 1
#define HRTIMER_MODE_ABS 0
#define NSEC_PER_MSEC 1000000LL
#define EV_KEY 1
#define BTN_TOUCH 330
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define MODULE_LICENSE(x)
#define MODULE_DESCRIPTION(x)
#define late_initcall_sync(x)
#define PROC_FOPS_RW(name) static const struct file_operations perfmgr_##name##_proc_fops = { 0 }
#define PROC_ENTRY(name) { #name, &perfmgr_##name##_proc_fops }
#define pr_info(...) ((void)0)
#define WRITE_ONCE(x, v) ((x) = (v))
static unsigned int *duration_address;
static bool mutate_duration;
static int duration_reads;
static unsigned int read_duration(unsigned int v) {
    duration_reads++;
    return v;
}
#define READ_ONCE(x) __extension__ ({ __typeof__(x) _v = (x); \
    if ((void *)&(x) == (void *)duration_address) { _v = read_duration(_v); } \
    _v; })

#ifdef THREADED_TEST
#include <pthread.h>
typedef pthread_mutex_t spinlock_t;
struct mutex { pthread_mutex_t lock; };
#define DEFINE_MUTEX(n) struct mutex n = { PTHREAD_MUTEX_INITIALIZER }
#define DEFINE_SPINLOCK(n) spinlock_t n = PTHREAD_MUTEX_INITIALIZER
#define spin_lock_irqsave(p, f) do { (f) = 0; assert(!pthread_mutex_lock(p)); } while (0)
#define spin_unlock_irqrestore(p, f) do { (void)(f); assert(!pthread_mutex_unlock(p)); } while (0)
static void mutex_lock(struct mutex *m) { assert(!pthread_mutex_lock(&m->lock)); }
static void mutex_unlock(struct mutex *m) { assert(!pthread_mutex_unlock(&m->lock)); }
#else
typedef int spinlock_t;
struct mutex { int held; };
#define DEFINE_MUTEX(n) struct mutex n
#define DEFINE_SPINLOCK(n) spinlock_t n
#define spin_lock_irqsave(p, f) do { (f) = 0; assert(!*(p)); *(p) = 1; } while (0)
#define spin_unlock_irqrestore(p, f) do { (void)(f); assert(*(p)); *(p) = 0; } while (0)
static void mutex_lock(struct mutex *m) { assert(!m->held); m->held = 1; }
static void mutex_unlock(struct mutex *m) { assert(m->held); m->held = 0; }
#endif

typedef int64_t ktime_t;
static ktime_t now;
static ktime_t ktime_get(void) { return now; }
#ifdef CONFIG_MTK_FPSGO_V3
static long long fstb_render_us;
static ktime_t ktime_sub(ktime_t a, ktime_t b) { return a - b; }
static long long ktime_to_ms(ktime_t t) { return t / NSEC_PER_MSEC; }
static long long ktime_to_us(ktime_t t) { return t / 1000; }
/* Explicit service double: production activity predicate tested separately. */
static bool fpsgo_fstb_is_active_at(long long t, long long lookback)
{ return lookback > 0 && fstb_render_us > 0 && t >= fstb_render_us && t - fstb_render_us < lookback; }
#endif
static bool ktime_before(ktime_t a, ktime_t b) { return a < b; }
static ktime_t ktime_add_ms(ktime_t a, unsigned int ms) {
    /* Schedule a proc duration write after the deadline snapshot. */
    ktime_t deadline = a + (int64_t)ms * NSEC_PER_MSEC;
    if (mutate_duration) { *duration_address = 10; mutate_duration = false; }
    return deadline;
}
static ktime_t ms_to_ktime(unsigned int ms) { return (int64_t)ms * NSEC_PER_MSEC; }
static long long div_s64(long long a, long long b) { return a / b; }
enum hrtimer_restart { HRTIMER_NORESTART };
struct hrtimer { enum hrtimer_restart (*function)(struct hrtimer *); bool armed; ktime_t at; };
static void hrtimer_init(struct hrtimer *t, int clock, int mode) { memset(t, 0, sizeof(*t)); }
static void hrtimer_start(struct hrtimer *t, ktime_t at, int mode) { t->at = at + (mode == HRTIMER_MODE_REL ? now : 0); t->armed = true; }
static bool timer_callback_running;
static int hrtimer_try_to_cancel(struct hrtimer *t) { if (timer_callback_running) return -1; t->armed = false; return 1; }
static int hrtimer_cancel(struct hrtimer *t) { return hrtimer_try_to_cancel(t); }

struct work_struct { void (*fn)(struct work_struct *); bool pending; };
struct workqueue_struct { int unused; };
static struct workqueue_struct mock_wq;
static struct work_struct *queue[1000];
static int qhead, qtail, workqueue_live;
static bool fail_wq;
static struct workqueue_struct *alloc_ordered_workqueue(const char *n, int flags) { if (fail_wq) return NULL; workqueue_live++; return &mock_wq; }
#define INIT_WORK(w, f) do { (w)->fn = (f); (w)->pending = false; } while (0)
static bool queue_work(struct workqueue_struct *wq, struct work_struct *w) {
    assert(wq && workqueue_live);
    if (w->pending) return false;
    assert(qtail < 1000); w->pending = true; queue[qtail++] = w; return true;
}
static void drain(void) {
    while (qhead < qtail) { struct work_struct *w = queue[qhead++]; if (w->pending) { w->pending = false; w->fn(w); } }
    qhead = qtail = 0;
}
static void cancel_work_sync(struct work_struct *w) { w->pending = false; }
static void destroy_workqueue(struct workqueue_struct *wq) { drain(); workqueue_live--; }

static int allocation_calls, allocation_fail_at, allocations_live;
static void *kcalloc(size_t n, size_t size, int flags) {
    allocation_calls++;
    if (allocation_fail_at == allocation_calls) return NULL;
    void *p = calloc(n, size); assert(p); allocations_live++; return p;
}
static void *kzalloc(size_t size, int flags) { return kcalloc(1, size, flags); }
static void kfree(void *p) { if (p) { allocations_live--; free(p); } }
static void free_page(unsigned long p) { free((void *)p); }
static bool fail_copy;
static int copy_from_user(void *to, const void *from, size_t n) { if (fail_copy) return 1; memcpy(to, from, n); return 0; }
static char *strim(char *p) {
    char *end; while (*p && strchr(" \t\r\n", *p)) p++;
    end = p + strlen(p); while (end > p && strchr(" \t\r\n", end[-1])) *--end = 0; return p;
}
static int kstrtoll(const char *p, int base, long long *v) {
    char *e; errno = 0; long long val = strtoll(p, &e, base);
    if (errno || e == p || (*e && strcmp(e, "\n"))) return -EINVAL;
    *v = val; return 0;
}
static int kstrtoint(const char *p, int base, int *v) { long long n; if (kstrtoll(p, base, &n) || n < INT_MIN || n > INT_MAX) return -EINVAL; *v = n; return 0; }
static char *perfmgr_copy_from_user_for_proc(const char *p, size_t cnt) {
    if (cnt >= 4096) return NULL;
    char *buf = malloc(cnt + 1); assert(buf);
    if (copy_from_user(buf, p, cnt)) { free(buf); return NULL; }
    buf[cnt] = 0;
    return buf;
}
static void sort(void *p, size_t n, size_t size, int (*cmp)(const void *, const void *), void *swap) { qsort(p, n, size, cmp); }

typedef struct { unsigned int bits; } cpumask_t;
static void cpumask_clear(cpumask_t *m) { m->bits = 0; }
static bool cpumask_test_cpu(int cpu, const cpumask_t *m) { return !!(m->bits & (1U << cpu)); }
static void cpumask_or(cpumask_t *r, const cpumask_t *a, const cpumask_t *b) { r->bits = a->bits | b->bits; }
static int cpumask_last(const cpumask_t *m) { return 31 - __builtin_clz(m->bits); }
static int cpu_count = 4;
#define for_each_possible_cpu(cpu) for ((cpu) = 0; (cpu) < cpu_count; (cpu)++)
#define FREQ_QOS_MIN 1
#define CPUFREQ_TABLE_END UINT_MAX
#define CPUFREQ_ENTRY_INVALID (UINT_MAX - 1)
struct cpufreq_frequency_table { unsigned int frequency; };
struct freq_constraints { int id; };
struct cpufreq_policy { struct cpufreq_frequency_table *freq_table; cpumask_t *related_cpus; struct freq_constraints constraints; };
static struct cpufreq_policy *cpu_policies[32];
static int policy_refs;
static struct cpufreq_policy *cpufreq_cpu_get(int cpu) { if (cpu_policies[cpu]) policy_refs++; return cpu_policies[cpu]; }
static void cpufreq_cpu_put(struct cpufreq_policy *p) { assert(policy_refs > 0); policy_refs--; }
#define cpufreq_for_each_valid_entry(pos, table) \
    for ((pos) = (table); (pos)->frequency != CPUFREQ_TABLE_END; (pos)++) \
        if ((pos)->frequency != CPUFREQ_ENTRY_INVALID)
struct freq_qos_request { bool added; int value, policy_id; };
static int qos_calls, qos_fail_at, qos_live, qos_success;
static int freq_qos_add_request(struct freq_constraints *c, struct freq_qos_request *r, int type, int value) {
    qos_calls++; if (qos_fail_at == qos_calls) return -ENOMEM;
    assert(!r->added); r->added = true; r->value = value; r->policy_id = c->id; qos_live++; return qos_success;
}
static void (*qos_update_hook)(void);
static int freq_qos_update_request(struct freq_qos_request *r, int value) {
    assert(r && r->added); r->value = value;
    if (qos_update_hook) { void (*hook)(void) = qos_update_hook; qos_update_hook = NULL; hook(); }
    return 1;
}
static int freq_qos_remove_request(struct freq_qos_request *r) { assert(r->added); r->added = false; qos_live--; return 1; }

#define BITS_PER_ULONG (sizeof(unsigned long) * CHAR_BIT)
#define INPUT_BITMAP_LONGS ((BTN_TOUCH + BITS_PER_ULONG) / BITS_PER_ULONG)
struct input_dev { unsigned long evbit[INPUT_BITMAP_LONGS], keybit[INPUT_BITMAP_LONGS]; };
struct input_handler;
struct input_handle { struct input_dev *dev; struct input_handler *handler; const char *name; };
struct input_device_id { int driver_info; };
struct input_handler {
    void (*event)(struct input_handle *, unsigned int, unsigned int, int);
    bool (*match)(struct input_handler *, struct input_dev *);
    int (*connect)(struct input_handler *, struct input_dev *, const struct input_device_id *);
    void (*disconnect)(struct input_handle *);
    const char *name; const struct input_device_id *id_table;
};
static bool test_bit(int bit, const unsigned long *p) { return !!(p[bit / BITS_PER_ULONG] & (1UL << (bit % BITS_PER_ULONG))); }
static bool fail_register_handle, fail_open;
static int registered_handles, open_handles;
static struct input_handle *last_handle;
static int input_register_handle(struct input_handle *h) { if (fail_register_handle) return -EINVAL; registered_handles++; last_handle = h; return 0; }
static void input_unregister_handle(struct input_handle *h) { registered_handles--; }
static int input_open_device(struct input_handle *h) { if (fail_open) return -EIO; open_handles++; return 0; }
static void input_close_device(struct input_handle *h) { open_handles--; }
static bool fail_input;
static int input_register_handler(struct input_handler *h) { return fail_input ? -ENOMEM : 0; }

struct file { int unused; };
struct file_operations { int unused; };
struct seq_file { char text[8192]; size_t len; };
static void seq_printf(struct seq_file *m, const char *fmt, ...) { va_list args; va_start(args, fmt); m->len += vsnprintf(m->text + m->len, sizeof(m->text) - m->len, fmt, args); va_end(args); }
static void seq_puts(struct seq_file *m, const char *s) { seq_printf(m, "%s", s); }
struct proc_dir_entry { int unused; };
static struct proc_dir_entry proc_dummy;
static struct proc_dir_entry *perfmgr_tchbst_user_root = &proc_dummy;
static int proc_calls, proc_fail_at, proc_live;
static bool proc_is_usrtch[32];
static struct proc_dir_entry *proc_mkdir(const char *n, struct proc_dir_entry *parent) { proc_calls++; if (proc_fail_at == proc_calls) return NULL; proc_is_usrtch[proc_live++] = false; return &proc_dummy; }
static struct proc_dir_entry *proc_create(const char *n, int mode, struct proc_dir_entry *parent, const struct file_operations *ops) { proc_calls++; if (proc_fail_at == proc_calls) return NULL; proc_is_usrtch[proc_live++] = !strcmp(n, "usrtch"); return &proc_dummy; }
static void remove_proc_entry(const char *n, struct proc_dir_entry *parent) { assert(proc_live > 0 && proc_is_usrtch[proc_live - 1]); proc_live--; }
static void remove_proc_subtree(const char *n, struct proc_dir_entry *parent) { for (int i = 0; i < proc_live; i++) assert(!proc_is_usrtch[i]); proc_live = 0; }

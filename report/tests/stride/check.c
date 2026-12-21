/* Host-side tests include the production Stride implementation and skew heap.
 * Hardware traps/context switching are outside this algorithm-level fixture. */
#include <default_sched_stride.c>
#include <string.h>

void __noreturn
__panic(const char *file, int line, const char *fmt, ...)
{
    (void)file; (void)line; (void)fmt;
    __builtin_trap();
}

struct proc_struct *idleproc;
struct proc_struct *current;

/* The original grading file also declares RR references in its separate
 * test function. They are non-null interface stubs; only its real Stride
 * test is called below. */
struct sched_class default_sched_class = {
    .name = "RR_scheduler",
    .init = stride_init,
    .enqueue = stride_enqueue,
    .dequeue = stride_dequeue,
    .pick_next = stride_pick_next,
    .proc_tick = stride_proc_tick,
};

int cprintf(const char *fmt, ...) { (void)fmt; return 0; }
void test_lab6_stride_scheduler(void);

static void init_proc(struct proc_struct *proc, int pid, uint32_t stride,
                      uint32_t priority, int runs)
{
    memset(proc, 0, sizeof(*proc));
    proc->pid = pid;
    proc->lab6_stride = stride;
    proc->lab6_priority = priority;
    proc->runs = runs;
    skew_heap_init(&proc->lab6_run_pool);
}

static void test_empty_and_accounting(void)
{
    struct run_queue rq;
    struct proc_struct a, b;
    memset(&rq, 0, sizeof(rq));
    stride_init(&rq);
    assert(rq.proc_num == 0 && rq.lab6_run_pool == NULL);
    assert(stride_pick_next(&rq) == NULL);

    init_proc(&a, 10, 0, 0, 0);
    init_proc(&b, 11, 100, 2, 0);
    stride_enqueue(&rq, &a);
    assert(a.lab6_priority == 1 && a.time_slice == MAX_TIME_SLICE);
    stride_enqueue(&rq, &a);
    assert(rq.proc_num == 1);
    stride_enqueue(&rq, &b);
    assert(rq.proc_num == 2 && b.lab6_stride == 100);
    assert(stride_pick_next(&rq) == &a);
    assert(a.lab6_stride == BIG_STRIDE);
    assert(rq.proc_num == 2 && a.rq == &rq);
    stride_dequeue(&rq, &a);
    assert(a.rq == NULL && rq.proc_num == 1);
    assert(a.lab6_run_pool.parent == NULL && a.lab6_run_pool.left == NULL &&
           a.lab6_run_pool.right == NULL);
    stride_dequeue(&rq, &b);
    assert(rq.proc_num == 0 && rq.lab6_run_pool == NULL);
}

static void test_wrap_order(void)
{
    struct run_queue rq;
    struct proc_struct before_wrap, after_wrap;
    memset(&rq, 0, sizeof(rq));
    stride_init(&rq);
    init_proc(&before_wrap, 20, 0xFFFFFFF0U, 1, 1);
    init_proc(&after_wrap, 21, 0x00000010U, 1, 1);
    assert(proc_stride_comp_f(&before_wrap.lab6_run_pool,
                              &after_wrap.lab6_run_pool) == -1);
    assert(proc_stride_comp_f(&after_wrap.lab6_run_pool,
                              &before_wrap.lab6_run_pool) == 1);
    stride_enqueue(&rq, &after_wrap);
    stride_enqueue(&rq, &before_wrap);
    assert(proc_stride_comp_f(&before_wrap.lab6_run_pool,
                              &before_wrap.lab6_run_pool) == 0);
    assert(stride_pick_next(&rq) == &before_wrap);
    stride_dequeue(&rq, &before_wrap);
    assert(stride_pick_next(&rq) == &after_wrap);
    stride_dequeue(&rq, &after_wrap);
    assert(rq.lab6_run_pool == NULL && rq.proc_num == 0);
}

static void test_remove_non_root(void)
{
    struct run_queue rq;
    struct proc_struct first, middle, last;
    memset(&rq, 0, sizeof(rq));
    stride_init(&rq);
    init_proc(&first, 25, 10, 1, 1);
    init_proc(&middle, 26, 20, 1, 1);
    init_proc(&last, 27, 30, 1, 1);
    stride_enqueue(&rq, &last);
    stride_enqueue(&rq, &middle);
    stride_enqueue(&rq, &first);
    stride_dequeue(&rq, &middle);
    assert(rq.proc_num == 2 && middle.rq == NULL);
    assert(stride_pick_next(&rq) == &first);
    stride_dequeue(&rq, &first);
    assert(stride_pick_next(&rq) == &last);
    stride_dequeue(&rq, &last);
    assert(rq.proc_num == 0 && rq.lab6_run_pool == NULL);
}

static void test_weighted_shares(void)
{
    struct run_queue rq;
    struct proc_struct p1, p3;
    memset(&rq, 0, sizeof(rq));
    stride_init(&rq);
    init_proc(&p1, 31, 0, 1, 0);
    init_proc(&p3, 32, 0, 3, 0);
    stride_enqueue(&rq, &p1);
    stride_enqueue(&rq, &p3);

    unsigned int dispatched1 = 0, dispatched3 = 0;
    const unsigned int dispatches = 80000;
    for (unsigned int i = 0; i < dispatches; i++) {
        struct proc_struct *proc = stride_pick_next(&rq);
        assert(proc != NULL && proc->rq == &rq);
        stride_dequeue(&rq, proc);
        proc->runs++;
        if (proc == &p1) dispatched1++;
        else { assert(proc == &p3); dispatched3++; }
        stride_enqueue(&rq, proc);
    }
    /* Equal one-tick quanta should approach the 1:3 priority ratio. */
    assert(dispatched1 > 19000 && dispatched1 < 21000);
    assert(dispatched3 > 59000 && dispatched3 < 61000);
    stride_dequeue(&rq, &p1);
    stride_dequeue(&rq, &p3);
    assert(rq.proc_num == 0 && rq.lab6_run_pool == NULL);
}

static void test_time_slice_and_large_priority(void)
{
    struct run_queue rq;
    struct proc_struct proc;
    memset(&rq, 0, sizeof(rq));
    stride_init(&rq);
    init_proc(&proc, 40, 0, BIG_STRIDE + 1, 0);
    stride_enqueue(&rq, &proc);
    assert(proc.time_slice == MAX_TIME_SLICE);
    assert(stride_pass(&proc) == 1);
    proc.time_slice = 1;
    stride_proc_tick(&rq, &proc);
    assert(proc.time_slice == 0 && proc.need_resched);
    stride_dequeue(&rq, &proc);
}

int main(void)
{
    test_empty_and_accounting();
    test_wrap_order();
    test_remove_non_root();
    test_weighted_shares();
    test_time_slice_and_large_priority();
    test_lab6_stride_scheduler();
    return 0;
}

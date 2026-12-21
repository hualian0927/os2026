#include <defs.h>
#include <list.h>
#include <proc.h>
#include <assert.h>
#include <default_sched.h>
#include <stdio.h>

//lab6 function3 2412181
/* For uint32_t stride values, serial-number comparison is unambiguous when
 * the live stride window is strictly less than half the counter range.  The
 * largest pass is therefore kept below 2^31. */
#define BIG_STRIDE 0x7FFFFFFFU
#define STRIDE_HALF_RANGE 0x80000000U

/* Return -1 when a should precede b, +1 when b should precede a, and 0 only
 * for the same node. The configured pass bound keeps any two live strides
 * within one half-range, including across uint32_t wraparound. */
static int
proc_stride_comp_f(void *a, void *b)
{
    struct proc_struct *proc_a = le2proc((skew_heap_entry_t *)a, lab6_run_pool);
    struct proc_struct *proc_b = le2proc((skew_heap_entry_t *)b, lab6_run_pool);
    uint32_t distance = proc_a->lab6_stride - proc_b->lab6_stride;

    if (proc_a == proc_b) {
        return 0;
    }
    if (distance != 0 && distance != STRIDE_HALF_RANGE) {
        return (distance < STRIDE_HALF_RANGE) ? 1 : -1;
    }
    if (distance == STRIDE_HALF_RANGE) {
        /* The half-range case is excluded by the pass invariant. Keep a
         * deterministic ordering if corrupted state ever reaches here. */
        if (proc_a->pid != proc_b->pid) {
            return (proc_a->pid < proc_b->pid) ? -1 : 1;
        }
        uintptr_t addr_a = (uintptr_t)proc_a;
        uintptr_t addr_b = (uintptr_t)proc_b;
        return (addr_a < addr_b) ? -1 : ((addr_a > addr_b) ? 1 : 0);
    }
    if (proc_a->pid != proc_b->pid) {
        return (proc_a->pid < proc_b->pid) ? -1 : 1;
    }
    uintptr_t addr_a = (uintptr_t)proc_a;
    uintptr_t addr_b = (uintptr_t)proc_b;
    return (addr_a < addr_b) ? -1 : ((addr_a > addr_b) ? 1 : 0);
}

static void
stride_init(struct run_queue *rq)
{
    list_init(&rq->run_list);
    rq->proc_num = 0;
    rq->max_time_slice = MAX_TIME_SLICE;
    rq->lab6_run_pool = NULL;
}

static uint32_t
stride_pass(const struct proc_struct *proc)
{
    uint32_t priority = proc->lab6_priority;
    if (priority == 0) {
        priority = 1;
    }
    uint32_t pass = BIG_STRIDE / priority;
    /* Keep every dispatch making progress, even for priorities larger than
     * BIG_STRIDE where integer division would otherwise produce zero. */
    return (pass == 0) ? 1 : pass;
}

static void
stride_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    if (proc == idleproc) {
        return;
    }
    if (proc->rq == rq) {
        /* Scheduling must not insert an already queued process twice. */
        return;
    }
    assert(proc->rq == NULL);
    assert(rq->proc_num < (unsigned int)-1);
    assert(rq->max_time_slice > 0);

    if (proc->lab6_priority == 0) {
        proc->lab6_priority = 1;
    }
    /* New processes start at the current virtual-time floor instead of
     * receiving an unlimited head start at stride zero. Existing processes
     * retain their accumulated stride when they re-enter the queue. */
    if (proc->runs == 0 && proc->lab6_stride == 0 &&
        rq->lab6_run_pool != NULL) {
        struct proc_struct *floor = le2proc(rq->lab6_run_pool, lab6_run_pool);
        proc->lab6_stride = floor->lab6_stride;
    }
    if (proc->time_slice <= 0 || proc->time_slice > rq->max_time_slice) {
        proc->time_slice = rq->max_time_slice;
    }

    rq->lab6_run_pool = skew_heap_insert(rq->lab6_run_pool,
                                          &proc->lab6_run_pool,
                                          proc_stride_comp_f);
    proc->rq = rq;
    rq->proc_num++;
}

static void
stride_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc != idleproc);
    assert(proc->rq == rq && rq->proc_num > 0);
    assert(rq->lab6_run_pool != NULL);

    rq->lab6_run_pool = skew_heap_remove(rq->lab6_run_pool,
                                          &proc->lab6_run_pool,
                                          proc_stride_comp_f);
    skew_heap_init(&proc->lab6_run_pool);
    proc->rq = NULL;
    rq->proc_num--;
    assert((rq->proc_num == 0) == (rq->lab6_run_pool == NULL));
}

static struct proc_struct *
stride_pick_next(struct run_queue *rq)
{
    if (rq->lab6_run_pool == NULL) {
        assert(rq->proc_num == 0);
        return NULL;
    }
    assert(rq->proc_num > 0);
    struct proc_struct *proc = le2proc(rq->lab6_run_pool, lab6_run_pool);
    /* The common scheduler immediately dequeues this root candidate. Its
     * updated key is not compared with other heap nodes before removal. */
    proc->lab6_stride += stride_pass(proc);
    return proc;
}

static void
stride_proc_tick(struct run_queue *rq, struct proc_struct *proc)
{
    if (proc->time_slice > 0) {
        proc->time_slice--;
    }
    if (proc->time_slice <= 0) {
        proc->time_slice = 0;
        proc->need_resched = 1;
    }
}

struct sched_class stride_sched_class = {
    .name = "stride_scheduler",
    .init = stride_init,
    .enqueue = stride_enqueue,
    .dequeue = stride_dequeue,
    .pick_next = stride_pick_next,
    .proc_tick = stride_proc_tick,
};

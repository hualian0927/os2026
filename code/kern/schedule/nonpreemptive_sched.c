#include <assert.h>
#include <default_sched.h>
#include <proc.h>

/* Lab6 Challenge 1, 2412351. Both policies run until a voluntary scheduling
 * point. The common framework handles idle and removes the selected node. */
static void
nonpreemptive_init(struct run_queue *rq)
{
    list_init(&rq->run_list);
    rq->proc_num = 0;
    rq->max_time_slice = MAX_TIME_SLICE;
    rq->lab6_run_pool = NULL;
}

static uint32_t
burst_hint(const struct run_queue *rq, const struct proc_struct *proc)
{
    return proc->sjf_burst_hint == 0 ? (uint32_t)rq->max_time_slice : proc->sjf_burst_hint;
}

static void
nonpreemptive_enqueue(struct run_queue *rq, struct proc_struct *proc, bool shortest_first)
{
    if (proc == idleproc || proc->rq == rq) {
        return;
    }
    assert(proc->rq == NULL && list_empty(&proc->run_link));

    list_entry_t *head = &rq->run_list;
    list_entry_t *position = head;
    if (shortest_first) {
        uint32_t hint = burst_hint(rq, proc);
        for (position = list_next(head); position != head; position = list_next(position)) {
            if (burst_hint(rq, le2proc(position, run_link)) > hint) {
                break;
            }
        }
    }
    /* Walk past equal keys so equal-length jobs stay in arrival order. */
    list_add_before(position, &proc->run_link);
    proc->rq = rq;
    rq->proc_num++;
}

static void
fcfs_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    nonpreemptive_enqueue(rq, proc, 0);
}

static void
sjf_enqueue(struct run_queue *rq, struct proc_struct *proc)
{
    nonpreemptive_enqueue(rq, proc, 1);
}

static void
nonpreemptive_dequeue(struct run_queue *rq, struct proc_struct *proc)
{
    assert(proc->rq == rq && !list_empty(&proc->run_link) && rq->proc_num > 0);
    list_del_init(&proc->run_link);
    proc->rq = NULL;
    rq->proc_num--;
}

static struct proc_struct *
nonpreemptive_pick_next(struct run_queue *rq)
{
    if (list_empty(&rq->run_list)) {
        return NULL;
    }
    return le2proc(list_next(&rq->run_list), run_link);
}

static void
nonpreemptive_tick(struct run_queue *rq, struct proc_struct *proc)
{
    (void)rq;
    (void)proc;
}

struct sched_class fcfs_sched_class = {
    .name = "fcfs_scheduler",
    .init = nonpreemptive_init,
    .enqueue = fcfs_enqueue,
    .dequeue = nonpreemptive_dequeue,
    .pick_next = nonpreemptive_pick_next,
    .proc_tick = nonpreemptive_tick,
};

struct sched_class sjf_sched_class = {
    .name = "sjf_scheduler",
    .init = nonpreemptive_init,
    .enqueue = sjf_enqueue,
    .dequeue = nonpreemptive_dequeue,
    .pick_next = nonpreemptive_pick_next,
    .proc_tick = nonpreemptive_tick,
};

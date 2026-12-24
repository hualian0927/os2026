#include <assert.h>
#include <clock.h>
#include <default_sched.h>
#include <error.h>
#include <proc.h>
#include <riscv.h>
#include <stdio.h>
#include <ch1_bench.h>
#include <ch1_workloads.h>

enum worker_state { PARKED, RELEASED, BLOCKED, FINISHED };

struct worker {
    struct proc_struct *proc;
    int pid;
    enum worker_state state;
    size_t wake_tick;
};

struct event {
    size_t tick;
    unsigned long time;
    int pid;
    int other;
    char type;
};

static const struct ch1_work *workloads;
static struct worker workers[CH1_JOB_COUNT];
static struct event events[512];
static size_t event_count, epoch;
static unsigned int case_id, created;
static int controller_pid;
static bool armed, measuring;

static void
emit(char type, int pid, int other)
{
    assert(event_count < sizeof(events) / sizeof(events[0]));
    events[event_count++] = (struct event){ticks, rdtime(), pid, other, type};
}

static struct worker *
find_worker(int pid)
{
    for (unsigned int i = 0; i < created; ++i) {
        if (workers[i].pid == pid) {
            return &workers[i];
        }
    }
    return NULL;
}

static void
check_policy(struct sched_class *policy, bool shortest_first)
{
    struct run_queue rq;
    struct proc_struct jobs[4] = {{0}};
    unsigned int hints[] = {9, 2, 2, 0};
    unsigned int fcfs_order[] = {0, 1, 2, 3};
    unsigned int sjf_order[] = {1, 2, 3, 0};
    unsigned int *order = shortest_first ? sjf_order : fcfs_order;

    policy->init(&rq);
    assert(policy->pick_next(&rq) == NULL && rq.proc_num == 0);
    policy->enqueue(&rq, idleproc);
    assert(policy->pick_next(&rq) == NULL && rq.proc_num == 0 && idleproc->rq == NULL);
    for (unsigned int i = 0; i < 4; ++i) {
        jobs[i].sjf_burst_hint = hints[i];
        list_init(&jobs[i].run_link);
        policy->enqueue(&rq, &jobs[i]);
        assert(jobs[i].rq == &rq && rq.proc_num == i + 1);
    }
    policy->enqueue(&rq, &jobs[1]);
    assert(rq.proc_num == 4);
    for (unsigned int i = 0; i < 4; ++i) {
        struct proc_struct *next = policy->pick_next(&rq);
        assert(next == &jobs[order[i]]);
        policy->dequeue(&rq, next);
        assert(next->rq == NULL && list_empty(&next->run_link) && rq.proc_num == 3 - i);
        for (unsigned int tick = 0; tick < MAX_TIME_SLICE + 1; ++tick) {
            policy->proc_tick(&rq, next);
        }
        assert(!next->need_resched);
    }
    assert(policy->pick_next(&rq) == NULL && rq.proc_num == 0);
}

bool
ch1_hold_child(struct proc_struct *proc)
{
    if (controller_pid == 0 || current->pid != controller_pid) {
        return 0;
    }
    assert(created < CH1_JOB_COUNT && !armed);
    workers[created++] = (struct worker){.proc = proc, .pid = proc->pid};
    proc->state = PROC_SLEEPING;
    return 1;
}

void
ch1_tick(void)
{
    if (!armed || ticks < epoch) {
        return;
    }
    measuring = 1;
    for (unsigned int i = 0; i < created; ++i) {
        struct worker *worker = &workers[i];
        if (worker->state == PARKED && ticks - epoch == workloads[i].arrival) {
            worker->state = RELEASED;
            worker->proc->sjf_burst_hint = workloads[i].first;
            emit('A', worker->pid, 0);
            wakeup_proc(worker->proc);
        } else if (worker->state == BLOCKED && ticks == worker->wake_tick) {
            worker->state = RELEASED;
            worker->proc->sjf_burst_hint = workloads[i].second;
            emit('W', worker->pid, 0);
            wakeup_proc(worker->proc);
        }
    }
}

void
ch1_queue(char type, const struct proc_struct *proc)
{
    if (measuring && find_worker(proc->pid) != NULL) {
        assert((proc->rq != NULL) == (type == 'E'));
        emit(type, proc->pid, 0);
    }
}

void
ch1_switch(const struct proc_struct *from, const struct proc_struct *to)
{
    if (measuring) {
        assert(from != to);
        emit('S', from->pid, to->pid);
    }
}

void
ch1_finish(const struct proc_struct *proc)
{
    struct worker *worker = find_worker(proc->pid);
    if (worker != NULL) {
        assert(worker->state == RELEASED && proc->rq == NULL);
        emit('F', proc->pid, 0);
        worker->state = FINISHED;
        worker->proc = NULL;
    }
}

int
ch1_control(uint64_t args[])
{
    switch (args[0]) {
    case CH1_CONFIGURE:
        if (controller_pid != 0 || args[1] >= CH1_CASE_COUNT) {
            return -E_INVAL;
        }
        check_policy(&fcfs_sched_class, 0);
        check_policy(&sjf_sched_class, 1);
        case_id = args[1];
        workloads = ch1_cases[case_id];
        controller_pid = current->pid;
        return 0;
    case CH1_START:
        if (current->pid != controller_pid || created != CH1_JOB_COUNT || armed) {
            return -E_INVAL;
        }
        epoch = ticks + 3;
        armed = 1;
        return 0;
    case CH1_YIELD: {
        struct worker *worker = find_worker(current->pid);
        if (worker == NULL || worker->state != RELEASED) {
            return -E_INVAL;
        }
        const struct ch1_work *work = &workloads[worker - workers];
        if (work->yield_after == 0 || args[1] != work->first - work->yield_after) {
            return -E_INVAL;
        }
        current->sjf_burst_hint = args[1];
        emit('Y', worker->pid, 0);
        return do_yield();
    }
    case CH1_SLEEP: {
        struct worker *worker = find_worker(current->pid);
        if (worker == NULL || worker->state != RELEASED) {
            return -E_INVAL;
        }
        unsigned int delay = workloads[worker - workers].sleep;
        assert(delay > 0 && (read_csr(sstatus) & SSTATUS_SIE) == 0);
        worker->state = BLOCKED;
        worker->wake_tick = ticks + delay;
        current->state = PROC_SLEEPING;
        emit('B', worker->pid, (int)worker->wake_tick);
        schedule();
        assert(current->pid == worker->pid && worker->state == RELEASED);
        return 0;
    }
    default:
        return -E_INVAL;
    }
}

void
ch1_report(size_t before, size_t after, int processes)
{
    if (!armed) {
        return;
    }
    armed = measuring = 0;
    cprintf("CH1 CONFIG %u %d %lu\n", case_id, controller_pid, (unsigned long)epoch);
    for (unsigned int i = 0; i < created; ++i) {
        assert(workers[i].state == FINISHED);
        const struct ch1_work *work = &workloads[i];
        cprintf("CH1 JOB %u %d %u %u %u %u %u\n", i, workers[i].pid, work->arrival,
                work->first, work->sleep, work->second, work->yield_after);
    }
    for (size_t i = 0; i < event_count; ++i) {
        const struct event *event = &events[i];
        cprintf("CH1 EVENT %c %lu %lu %d %d\n", event->type, (unsigned long)event->tick,
                event->time, event->pid, event->other);
    }
    assert(before == after && processes == 2);
    cprintf("CH1 RESOURCES %lu %lu %d\n", (unsigned long)before, (unsigned long)after, processes);
}

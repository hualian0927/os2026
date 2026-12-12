#include <assert.h>
#include <clock.h>
#include <default_sched.h>
#include <intr.h>
#include <pmm.h>
#include <proc.h>
#include <riscv.h>
#include <sched.h>
#include <stdio.h>
#include <rr_a_probe.h>

extern void __alltraps(void);
void test_lab6_rr_scheduler(void);

static struct run_queue *active_rq;
static unsigned forwarded;
static unsigned observed_pcbs;
static unsigned user_expirations;

static bool
sie_enabled(void)
{
    return (read_csr(sstatus) & SSTATUS_SIE) != 0;
}

static void
check_unqueued(struct proc_struct *proc)
{
    assert(proc->rq == NULL);
    assert(list_next(&proc->run_link) == &proc->run_link);
    assert(list_prev(&proc->run_link) == &proc->run_link);
}

static void
check_queue(struct run_queue *queue)
{
    list_entry_t *head = &queue->run_list;
    list_entry_t *prev = head;
    unsigned count = 0;
    for (list_entry_t *entry = list_next(head); entry != head; entry = list_next(entry)) {
        assert(++count <= MAX_PROCESS);
        assert(list_prev(entry) == prev);
        struct proc_struct *proc = le2proc(entry, run_link);
        assert(proc->rq == queue && proc != idleproc);
        assert(proc->state == PROC_RUNNABLE);
        assert(proc->time_slice > 0 && proc->time_slice <= queue->max_time_slice);
        prev = entry;
    }
    assert(list_prev(head) == prev);
    assert(queue->proc_num == count);
    assert(queue->lab6_run_pool == NULL);
}

struct proc_struct *
rr_a_head(struct run_queue *queue)
{
    assert(!sie_enabled());
    check_queue(queue);
    if (list_empty(&queue->run_list)) {
        return NULL;
    }
    return le2proc(list_next(&queue->run_list), run_link);
}

void
rr_a_selected(struct run_queue *queue, struct proc_struct *head, struct proc_struct *next)
{
    assert(!sie_enabled());
    assert(next == (head == NULL ? idleproc : head));
    check_unqueued(next);
    check_queue(queue);
    cprintf("RR-SELECT tick=%lu from=%d to=%d queued=%u\n",
            (unsigned long)ticks, current->pid, next->pid, queue->proc_num);
}

void
rr_a_pcb(struct proc_struct *proc)
{
    if (proc == NULL) {
        return;
    }
    check_unqueued(proc);
    assert(proc->state == PROC_UNINIT && proc->pid == -1);
    assert(proc->need_resched == 0 && proc->runs == 0 && proc->time_slice == 0);
    assert(list_empty(&proc->list_link) && list_empty(&proc->hash_link));
    assert(proc->lab6_stride == 0 && proc->lab6_priority == 1);
    assert(proc->lab6_run_pool.left == NULL && proc->lab6_run_pool.right == NULL);
    assert(proc->lab6_run_pool.parent == NULL);
    cprintf("RR-PCB fresh=%u rq=NULL nodes=detached slice=0 stride=0 priority=1\n",
            ++observed_pcbs);
}

static void
check_rr_operations(void)
{
    struct sched_class *policy = &default_sched_class;
    struct run_queue queue;
    struct proc_struct a = {.state = PROC_RUNNABLE};
    struct proc_struct b = {.state = PROC_RUNNABLE};
    struct proc_struct c = {.state = PROC_RUNNABLE};
    struct proc_struct *members[] = {&a, &b, &c};

    policy->init(&queue);
    check_queue(&queue);
    assert(queue.max_time_slice == MAX_TIME_SLICE && queue.proc_num == 0);
    assert(policy->pick_next(&queue) == NULL);
    for (int i = 0; i < 3; ++i) {
        list_init(&members[i]->run_link);
    }

    a.time_slice = 0;
    b.time_slice = 2;
    c.time_slice = -3;
    for (int i = 0; i < 3; ++i) {
        policy->enqueue(&queue, members[i]);
        check_queue(&queue);
    }
    assert(a.time_slice == MAX_TIME_SLICE && b.time_slice == 2);
    assert(c.time_slice == MAX_TIME_SLICE);
    policy->enqueue(&queue, &a);
    check_queue(&queue);
    assert(queue.proc_num == 3 && policy->pick_next(&queue) == &a);
    assert(policy->pick_next(&queue) == &a && list_next(&a.run_link) == &b.run_link);
    assert(list_next(&b.run_link) == &c.run_link && list_next(&c.run_link) == &queue.run_list);

    policy->dequeue(&queue, &b);
    check_unqueued(&b);
    check_queue(&queue);
    assert(queue.proc_num == 2 && list_next(&a.run_link) == &c.run_link);
    b.time_slice = MAX_TIME_SLICE + 1;
    policy->enqueue(&queue, &b);
    assert(b.time_slice == MAX_TIME_SLICE);
    policy->dequeue(&queue, &a);
    policy->dequeue(&queue, &c);
    assert(policy->pick_next(&queue) == &b);
    policy->dequeue(&queue, &b);
    for (int i = 0; i < 3; ++i) {
        check_unqueued(members[i]);
    }
    check_queue(&queue);
    assert(queue.proc_num == 0 && policy->pick_next(&queue) == NULL);

    b.time_slice = 2;
    policy->proc_tick(&queue, &b);
    assert(b.time_slice == 1 && b.need_resched == 0);
    policy->proc_tick(&queue, &b);
    assert(b.time_slice == 0 && b.need_resched == 1);
    policy->proc_tick(&queue, &b);
    assert(b.time_slice == 0 && b.need_resched == 1);
    b.need_resched = 0;
    b.time_slice = -2;
    policy->proc_tick(&queue, &b);
    assert(b.time_slice == 0 && b.need_resched == 1);
    cprintf("RR-QUEUE PASS empty tail duplicate middle counts ownership slice\n");
}

static void
check_vector(void)
{
    assert(!sie_enabled());
    assert(read_csr(stvec) == (uintptr_t)__alltraps);
    assert(read_csr(sscratch) == 0);
}

/* Let one real pending interrupt through. The original ISR rearms the next one. */
static void
one_timer(void)
{
    assert(!sie_enabled() && (read_csr(sie) & MIP_STIP));
    size_t before = ticks;
    uint64_t deadline = rdtime() + 1000000;
    while (!(read_csr(sip) & MIP_STIP) && rdtime() < deadline) {
    }
    assert(read_csr(sip) & MIP_STIP);
    intr_enable();
    while (ticks == before && rdtime() < deadline) {
    }
    intr_disable();
    assert(ticks == before + 1);
    assert(!(read_csr(sip) & MIP_STIP));
}

void
rr_a_forward(struct proc_struct *proc)
{
    assert(proc == current && proc != NULL);
    assert(!sie_enabled());
    forwarded++;
}

void
rr_a_early(struct run_queue *queue)
{
    active_rq = queue;
    assert(current == NULL && idleproc == NULL);
    test_lab6_rr_scheduler();
    check_rr_operations();
    check_vector();
    clock_init();
    assert(read_csr(sie) & MIP_STIP);
    cprintf("RR-VECTOR early stvec=0x%lx sscratch=0 STIE=1 SIE=0\n",
            read_csr(stvec));
    one_timer();
    one_timer();
    assert(ticks == 2 && forwarded == 0 && current == NULL);
    cprintf("RR-NO-CURRENT PASS ticks=%lu forwarded=%u\n", (unsigned long)ticks, forwarded);
    clear_csr(sie, MIP_STIP);
}

void
rr_a_idle(void)
{
    assert(current == idleproc);
    check_unqueued(current);
    check_queue(active_rq);
    assert(active_rq->proc_num == 0);
    default_sched_class.enqueue(active_rq, idleproc);
    assert(active_rq->proc_num == 0);
    check_unqueued(idleproc);

    check_vector();
    unsigned before = forwarded;
    current->need_resched = 0;
    clock_init();
    one_timer();
    assert(ticks == 1 && forwarded == before + 1);
    assert(current == idleproc && current->need_resched == 1 && current->time_slice == 0);
    cprintf("RR-IDLE PASS ticks=1 forwarded=1 need_resched=1 slice=0\n");
    clear_csr(sie, MIP_STIP);

    int old_runs = current->runs;
    schedule();
    assert(!sie_enabled() && current == idleproc && current->need_resched == 0);
    intr_enable();
    schedule();
    assert(sie_enabled() && current == idleproc && current->runs == old_runs + 2);
    intr_disable();
    idleproc->need_resched = 1;
    cprintf("RR-SIE EMPTY PASS entry0=0 entry1=1 selections=2\n");
}

void
rr_a_boot_ready(void)
{
    check_vector();
    assert(read_csr(sie) & MIP_STIP);
    assert(current == idleproc && initproc != NULL);
    check_queue(active_rq);
    assert(active_rq->proc_num == 1 && initproc->rq == active_rq);
    cprintf("RR-BOOT PASS stvec=0x%lx STIE=1 SIE=0 init_pid=%d\n",
            read_csr(stvec), initproc->pid);
}

static unsigned thread_order[4];
static unsigned thread_events;
static int worker_pids[2];

static void
check_kernel_timer(struct proc_struct *peer)
{
    struct proc_struct *owner = current;
    int peer_runs = peer->runs;
    assert(peer->rq == active_rq && peer_runs == 0);
    intr_disable();
    owner->need_resched = 0;
    owner->time_slice = 1;
    unsigned before = forwarded;
    one_timer();
    assert(forwarded == before + 1);
    assert(current == owner && owner->time_slice == 0 && owner->need_resched == 1);
    assert(peer->runs == peer_runs && peer->rq == active_rq);
    cprintf("RR-KERNEL-TIMER PASS pid=%d slice=1->0 resched=1 peer_runs=%d\n",
            owner->pid, peer_runs);
}

static int
rr_a_worker(void *arg)
{
    unsigned id = (uintptr_t)arg;
    check_unqueued(current);
    int other_pid = worker_pids[1 - id];
    struct proc_struct *other = find_proc(other_pid);
    assert(other != NULL);
    if (id == 0) {
        check_kernel_timer(other);
    }
    for (unsigned phase = 0; phase < 2; ++phase) {
        if (phase == 0) {
            intr_disable();
        } else {
            intr_enable();
        }
        assert(thread_events < sizeof(thread_order) / sizeof(thread_order[0]));
        thread_order[thread_events++] = phase * 2 + id;
        int pid = current->pid;
        other = find_proc(other_pid);
        assert(other != NULL);
        int other_runs = other->runs;
        schedule();
        assert(current->pid == pid && sie_enabled() == phase);
        check_unqueued(current);
        other = find_proc(other_pid);
        assert(other != NULL && other->runs > other_runs);
        cprintf("RR-SIE SWITCH worker=%u pid=%d entry=%u restored=%u\n",
                id, pid, phase, (unsigned)sie_enabled());
    }
    return 0;
}

void
rr_a_kernel_threads(void)
{
    size_t before = nr_free_pages();
    for (unsigned i = 0; i < 2; ++i) {
        worker_pids[i] = kernel_thread(rr_a_worker, (void *)(uintptr_t)i, 0);
        assert(worker_pids[i] > 0);
    }
    for (unsigned i = 0; i < 2; ++i) {
        assert(do_wait(worker_pids[i], NULL) == 0);
    }
    assert(thread_events == 4);
    for (unsigned i = 0; i < thread_events; ++i) {
        assert(thread_order[i] == i);
    }
    assert(nr_free_pages() == before && initproc->cptr == NULL);
    assert(active_rq->proc_num == 0);
    cprintf("RR-KTHREAD PASS order=A0,B0,A1,B1 pages_before=%lu pages_after=%lu\n",
            (unsigned long)before, (unsigned long)nr_free_pages());
}

static bool
is_timer(struct trapframe *tf)
{
    return tf->cause == (((uintptr_t)1 << (8 * sizeof(uintptr_t) - 1)) | IRQ_S_TIMER);
}

void
rr_a_after_dispatch(struct proc_struct *owner, struct trapframe *tf, int old_slice)
{
    if (!is_timer(tf)) {
        return;
    }
    assert(current == owner && !sie_enabled());
    if (owner == idleproc) {
        assert(owner->need_resched == 1 && owner->time_slice == old_slice);
    } else {
        assert(owner->time_slice == (old_slice > 0 ? old_slice - 1 : 0));
        if (owner->time_slice == 0) {
            assert(owner->need_resched == 1);
        }
        if (!trap_in_kernel(tf) && old_slice == 1 && !(owner->flags & PF_EXITING)) {
            cprintf("RR-TICK tick=%lu pid=%d slice=1->0 resched=1 owner_unchanged=1\n",
                    (unsigned long)ticks, owner->pid);
        }
    }
}

void
rr_a_user_point(struct trapframe *tf)
{
    assert(!trap_in_kernel(tf) && !sie_enabled() && current->need_resched);
    if (is_timer(tf)) {
        assert(current != idleproc && current->time_slice == 0);
        user_expirations++;
        cprintf("RR-SAFE tick=%lu pid=%d site=U-trap-tail\n",
                (unsigned long)ticks, current->pid);
    }
}

void
rr_a_resources(size_t before, size_t after, int processes)
{
    check_queue(active_rq);
    assert(active_rq->proc_num == 0 && before == after && processes == 2);
    assert(observed_pcbs >= 8 && user_expirations >= 8);
    cprintf("RR-RESOURCES PASS pages_before=%lu pages_after=%lu processes=%d queue=0\n",
            (unsigned long)before, (unsigned long)after, processes);
}

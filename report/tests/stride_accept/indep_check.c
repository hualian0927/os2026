/* 独立验收：基于不变量与参考模型对拍，不复用 check.c 的断言序列。
 * 编译方式与 check.c 相同：直接 include 生产实现，宿主机 gcc + ASan/UBSan。 */
#include <default_sched_stride.c>
#include <string.h>
#include <stdarg.h>

void __noreturn
__panic(const char *file, int line, const char *fmt, ...)
{
    (void)file; (void)line; (void)fmt;
    __builtin_trap();
}

struct proc_struct *idleproc;
struct proc_struct *current;

extern int vprintf(const char *fmt, va_list ap);
int cprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vprintf(fmt, ap);
    va_end(ap);
    return r;
}

static int g_fail = 0;

#define EXPECT(cond, msg)                                                      \
    do {                                                                       \
        if (!(cond)) {                                                         \
            cprintf("  FAIL: %s (line %d)\n", msg, __LINE__);                  \
            g_fail++;                                                          \
        }                                                                      \
    } while (0)

/* ---------- 独立参考模型：数组扫描最小 stride（不依赖斜堆） ---------- */
static uint32_t ref_pass(uint32_t prio)
{
    if (prio == 0) prio = 1;
    uint32_t p = BIG_STRIDE / prio;
    return p == 0 ? 1 : p;
}

/* 无符号回绕下“a 是否严格小于 b”的参考判定（serial number 语义） */
static int ref_less(uint32_t a, uint32_t b)
{
    uint32_t d = b - a;             /* b - a 落在 (0, HALF) 内表示 a < b */
    return d != 0 && d < 0x80000000U;
}

/* 从 procs[0..n) 中选出仍在队列里的最小 stride 者 */
static struct proc_struct *ref_pick(struct proc_struct *procs[], int n)
{
    struct proc_struct *best = NULL;
    for (int i = 0; i < n; i++) {
        if (procs[i]->rq == NULL) continue;
        if (best == NULL || ref_less(procs[i]->lab6_stride, best->lab6_stride))
            best = procs[i];
    }
    return best;
}

/* ---------- 斜堆不变量 ---------- */
static int heap_nodes(skew_heap_entry_t *h)
{
    if (h == NULL) return 0;
    return 1 + heap_nodes(h->left) + heap_nodes(h->right);
}

static void heap_check(skew_heap_entry_t *h, skew_heap_entry_t *parent)
{
    if (h == NULL) return;
    EXPECT(h->parent == parent, "heap parent pointer");
    if (h->left) {
        EXPECT(proc_stride_comp_f(h, h->left) == -1, "heap order vs left");
        heap_check(h->left, h);
    }
    if (h->right) {
        EXPECT(proc_stride_comp_f(h, h->right) == -1, "heap order vs right");
        heap_check(h->right, h);
    }
}

static void check_rq(struct run_queue *rq, struct proc_struct *procs[], int n)
{
    EXPECT(heap_nodes(rq->lab6_run_pool) == (int)rq->proc_num,
           "proc_num == heap node count");
    heap_check(rq->lab6_run_pool, NULL);
    int inq = 0;
    for (int i = 0; i < n; i++)
        if (procs[i]->rq == rq) inq++;
    EXPECT(inq == (int)rq->proc_num, "proc->rq count == proc_num");
}

static void init_proc(struct proc_struct *p, int pid, uint32_t stride,
                      uint32_t prio, int runs)
{
    memset(p, 0, sizeof(*p));
    p->pid = pid;
    p->lab6_stride = stride;
    p->lab6_priority = prio;
    p->runs = runs;
    skew_heap_init(&p->lab6_run_pool);
}

/* ---------- 用例 1：空队列 / 重复入队 / idle 过滤 ---------- */
static void test_empty_dup_idle(void)
{
    struct run_queue rq;
    struct proc_struct p;
    memset(&rq, 0, sizeof(rq));
    stride_init(&rq);
    EXPECT(rq.proc_num == 0 && rq.lab6_run_pool == NULL, "empty init");
    EXPECT(stride_pick_next(&rq) == NULL, "empty pick_next -> NULL");

    init_proc(&p, 10, 0, 0, 0);
    stride_enqueue(&rq, &p);
    EXPECT(rq.proc_num == 1, "first enqueue");
    EXPECT(p.lab6_priority == 1, "priority 0 normalized to 1");
    EXPECT(p.time_slice == MAX_TIME_SLICE, "time_slice initialized");

    stride_enqueue(&rq, &p);            /* 重复入队 */
    EXPECT(rq.proc_num == 1, "duplicate enqueue ignored");

    idleproc = &p;                       /* idle 过滤 */
    stride_enqueue(&rq, &p);
    EXPECT(rq.proc_num == 1, "idle enqueue ignored");
    idleproc = NULL;

    stride_dequeue(&rq, &p);
    EXPECT(rq.proc_num == 0 && rq.lab6_run_pool == NULL, "dequeue last");
    EXPECT(p.rq == NULL, "dequeued rq cleared");
    EXPECT(p.lab6_run_pool.parent == NULL && p.lab6_run_pool.left == NULL &&
           p.lab6_run_pool.right == NULL, "dequeued node reset");
}

/* ---------- 用例 2：随机序列 + 参考模型对拍 + 堆不变量 ---------- */
static void test_model_random(void)
{
    enum { N = 7 };
    struct proc_struct procs[N];
    struct proc_struct *ptrs[N];
    struct run_queue rq;
    memset(&rq, 0, sizeof(rq));
    stride_init(&rq);

    uint32_t seed = 0x12345678U;
    (void)seed;
    for (int i = 0; i < N; i++) {
        init_proc(&procs[i], 100 + i, 0, 0, 1);   /* runs=1: 已运行进程，不触发新进程对齐 */
        ptrs[i] = &procs[i];
        procs[i].lab6_priority = (uint32_t)(1 + i);   /* 1..7 */
        procs[i].lab6_stride = (uint32_t)(i * 1000);
        stride_enqueue(&rq, &procs[i]);
    }

    for (int step = 0; step < 400; step++) {
        struct proc_struct *expect = ref_pick(ptrs, N);
        uint32_t before = expect->lab6_stride;   /* pick_next 之前取 */
        struct proc_struct *got = stride_pick_next(&rq);
        if (got != expect) {
            cprintf("  MISMATCH step=%d got pid=%d expect pid=%d\n",
                    step, got->pid, expect->pid);
            for (int k = 0; k < N; k++)
                cprintf("    inq pid=%d stride=%u prio=%u\n",
                        ptrs[k]->pid, ptrs[k]->lab6_stride, ptrs[k]->lab6_priority);
        }
        EXPECT(got == expect, "pick_next == reference model");

        /* 独立预测 stride 增量 */
        uint32_t want = before + ref_pass(got->lab6_priority);
        EXPECT(got->lab6_stride == want, "pick_next stride increment");

        stride_dequeue(&rq, got);
        stride_enqueue(&rq, got);       /* 运行一个时间片后重新就绪 */
        check_rq(&rq, ptrs, N);
    }
}

/* ---------- 用例 3：优先级 0 / 超大优先级 / 边界 stride ---------- */
static void test_priority_edges(void)
{
    struct run_queue rq;
    struct proc_struct a, b;
    memset(&rq, 0, sizeof(rq));
    stride_init(&rq);

    init_proc(&a, 1, 0, 0, 0);              /* priority 0 -> 1 */
    init_proc(&b, 2, 100, 0xFFFFFFFFU, 0);  /* 超大优先级 -> pass 至少 1 */
    stride_enqueue(&rq, &a);
    stride_enqueue(&rq, &b);

    struct proc_struct *p = stride_pick_next(&rq);
    EXPECT(p == &a, "priority-0 picks smallest stride first");
    EXPECT(a.lab6_stride == BIG_STRIDE, "priority-0 pass == BIG_STRIDE");

    stride_dequeue(&rq, &a);
    p = stride_pick_next(&rq);
    EXPECT(p == &b, "second pick is b");
    EXPECT(b.lab6_stride == 101, "huge priority pass clamps to 1");

    stride_dequeue(&rq, &b);
    EXPECT(rq.proc_num == 0, "drained");
}

/* ---------- 用例 4：uint32 回绕后的序关系 ---------- */
static void test_wrap_order(void)
{
    struct run_queue rq;
    struct proc_struct a, b;
    memset(&rq, 0, sizeof(rq));
    stride_init(&rq);

    /* a 在回绕前，b 在回绕后：真实顺序 a < b */
    init_proc(&a, 1, 0xFFFFFFF0U, 1, 0);
    init_proc(&b, 2, 0x00000010U, 1, 0);
    stride_enqueue(&rq, &a);
    stride_enqueue(&rq, &b);
    check_rq(&rq, (struct proc_struct *[]){&a, &b}, 2);

    EXPECT(stride_pick_next(&rq) == &a, "wrap: a before b");
    stride_dequeue(&rq, &a);
    EXPECT(stride_pick_next(&rq) == &b, "wrap: then b");
    stride_dequeue(&rq, &b);
}

/* ---------- 用例 5：时间片递减与 need_resched ---------- */
static void test_tick(void)
{
    struct run_queue rq;
    struct proc_struct p;
    memset(&rq, 0, sizeof(rq));
    stride_init(&rq);

    init_proc(&p, 5, 0, 1, 0);
    stride_enqueue(&rq, &p);
    p.need_resched = 0;

    for (int i = 0; i < MAX_TIME_SLICE - 1; i++) {
        stride_proc_tick(&rq, &p);
        EXPECT(p.time_slice == MAX_TIME_SLICE - 1 - i, "time_slice decrement");
        EXPECT(p.need_resched == 0, "no resched before exhaustion");
    }
    stride_proc_tick(&rq, &p);
    EXPECT(p.time_slice == 0 && p.need_resched == 1, "resched at exhaustion");
    stride_proc_tick(&rq, &p);
    EXPECT(p.time_slice == 0 && p.need_resched == 1, "tick at zero stays 0");
}

/* ---------- 用例 6：长时间份额与优先级成正比（参考模型 + 实测） ---------- */
static void test_share_ratio(void)
{
    enum { N = 5, ROUNDS = 20000 };
    struct proc_struct procs[N];
    struct run_queue rq;
    long hits[N];
    memset(&rq, 0, sizeof(rq));
    memset(hits, 0, sizeof(hits));
    stride_init(&rq);

    for (int i = 0; i < N; i++) {
        init_proc(&procs[i], i + 1, 0, (uint32_t)(i + 1), 1);
        stride_enqueue(&rq, &procs[i]);
    }

    for (int r = 0; r < ROUNDS; r++) {
        struct proc_struct *p = stride_pick_next(&rq);
        stride_dequeue(&rq, p);
        for (int i = 0; i < N; i++)
            if (p == &procs[i]) hits[i]++;
        /* 重新入队（保留累计 stride，模拟被再次调度） */
        stride_enqueue(&rq, p);
    }

    /* 期望比例 1:2:3:4:5，总份额 15；允许 ±12% 偏差 */
    for (int i = 0; i < N; i++) {
        double expect = (double)ROUNDS * (i + 1) / 15.0;
        double diff = (double)hits[i] - expect;
        if (diff < 0) diff = -diff;
        EXPECT(diff <= expect * 0.12, "share proportional to priority");
        cprintf("  prio %d: hits=%ld expect=%.0f\n", i + 1, hits[i], expect);
    }
}

int main(void)
{
    cprintf("== independent Stride acceptance ==\n");
    test_empty_dup_idle();
    test_model_random();
    test_priority_edges();
    test_wrap_order();
    test_tick();
    test_share_ratio();
    if (g_fail == 0) {
        cprintf("PASS: all independent Stride checks\n");
        return 0;
    }
    cprintf("FAILED: %d checks\n", g_fail);
    return 1;
}

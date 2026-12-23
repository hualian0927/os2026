#!/usr/bin/env python3
"""独立参考模型：纯 Python 模拟 Stride 策略（不复用任何 C 代码）。

用途：
1. 验证「经过足够多时间片，各进程获得的时间片数 ∝ 优先级」这一性质；
2. 模拟 priority.c 的真实场景（5 个子进程先后 fork、父进程 wait），
   看理论比例与实测 `1 2 2 3 4` 的差异来源。
"""
BIG = 0x7FFFFFFF
HALF = 0x80000000


def pass_of(prio):
    prio = max(prio, 1)
    return max(BIG // prio, 1)


def less(a, b):
    """无符号回绕下 a < b（serial number 语义）"""
    d = (b - a) & 0xFFFFFFFF
    return d != 0 and d < HALF


class Proc:
    def __init__(self, pid, prio, stride=0, runs=0):
        self.pid = pid
        self.prio = prio
        self.stride = stride
        self.runs = runs
        self.in_q = False


def enqueue(q, p, align_new=True):
    """模拟 stride_enqueue：新进程对齐堆顶（floor），已运行进程保留 stride。"""
    if p.in_q:
        return
    if align_new and p.runs == 0 and p.stride == 0 and any(x.in_q for x in q):
        floor = None
        for x in q:
            if x.in_q and (floor is None or less(x.stride, floor.stride)):
                floor = x
        if floor is not None:
            p.stride = floor.stride
    p.in_q = True


def pick(q):
    best = None
    for p in q:
        if not p.in_q:
            continue
        if best is None or less(p.stride, best.stride):
            best = p
    return best


def run_round_robin_share(rounds=20000):
    """场景 1：5 个常驻进程 prio 1..5，每轮选最小者并 +pass。"""
    procs = [Proc(i + 1, i + 1, stride=0, runs=1) for i in range(5)]
    q = procs
    for p in procs:
        enqueue(q, p, align_new=False)
    hits = [0] * 5
    for _ in range(rounds):
        p = pick(q)
        p.in_q = False
        hits[p.pid - 1] += 1
        p.stride = (p.stride + pass_of(p.prio)) & 0xFFFFFFFF
        p.in_q = True
    return hits


def simulate_priority_c():
    """场景 2：priority.c —— 全局时钟 200 ticks（2000ms），
    期间所有子进程共享 CPU，时钟到点一起退出。"""
    parent = Proc(1, 6, stride=0, runs=1)
    q = [parent]
    parent.in_q = True

    # 父进程 fork 5 个子进程：子进程创建后入队（stride=0, runs=0 → 对齐 floor）
    kids = []
    for i in range(5):
        k = Proc(2 + i, i + 1, stride=0, runs=0)
        kids.append(k)
        q.append(k)
        enqueue(q, k, align_new=True)

    # 父进程进入 wait，离开运行队列
    parent.in_q = False

    ticks = [0] * 5
    for _ in range(200):
        p = pick(q)
        if p is None:
            break
        p.in_q = False
        if p in kids:
            ticks[kids.index(p)] += 1
        p.stride = (p.stride + pass_of(p.prio)) & 0xFFFFFFFF
        p.runs += 1
        p.in_q = True
    return ticks


def main():
    hits = run_round_robin_share()
    total = sum(hits)
    print("== 场景 1：常驻 5 进程 prio 1..5，%d 次调度 ==" % total)
    print("hits   :", hits)
    print("占比   :", ["%.3f" % (h / total) for h in hits])
    print("理论   :", ["%.3f" % (i / 15) for i in range(1, 6)])
    err = max(abs(hits[i] / total - (i + 1) / 15) for i in range(5))
    print("最大偏差: %.4f" % err)

    ticks = simulate_priority_c()
    print()
    print("== 场景 2：priority.c 模拟（5 子进程各跑满 200 tick 后退出）==")
    print("ticks  :", ticks)
    base = ticks[0] if ticks[0] else 1
    norm = [(t * 2 // base + 1) // 2 for t in ticks]
    print("归一化 :", norm, "（实测 priority.c 输出 1 2 2 3 4）")
    print("理想   : [1, 2, 3, 4, 5]")
    print("acc 比例:", ["%.2f" % (t / base) for t in ticks])


if __name__ == "__main__":
    main()

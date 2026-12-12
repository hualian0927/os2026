# Lab6 模块一理解题与 RR 审查

李华濂（2412351） · 第 3 轮 · 2026-12-11

分析基于本地 Lab5 的 `lab5/code`、Lab6 的 `lab6/lab6_new` 和第 2 轮记录。第 4 轮已补测其中部分边界，见[独立验收与交接](成员A独立验收与交接.md)。当前默认策略为 RR，时间片上限为 5 个 tick。 [实验题目](题目.txt#L40) · [完整提示词](prompt.md) · [上一轮验证](evidence/2026-12-11-rr/README.md)

## 一、模块一的六项理解题

### 1．`sched_class` 的函数指针

| 成员 | 职责 | 本工程调用时机 |
| --- | --- | --- |
| `name` | 标识策略，供启动日志和评分断言使用 | `sched_init()` 初始化后打印 |
| `init(rq)` | 初始化队列和策略状态 | `sched_init()` 已选定策略和队列后 |
| `enqueue(rq, proc)` | 将可运行进程加入就绪结构，更新归属、计数与所需的策略字段 | `wakeup_proc()` 使其他进程变为可运行时，或 `schedule()` 重新排队仍可运行的当前进程时 |
| `dequeue(rq, proc)` | 从就绪结构移除已入队的进程，更新归属和计数 | `schedule()` 选中实际候选进程后 |
| `pick_next(rq)` | 选取一个队列成员，空队列返回 `NULL`，候选的摘除由后续 `dequeue` 完成 | `schedule()` 处理完当前进程后 |
| `proc_tick(rq, proc)` | 根据策略处理运行中进程的节拍，例如消耗时间片并请求重调度 | 定时中断经 `sched_class_proc_tick()` 转发给非 idle 的当前进程时 |

函数指针让通用代码用同一套调用顺序处理不同策略。RR 可以沿链表取队首，未来的 Stride 可以从斜堆选出候选，通用框架只接收 PCB 指针。头文件提到的 `load_balance` 和 `get_proc` 是注释中的扩展设想，当前结构体没有这两个成员。 [接口定义](../code/kern/schedule/sched.h#L17) · [通用调用](../code/kern/schedule/sched.c#L16)

### 2．Lab5 的进程链表与 Lab6 的运行队列

Lab5 没有 `struct run_queue` 或 `struct sched_class`。`schedule()` 从当前进程的 `list_link` 后面沿全局 `proc_list` 循环扫描，检查每个 PCB 的 `state`。这条链表还参与 PID 分配和进程登记，可包含睡眠及尚未回收的僵尸进程。Lab6 保留该管理链表，另用 `run_link` 或堆节点表示等待 CPU 的进程。 [Lab5 调度头文件](https://github.com/hualian0927/os2026/blob/eb81765404c6c6c1309a9a214c0c37a266b6f40e/code/kern/schedule/sched.h#L4) · [Lab5 调度实现](https://github.com/hualian0927/os2026/blob/eb81765404c6c6c1309a9a214c0c37a266b6f40e/code/kern/schedule/sched.c#L29) · [Lab6 PID 分配](../code/kern/process/proc.c#L165)

| Lab6 字段 | 用途 |
| --- | --- |
| `run_queue.run_list` 与 `proc_struct.run_link` | RR 的双向循环链表哨兵与 PCB 节点，支持常数时间的尾部插入、取首和已知节点摘除 |
| `run_queue.lab6_run_pool` 与 `proc_struct.lab6_run_pool` | 斜堆根指针与嵌入 PCB 的堆节点，提供按键选择候选所需的结构 |
| `run_queue.proc_num` | 当前策略下等待 CPU 的队列成员数 |
| `run_queue.max_time_slice`、`proc_struct.time_slice` | 队列时间片上限和单个进程的剩余 tick 数 |
| `proc_struct.rq` | 等待 CPU 时所属的运行队列，RR 出队后清为 `NULL` |

一个活动调度类维护自己使用的结构。当前 RR 初始化时将堆根置空，所有 RR 成员只进链表。斜堆字段为后续策略保留。 [运行队列](../code/kern/schedule/sched.h#L40) · [PCB 字段](../code/kern/process/proc.h#L57) · [RR 初始化](../code/kern/schedule/default_sched.c#L9)

### 3．`sched_init()`、`wakeup_proc()` 和 `schedule()` 如何解耦

- `sched_init()` 初始化 `timer_list`，将当前策略指向 `default_sched_class`，将 `rq` 指向静态队列 `__rq`，设置上限后调用策略的 `init`。当前定时中断直接经 Trap 转发节拍，`timer_list` 在这里仅初始化。 [初始化代码](../code/kern/schedule/sched.c#L49)
- `wakeup_proc()` 在本地关中断区内把进程设为 `PROC_RUNNABLE` 并清除等待原因，目标有别于当前进程时交给策略入队。已可运行的目标只触发警告，僵尸目标有断言。Lab5 的唤醒只改状态，之后靠扫描 `proc_list` 找到该进程。 [Lab6 唤醒](../code/kern/schedule/sched.c#L64) · [Lab5 唤醒](https://github.com/hualian0927/os2026/blob/eb81765404c6c6c1309a9a214c0c37a266b6f40e/code/kern/schedule/sched.c#L7)
- `schedule()` 保存并关闭本地中断，清当前进程的 `need_resched`，让仍可运行的当前进程重新参与竞争，再依次调用 `pick_next` 与 `dequeue`，空队列改选 idle。选中的进程 `runs` 加一，只有目标改变才调用 `proc_run()`。`proc_run()` 更新 `current`、切换页表并通过 `switch_to` 切换内核上下文。原调用者恢复执行时，按进入临界区之前的状态恢复中断。 [通用调度](../code/kern/schedule/sched.c#L90) · [进程切换](../code/kern/process/proc.c#L356) · [上下文切换](../code/kern/process/switch.S#L8)

### 4．从内核启动到 RR 绑定

`kern_entry` 建立启动页表和内核栈后跳到 `kern_init()`。内核初始化控制台和设备树，安装 Trap 向量，然后初始化 PMM、PIC 和 VMM。接着 `sched_init()` 完成 RR 绑定和队列初始化，`proc_init()` 才建立进程表、将 `current` 设为 idle，并创建可入队的 init 内核线程。最后 `clock_init()` 注册首个事件，`intr_enable()` 打开本地中断，`cpu_idle()` 检查 idle 已置位的 `need_resched` 并开始第一次调度。队列先初始化的直接原因是 `proc_init()` 创建 init 时会走 `do_fork() → wakeup_proc() → enqueue()`。 [入口汇编](../code/kern/init/entry.S#L6) · [初始化顺序](../code/kern/init/init.c#L19) · [创建 idle 与 init](../code/kern/process/proc.c#L312) · [发布进程](../code/kern/process/proc.c#L715)

### 5．时钟中断、重调度标志与切换

```mermaid
flowchart TD
    A["S 态定时中断 IRQ_S_TIMER"] --> B["__alltraps 保存现场<br/>trap 安装本次 trapframe"]
    B --> C["重装下一个时钟事件<br/>ticks 加一"]
    C --> D{"current 存在？"}
    D -->|否| Z["分派结束后直接恢复现场"]
    D -->|是| E["sched_class_proc_tick(current)"]
    E --> F{"当前是 idle？"}
    F -->|是| G["idle.need_resched = 1"]
    F -->|否| I["RR_proc_tick 消耗剩余 tick<br/>耗尽时设 need_resched = 1"]
    G --> H
    I --> H
    H --> J["trap 尾部恢复原 tf 指针"]
    J --> K{"本次 trap 来自用户态？"}
    K -->|否| L["恢复中断前现场<br/>idle 循环或其他显式调度点可处理请求"]
    K -->|是| M{"PF_EXITING？"}
    M -->|是| N["do_exit 标为僵尸并主动调度"]
    M -->|否| O{"need_resched 为真？"}
    O -->|否| P["恢复当前 trapframe 并 sret"]
    O -->|是| Q["schedule 保存并关闭本地中断<br/>清当前 need_resched"]
    N --> Q
    Q --> R["当前仍可运行且非 idle 时 enqueue"]
    R --> S["pick_next"]
    S --> T{"有候选？"}
    T -->|是| U["dequeue 候选"]
    T -->|否| V["选择 idleproc"]
    U --> W["目标 runs 加一"]
    V --> W
    W --> X["目标变化时 proc_run 和 switch_to<br/>选中进程沿自己的上下文继续"]
    Y["cpu_idle 发现标志<br/>或阻塞、退出等显式调度点"] --> Q
```

图中 `trap` 只在存在 `current` 时临时保存和恢复其 `tf`。本次 Trap 的来源由保存的 `sstatus.SPP` 判断。用户来源且没有先走退出路径时，`trap()` 尾部才消费 `need_resched` 并调用 `schedule()`。内核来源的时钟中断可以设置标志，随后返回原内核执行流。idle 有自己的检查循环，`do_wait()` 和 `do_exit()` 也有显式调度点。用户 `yield()` 经系统调用设置同一标志。若发生切换，原进程之后被选回来时才从它自己的 `schedule()` 继续，最终由 `__trapret` 恢复寄存器并执行 `sret`。 [时钟中断](../code/kern/trap/trap.c#L98) · [Trap 尾部](../code/kern/trap/trap.c#L172) · [idle 循环](../code/kern/process/proc.c#L345) · [等待](../code/kern/process/proc.c#L673) · [退出和让出](../code/kern/process/proc.c#L813) · [Trap 返回](../code/kern/trap/trapentry.S#L117)

### 6．增加或切换调度算法的最小接入点

新策略在独立源文件里定义带名称和五个函数的 `struct sched_class` 实例，通过头文件声明并纳入内核构建，再由 `sched_init()` 在启动时绑定这一实例并调用其 `init`。本工程已经声明了 `stride_sched_class`，正式源文件仍是占位，默认绑定保持 RR。现有调度、唤醒和时钟处理可以沿用。运行中换策略另需停住队列变更、迁移成员、同步归属及处理剩余时间片，当前代码只定义了启动绑定。 [策略声明](../code/kern/schedule/default_sched.h#L4) · [默认绑定](../code/kern/schedule/sched.c#L51) · [Stride 占位](../code/kern/schedule/default_sched_stride.c#L8)

## 二、RR 报告题

### 实际提示词与同名函数比较

完整原文见提示词记录第 2 条。它约束了五个接口、队列归属、计数、有效时间片、空队列和 idle 行为，并要求保留原评分流程。两版都有 `schedule()`。Lab5 扫描全局 `proc_list`，最坏需要检查所有登记进程。Lab6 由当前策略在独立就绪队列中选择，RR 取首以及入队、出队均为常数时间。直接移植 Lab5 的扫描会绕开 RR 的队首规则，也会遗漏候选出队，导致运行中进程仍留在就绪队列，破坏成员数、队列归属和后续策略切换所依赖的约定。 [实际提示词](prompt.md) · [Lab5 schedule](https://github.com/hualian0927/os2026/blob/eb81765404c6c6c1309a9a214c0c37a266b6f40e/code/kern/schedule/sched.c#L29) · [Lab6 schedule](../code/kern/schedule/sched.c#L90)

### 五个 RR 接口和链表边界

| 接口 | 本人的实现与边界处理 |
| --- | --- |
| `RR_init` | `list_init` 让哨兵的前驱和后继均指向自身，成员数为 0，堆根为空，上限设为 `MAX_TIME_SLICE`，即 5 |
| `RR_enqueue` | 过滤 idle。同队列重复入队在检查节点已连接后直接返回，队列顺序和计数保持原值。其余入队要求 `rq == NULL`、节点自环，以及队列上限大于 0。余额在 `1..max_time_slice` 时保留，其他值换成上限。通过 `list_add_before(&rq->run_list, &proc->run_link)` 插到哨兵之前，即队尾，再设置归属并加计数 |
| `RR_dequeue` | 要求归属正确、节点已连接且计数大于 0。用 `list_del_init` 接回前后邻居并把节点重置为自环，再清 `rq` 并减计数。摘除最后一个成员后哨兵恢复空链表 |
| `RR_pick_next` | 先用 `list_empty` 排除哨兵自环。非空时用 `list_next` 取首节点，以 `le2proc(..., run_link)` 定位所属 PCB，保留全部队列状态 |
| `RR_proc_tick` | 余额大于 0 时减 1。余额到 0 或原本为非正值时归零并置 `need_resched=1`。运行中的 PCB 可直接扣减自己的余额，此时它已经出队 |

`default_sched_class` 的名称为 `RR_scheduler`，五个函数都已注册。只有一个普通进程可运行时，它可以刚入队就被重新选中并出队，时间片耗尽后得到新时间片，`runs` 加一，`proc_run` 无需执行。 [RR 实现](../code/kern/schedule/default_sched.c#L7) · [链表原语](../code/libs/list.h#L37) · [候选处理](../code/kern/schedule/sched.c#L95)

### 输出与现象

第 2 轮的正式材料目前有独立 RR 测试和实际 QEMU 输出。临时副本编入原样的 `tools/test_lab6.c`，只调用 RR 断言，得到以下输出。 [独立构建记录](evidence/2026-12-11-rr/rr-only-build.log) · [QEMU 原始输出](evidence/2026-12-11-rr/rr-only-qemu.log)

```text
sched class: RR_scheduler
[Test RR Scheduler] PASS
I am the child. spinning ...
I am the parent.  Killing the child...
kill returns 0
wait returns 0
spin may pass.
init check memory pass.
```

`spin` 的子进程进入 `while (1)` 后，父进程仍能重新运行并回收它。GDB 在第 5 个全局 tick 命中该子进程的 `RR_proc_tick()`，PID 为 3，观测到 `time_slice: 1 → 0`、`need_resched: 0 → 1`。另有 `hello`、`yield`、`forktest` 及内存回收结果。`yield` 用例可验证主动让出后继续执行，多进程长期公平性需要额外受控测量。正式 `make grade` 的分数待补，其注入器同时挂载 RR 和 Stride 测试，现阶段只有独立 RR 的通过记录。 [spin 用例](../code/user/spin.c#L5) · [GDB 原始记录](evidence/2026-12-11-rr/rr-only-gdb.log) · [运行结果总览](evidence/2026-12-11-rr/runtime-summary.json) · [评分注入器](../code/tools/inject.py#L165)

### 优缺点与时间片

RR 以队列顺序轮流给持续就绪的进程相近的 CPU 机会，队列开销低，纯计算用户进程耗尽余额后也会让其他任务运行。它按相同规则给所有进程安排时间片，交互紧急性、任务长度及 `lab6_priority` 当前都不参与选择。时间片小，持续就绪的任务通常更快轮到下一次运行，但切换、TLB 刷新和缓存扰动会更频繁。时间片大，切换成本在执行时间中的占比较低，但短任务可能在长任务后等得更久。代码每 100000 个 `rdtime` 计数重新装定时器，上一轮 QEMU 日志的计数频率为 10 MHz，对应约 10 ms 一个 tick，因此 5 tick 约为 50 ms 的名义量级。调度时机与全局节拍的相位、处理开销和返回路径都会影响单次实际运行时长。 [时钟驱动](../code/kern/driver/clock.c#L28) · [QEMU 定时器输出](evidence/2026-12-11-rr/make-debug.log) · [切换开销来源](../code/kern/process/proc.c#L356)

### 优先级 RR 和多核的提示词扩展

可在原提示词后增加以下要求。优先级规则采用高优先级优先、同级 RR，并明确持续高优负载的饥饿限制。 [现有优先级接口](../code/kern/process/proc.c#L924)

> 在单 hart 调度框架内增加独立的优先级 RR。定义 1 至 32 级且数字越大优先级越高，超范围值夹到最近边界，各级使用 FIFO 就绪队列。同级尾插、队首选，时间片仍为 5 tick。有效余额保留，耗尽后重新入队时补满。较高优先级进程就绪时标记当前低优进程需要重调度，在现有合法调度点切换；低优进程被高优进程抢占时，按现有框架回本级队尾并保留余额。明确就绪中升降级时在同一临界区移除旧成员并插入新级，运行中降级时与最高就绪级比较并在需要时置位。保持队列归属和总计数一致，验证同级轮转、跨级抢占、空队列、动态改级和低优饥饿现象。现阶段采用严格优先级，若要求限制饥饿，再明确老化阈值、提升上限及其测试。

当前工程按单 hart 设计。`current`、`idleproc` 和 `rq` 是全局状态，`local_intr_save` 只屏蔽本 hart 的中断，`volatile` 也不提供跨核互斥。若题目扩展至多核，提示词需要求每 hart 的 current、idle、栈和定时器初始化，选择全局带锁队列或带锁的每核队列，明确锁序、关中断范围和内存顺序，保证同一 PCB 在任何时刻只有一个运行者或一个队列所有者。还需定义亲和性、负载均衡、迁移期间的归属转移、远程唤醒与重调度 IPI，按地址空间共享方案处理跨 hart TLB 同步，并检查进程表、PID 发布和页分配器等被调度路径调用的共享状态。测试至少覆盖双核并发入队唤醒、迁移与退出、空闲核收到远程请求、不同 hart 上无重复执行。 [全局运行队列](../code/kern/schedule/sched.c#L12) · [全局进程指针](../code/kern/process/proc.c#L72) · [本地中断保护](../code/kern/sync/sync.h#L11) · [本次单核配置](../code/Makefile#L219)

## 三、实现审查与验收规格

### 源码审查和现有证据

| 检查点 | 审查结果与边界 | 现有证据 |
| --- | --- | --- |
| PCB 初始化及发布 | `alloc_proc` 保留原有字段初始化，`rq=NULL`，`run_link` 自环，余额与 stride 为 0，堆节点三指针为空，优先级为 1。先准备栈、内存和上下文，最后发布并唤醒。提前入队会让调度器拿到半初始化 PCB | 静态路径吻合，`forktest` 已完成。分配失败路径及每个字段尚无独立观测。 [分配](../code/kern/process/proc.c#L92) · [发布与失败回收](../code/kern/process/proc.c#L701) |
| 队列同步 | 唤醒和调度都在本地关中断区修改队列，内层 `proc_run` 再次保存中断状态。外层保存为关闭时，返回路径保持关闭。头文件里的 `rq_lock` 目前由单 hart 临界区约定落实。同队列重复入队的断言只检查节点有连接，链表和归属是否全局一致还须靠一致性检查 | 已有真实切换且正常结束，尚未分别验证 SIE 初始为 0、1 时的所有返回路径。 [同步原语](../code/kern/sync/sync.h#L11) · [调度临界区](../code/kern/schedule/sched.c#L64) |
| 用户 Trap 和页表切换 | 用户来源用 `sscratch` 取得内核栈，保存 `SPP` 与 `sepc`。用户 `ecall` 先推进 `epc` 再分发。调度返回沿各自的内核栈继续，`__trapret` 恢复寄存器并执行 `sret`。源码旧注释里的 `iret` 应以汇编的 `sret` 为准 | `hello`、`yield`、`spin`、`forktest` 覆盖基本用户入口及退出，尚未逐一观测内核来源和嵌套 Trap。 [Trap 分发](../code/kern/trap/trap.c#L134) · [汇编入口及返回](../code/kern/trap/trapentry.S#L5) |
| 调度时机与前提 | 当 `current=NULL` 时，时钟仍重装和计数，跳过调度交付。idle 的 tick 只置标志，真正切换靠 idle 循环。当前内核线程若一直计算且没有显式让出或阻塞，内核来源 Trap 的尾部不会替它执行抢占。新增可运行对象会入队，唤醒本身也不会立即抢占 | 已验证用户态忙循环可被抢占。启动空 `current`、空队列以及内核来源分支仍需针对性观测。 [时钟分支](../code/kern/trap/trap.c#L100) · [idle 处理](../code/kern/schedule/sched.c#L37) · [Trap 尾部](../code/kern/trap/trap.c#L185) |
| 全量集成 | 原评分入口同时注入两类测试。原评分脚本还保留 `-device loader`，上一轮本机 QEMU 8.2 的同类启动日志显示 OpenSBI 下一阶段地址为零。正式评分还需经可启动环境验证 | RR 局部通过，Stride 和全量评分未验收。 [注入入口](../code/tools/inject.py#L165) · [评分脚本参数](../code/tools/grade.sh#L320) · [旧启动记录](evidence/2026-12-11-rr/legacy-loader-qemu.log) |

### 成员 A 的可验收 Spec

以下约定适用于现有单 hart 工程的稳定状态。调度临界区内，正在离开 CPU 的进程可能短暂同时由 `current` 指向并已排队。选定的目标会先出队，随后获得 CPU。

| 验收项 | 输入或场景 | 可观察的预期 |
| --- | --- | --- |
| 初始状态与首次发布 | 取得新 PCB，随后完成子进程发布 | 初始字段符合上表且队列不变。首次从 `PROC_UNINIT` 唤醒后入队一次，余额补为 5 |
| 顺序、归属与计数 | 对空 RR 队列依次入 A、B，重复入 A | 可遍历到 A、B 两个节点，二者 `rq` 一致，`proc_num=2`。两次只调用 `pick_next` 均得到 A。摘 A 后其节点自环且 `rq=NULL`，计数为 1，队首是 B |
| 空与单进程边界 | 摘除最后成员，尝试入队 idle，或只剩当前进程可运行 | 哨兵自环且计数为 0，`pick_next=NULL`。idle 始终在就绪结构之外，空队列时作为目标。唯一普通进程可选中自身并在调度返回时已出队 |
| 全局进程状态 | A 执行，B 已就绪，C 已睡眠，D 为僵尸 | 稳定时只有 B 属于就绪队列。A 仍为 `PROC_RUNNABLE` 但 `rq=NULL`，C、D 均不排队。A 若阻塞或退出，调用 `schedule` 时跳过重新入队 |
| 余额与旗标 | 分别以 0、负数、大于 5 和 2 的余额入队，并对运行进程连续送节拍 | 前三种入队补为 5，余额 2 保留。从 `time_slice=2, need_resched=0` 开始，两次 tick 后分别为 `1/0`、`0/1`，继续 tick 保持 `0/1`。进程仍可运行并在耗尽后重新入队时补为 5 |
| 时钟、Trap 和中断状态 | 观测空 `current`、idle、用户来源和内核来源四条路径，分别从 SIE 开或关进入调度 | 每次定时事件重装且计数加一。空 `current` 跳过回调，idle 标记后由空闲循环处理，普通用户进程在 Trap 尾部处理调度标志，普通内核来源在 Trap 尾部保留请求。原调用者恢复后，SIE 与进入临界区之前一致 |
| 端到端进程生命周期 | 真实运行 fork、yield、忙循环及 wait | 有明确的父子运行次序、忙循环可被抢占、子进程回收后 PCB 和空闲页回到 init 检查的基线。已有基础结果，进一步验收应记录每次实际选择，避免仅凭进程输出推断轮转顺序 |

### FIFO、SJF 的接口与比较口径

五项接口和队列契约保持共用。新策略的 `init` 建立空结构，`enqueue/dequeue` 同步节点、归属和计数，`pick_next` 空时返回 `NULL`，有候选时让框架摘除，`proc_tick` 根据该策略处理节拍。空队列和 idle 仍由通用框架兜底。以下为后续比较规格。

| 策略 | 选择与抢占规则 | 相同键的顺序 |
| --- | --- | --- |
| FIFO/FCFS | 非抢占。先就绪先运行，新到达或时钟节拍均不会单独触发抢占。到阻塞、退出或显式让出时再选。让出的进程以一次新的入队排至队尾 | 同一 tick 到达按实际入队序号处理 |
| 非抢占 SJF | 每次调度选择声明的下一次 CPU burst 长度最短的就绪任务。更短的新任务等待下一个调度点。显式让出后任务仍按该 burst 的声明长度重新参与选择，因此可能再次选中自身 | 长度相同按本次入队序号先后选择 |

比较时为受控任务预先给出固定工作量，例如同一计算函数的固定循环次数，并为 SJF 提供对应的声明 burst 长度。CPU 服务量通过实际运行片段或统一 tick 口径测量，声明值只用作选择键。固定输入、计算函数、到达序列和采样方式，安排同到达、不同到达及长短混合场景。记录首次就绪、首次运行、最终完成以及每次入队和出队时刻。响应时间为首次运行减首次就绪，周转时间是完成减首次就绪，等待时间为各段就绪排队时间之和，阻塞时间单独计。现有 `priority.c` 的循环计数可以观察相对进度，但单凭打印结果无法恢复这些时刻或测出等待时间。 [调度接口](../code/kern/schedule/sched.h#L17) · [现有工作负载](../code/user/priority.c#L24)

## 四、理解自测

1. **`PROC_RUNNABLE` 就表示已经在 RR 队列里吗？** 该状态也包含正在运行的进程。普通进程在被选中后先出队再运行，此时 `rq=NULL`。idle 即使可运行也始终在队列外。
2. **为什么先 `pick_next` 再 `dequeue`？** 策略返回候选，框架检查可运行状态并调用对应的摘除接口。这样选取规则和归属、计数更新各有明确的调用时机。
3. **为什么 `wakeup_proc()` 跳过把当前进程入队？** 当前执行流仍占有 CPU。如果它需要重新竞争，应该在 `schedule()` 中按该策略入队，避免先出现在执行现场和就绪队列两处。
4. **用户进程耗完时间片后，会在哪个位置切换？** `RR_proc_tick()` 先提出请求，用户来源的 `trap()` 尾部检查标志，`schedule()` 才有机会选中另一个进程。只有它自己可运行时，可以重新选中自己。
5. **为什么余额为 2 的进程再次入队后仍是 2？** 目前 RR 保留合法余额。主动让出或阻塞后的恢复只继续使用此前未耗尽的额度，余额无效或耗尽时才补满。
6. **本地关中断后为什么还无法支持两个 hart 同时调度？** 它只阻止本 hart 的中断打断临界区。另一个 hart 仍能读写同一队列和进程状态，因此需要明确的队列所有权、跨核同步和互斥。

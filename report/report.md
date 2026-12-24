# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
| --- | --- |
| **实验名称** | Lab6 进程调度 |
| **小组成员** | 李华濂（2412351）、肖子昂（2412181）、杨昊冉（2312115） |
| **完成日期** | 2026-12-24 |

### 小组分工

| 成员 | 负责的练习或模块 | 报告分工 |
| --- | --- | --- |
| 李华濂（2412351） | 前序迁移、模块一、RR、评分集成和 Challenge 1 | 前序迁移、模块一与二、Challenge 1、联合评分与报告整合 |
| 肖子昂（2412181） | 模块三 Stride 算法实现 | Stride 实现、提示词与算法分析 |
| 杨昊冉（2312115） | 模块三独立验证与联合回归 | Stride 边界测试、优先级比例和联调结果 |

[实验题目](题目.txt) · [实验分工](实验六1加2分工.md)

---

## 一、实验目的

1. 理解从进程唤醒、定时器节拍到上下文切换的完整路径，说明运行中的进程与就绪队列成员的区别。
2. 掌握 uCore 的调度类接口，实现默认 Round Robin（RR）调度，处理队列、时间片和 idle 边界。
3. 实现并验收基于斜堆的 Stride，理解虚拟服务量与按优先级分配时间片的关系。
4. 使用独立断言和 QEMU 验证实现，定量比较 RR、Stride、FCFS 和 SJF 的表现。

---

## 二、实验环境

| 项目 | 实际环境 |
| --- | --- |
| 开发环境 | VS Code、已有 Conda 环境 `os2026` |
| 编译与链接 | GNU Make 4.3、RISC-V GCC 13.2.0、GNU ld 2.42，`rv64gc/lp64d` |
| 模拟器 | QEMU 8.2.2，virt、单 hart、128 MiB、默认 OpenSBI |
| 调试器 | GDB Multiarch 15.1，目标架构 `riscv:rv64` |

| 成员 | AI 编程工具 | 底层模型 | 备注 |
| --- | --- | --- | --- |
| 李华濂（2412351） | Codex | GPT-6.2 | 前序迁移、RR、Challenge 1 与实验验证 |
| 肖子昂（2412181） | Codex | GPT-6.2 | Stride 实现、算法推导与边界测试 |
| 杨昊冉（2312115） | Codex | GPT-6.2 | Stride 参考模型、边界测试与 QEMU 验证 |

[工具版本记录](evidence/2026-12-12-rr-handoff/run-02/toolchain.log) · [实际提示词记录](prompt.md)

---

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

Lab5 已能装载用户程序并完成创建、退出和回收。Lab6 在此基础上把进程状态管理、重新调度的时机与具体选择策略分开。硬件定时器保证内核周期性得到控制权，调度类负责处理时钟节拍，通用框架在安全位置处理重调度请求并切换上下文。RR、FCFS 和 SJF 用链表维护就绪进程，Stride 使用斜堆。四种策略通过同一接口接入框架。

### 3.2 功能的逐步实现

1. 先按 Lab6 源码中的旧实验标记迁回内存、Trap、系统调用和进程生命周期基础，确保内核可启动、用户程序可退出并回收。
2. 初始化 PCB 的调度字段，先在启动时绑定策略，再创建会进入就绪队列的进程。定时器统一通过调度类接收节拍。
3. 实现 RR 的五个回调，让已完成的通用框架按定义进行入队、选择、出队和时间片轮转。
4. 验证 RR 的启动、队列边界与真实切换，再接入 Stride，核对斜堆、回绕比较和优先级份额。
5. 将 FCFS 和 SJF 接入同一个策略入口，使用相同负载比较四种策略，并回归原评分。

---

## 四、实验内容与实现

### 前序依赖迁移与启动适配

**负责人**　李华濂（2412351）

#### 模块功能描述

按 Lab6 的占位和接口迁回 Lab2 至 Lab5 的必要能力。物理页部分补回 `page_init()` 和 Best-Fit，恢复 SLOB 空页回收。虚拟内存部分补回 `get_pte()` 的页表分配路径、`page_insert()`、`page_remove()`、`copy_range()` 和 `dup_mmap()` 等基础操作。进程部分接回 `switch_to()`、`proc_run()`、`do_fork()`、`do_execve()`、`do_exit()`、`do_wait()` 等生命周期函数，连通用户库和内核系统调用分发。保留 Lab6 的计时和设置优先级接口，普通 fork 采用前序必做的直接复制路径。

Trap 迁移保留了栈切换和现场恢复。U 态 Trap 通过 `sscratch` 取得内核栈，S 态 Trap 继续使用原内核栈。保存的 trapframe 提供 `sstatus.SPP` 和 `sepc`，异常返回路径恢复现场后执行 `sret`。旧实验代码来源及贡献者学号保留在相关源码。 [迁移差异](evidence/2026-12-11-rr/source-diff.log) · [Trap 汇编](../code/kern/trap/trapentry.S#L68) · [进程生命周期入口](../code/kern/process/proc.c#L627)

#### 最终提示词

本节和模块一共用下方的[实现提示词原文](#实现提示词原文)。实施前的只读复核、实现后的框架分析和独立检查请求均按顺序保存在 [实际提示词记录](prompt.md)。

#### 实现迭代过程

迁移后用正常启动复核工具与内核的边界。原包的 `-device loader` 在本机 QEMU 8.2.2 上可装入镜像，OpenSBI 打印的下一阶段入口却为 `0x0`。正常运行和调试目标改用 `-kernel` 后，入口为 `0x80200000`，内核可以启动。`idt_init()` 放在 PMM 探测之前，GDB 调试目标连接运行镜像对应的本地端口。

Sv39 的非叶页表项采用仅有有效标志和页号的编码。还原原包非叶项设置 `PTE_U` 的版本时，旧内置断言能通过，但机器随后在写入探测地址时报告异常 15。因此迁移时同步修正 `check_pgdir()` 的非叶项断言，保留叶项权限检查。原包评分、测试文件及判据均保留。 [启动对照](evidence/2026-12-11-rr/README.md) · [原编码异常日志](evidence/2026-12-11-rr/legacy-pte-qemu.log)

### 功能模块一　调度器框架准备、代码更新与理解

**负责人**　李华濂（2412351）

#### 模块功能描述

**需要实现或修改的函数**

```c
static struct proc_struct *alloc_proc(void);
void interrupt_handler(struct trapframe *tf);
void sched_init(void);
void wakeup_proc(struct proc_struct *proc);
void schedule(void);
void sched_class_proc_tick(struct proc_struct *proc);
```

**功能说明**

`alloc_proc()` 保留旧 PCB 字段初始化，令 `rq=NULL`，初始化自环的 `run_link` 与空斜堆节点，设置 `time_slice=0`、`lab6_stride=0`、`lab6_priority=1`。进程在地址空间、内核栈和上下文准备完毕后由唤醒路径首次入队。时钟中断每次重装下一次事件、递增 `ticks`，在 `current` 有效时调用 `sched_class_proc_tick(current)`。idle 的节拍只设置自身的重调度标志。 [PCB 初始化](../code/kern/process/proc.c#L92) · [时钟分支](../code/kern/trap/trap.c#L100) · [时钟转发](../code/kern/schedule/sched.c#L37)

#### 最终提示词

本模块的提示词明确了 PCB 初始值、首次入队的时机、时钟节拍的接收者，以及由公共调度路径消费重调度标志的约束。 [实现提示词原文](#实现提示词原文)

#### 实现迭代过程

定时实验覆盖 `current` 为空、idle、普通内核线程和用户进程四种情况，记录了重调度标志、实际切换点及返回后的 SIE。两轮检查均通过。 [测试条件](evidence/2026-12-12-rr-handoff/预期.md) · [实测结果](evidence/2026-12-12-rr-handoff/run-02/result.json)

#### 六项理解题

1. **调度类结构。** `init` 在绑定后初始化队列。进程被唤醒或仍可运行的当前进程重新排队时调用 `enqueue`。`pick_next` 选择候选或返回 `NULL`，框架再调用 `dequeue` 摘除候选。`proc_tick` 处理正在运行的普通进程收到的节拍。函数指针让共用框架通过同一接口调用不同策略。`name` 用于日志和测试识别。 [调度类定义](../code/kern/schedule/sched.h#L17)
2. **运行队列。** Lab5 没有同名 `run_queue`，其全局 `proc_list` 用于登记进程，调度时按状态过滤。Lab6 仍保留登记链，另设就绪队列。RR 使用 `run_list` 和 PCB 的 `run_link` 维护先后顺序。斜堆根 `lab6_run_pool` 和 PCB 的同名堆节点为按键选择候选提供结构。每次由当前策略维护其所用的队列结构及 `proc_num`。 [Lab5 调度代码](https://github.com/hualian0927/os2026/blob/eb81765404c6c6c1309a9a214c0c37a266b6f40e/code/kern/schedule/sched.c#L29) · [Lab6 队列定义](../code/kern/schedule/sched.h#L40)
3. **公共函数。** `sched_init()` 绑定策略和静态队列后调用 `init`。`wakeup_proc()` 修改进程状态并通过当前策略入队。`schedule()` 在本地关中断区清当前标志，对仍可运行且非 idle 的当前进程重新入队，通过策略选取并摘除进程，空队列选 idle。目标变化时才通过 `proc_run()` 调整地址空间与内核上下文。选择完成后运行进程的 `rq` 为空，恢复原调用者时按进入之前的值恢复 SIE。 [调度框架](../code/kern/schedule/sched.c#L49) · [进程切换](../code/kern/process/proc.c#L356)
4. **启动与默认绑定。** `kern_entry` 建好启动映射及内核栈后进入 `kern_init()`。安装 Trap 向量并完成 PMM、PIC、VMM 初始化后，`sched_init()` 绑定 `default_sched_class` 指向 RR。然后 `proc_init()` 创建 idle 和 init，最后启用时钟、中断并进入 idle 循环。init 创建时已经需要入队，因此调度类必须先完成初始化。 [启动入口](../code/kern/init/entry.S#L6) · [初始化次序](../code/kern/init/init.c#L19)
5. **完整调度流程。** 见下图。普通内核来源的定时中断返回原执行流。用户来源的 Trap 在派发结束后检查退出与重调度请求。idle 循环和等待、退出等路径还有显式调度点。 [Trap 尾部](../code/kern/trap/trap.c#L172)
6. **切换策略。** 新策略提供单独的 `sched_class` 实例和五个回调，编译参数 `SCHED` 选择构建出的类，由 `sched_init()` 在启动时绑定。现有框架继续维护状态、调度时机和上下文切换。在线切换还需迁移已有成员和状态。 [策略声明](../code/kern/schedule/default_sched.h#L4) · [默认绑定](../code/kern/schedule/sched.c#L51)

```mermaid
flowchart TD
    A["定时器触发 Trap"] --> B["重装下一次事件，ticks 加一"]
    B --> C{"current 有效？"}
    C -->|否| H["完成 Trap 分派"]
    C -->|是| D{"当前是 idle？"}
    D -->|是| E["置 idle.need_resched"]
    D -->|否| F["调用 proc_tick，耗尽余额时置 need_resched"]
    E --> H
    F --> H
    H --> I{"用户来源且有重调度请求？"}
    I -->|是| J["schedule 清除调度标志<br/>仍可运行的普通进程重新入队"]
    I -->|否| K["恢复现场<br/>内核中的请求可留到显式调度点"]
    L["idle 循环、阻塞或退出的显式调度"] --> J
    J --> M{"pick_next 有候选？"}
    M -->|有| N["dequeue 摘除候选"]
    M -->|无| O["选择 idleproc"]
    N --> P["必要时切换地址空间与内核上下文"]
    O --> P
```

用户来源且带 `PF_EXITING` 的进程优先进入退出路径。被切走的进程保留自己的 Trap 现场，再次获得 CPU 后继续从原上下文恢复，随后由 `sret` 返回。

### 功能模块二　Round Robin 调度算法

**负责人**　李华濂（2412351）

#### 模块功能描述

**需要实现或修改的函数**

```c
static void RR_init(struct run_queue *rq);
static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *RR_pick_next(struct run_queue *rq);
static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc);
```

**功能说明**

| 回调 | 具体实现和边界 |
| --- | --- |
| `RR_init` | 使哨兵自环，计数清零，斜堆根置空，时间片上限设为 5 tick |
| `RR_enqueue` | 通过 `list_add_before` 插至哨兵之前，也就是队尾，设置归属并增加计数。过滤 idle，同队列重复入队保持原顺序，非正或超上限余额补满，其余余额保留 |
| `RR_dequeue` | 校验归属、节点和计数，`list_del_init` 摘除后重置节点为自环，清除 `proc->rq` 并减少计数 |
| `RR_pick_next` | 空队列返回 `NULL`，非空时由 `list_next` 和 `le2proc` 找到队首 PCB，摘除由框架调用 `dequeue` 完成 |
| `RR_proc_tick` | 扣减正余额，耗尽后归零并设置 `need_resched`，由合法调度点处理请求 |

`default_sched_class` 将五个回调注册为 `RR_scheduler`。空队列由框架选择 idle。只有一个普通进程可运行时，它可以被重新选中并继续运行，此时无需切换内核上下文。 [RR 实现](../code/kern/schedule/default_sched.c#L9) · [链表原语](../code/libs/list.h#L37)

#### 最终提示词

##### 实现提示词原文

提示词要求按 `sched_class` 实现 RR 的五个回调，明确 `rq`、`run_link` 和 `proc_num` 的更新顺序，并覆盖时间片耗尽、重复入队、空队列和 idle。完整原文见提示词记录第 2 条。 [实际提示词记录](prompt.md)

#### 实现迭代过程

QEMU 中的 `hello`、`yield`、`spin` 和 `forktest` 均完成并通过资源回收检查。`spin` 的子进程持续执行空循环，仍被 RR 抢占，父进程随后恢复执行并回收子进程。独立镜像运行原包 RR 断言，验证了重复入队、无效时间片、队列归属、idle、SIE 和定时抢占。普通内核线程收到定时中断后，实际切换发生在显式调度点。 [QEMU 运行记录](evidence/2026-12-11-rr/runtime-summary.json) · [原包 RR 断言与实测](evidence/2026-12-12-rr-handoff/run-02/rr_a_workload-qemu.log)

#### 同名函数、算法取舍与拓展思考

Lab5 和 Lab6 均提供 `schedule()`。Lab5 从当前节点之后扫描 `proc_list`，按 PCB 状态找可运行对象，最坏遍历所有登记进程。Lab6 通过策略回调选择并摘除就绪进程，RR 的尾插、取首和已知节点摘除均为常数时间。沿用旧扫描策略会跳过已建立的队列顺序和摘除规则，运行中的 PCB 可能仍被计为就绪成员。 [Lab5 schedule](https://github.com/hualian0927/os2026/blob/eb81765404c6c6c1309a9a214c0c37a266b6f40e/code/kern/schedule/sched.c#L29) · [Lab6 schedule](../code/kern/schedule/sched.c#L90)

RR 让持续就绪的同类任务轮流获得 CPU 机会，且能防止用户态纯计算任务独占处理器。它按相同时间片处理所有进程，缺少优先级和任务长度信息。短时间片通常改善交互响应，但增加上下文切换、TLB 刷新和缓存扰动。长时间片节省切换成本，排在后面的短任务可能等待更久。当前每片 5 tick，在本次 QEMU 的时钟配置下名义值约 50 ms。真实墙钟的切换延迟还受节拍对齐、处理开销和合法调度点影响。 [时钟驱动](../code/kern/driver/clock.c#L28)

若让 AI 生成优先级 RR，应明确优先级范围和排序方向、每级 FIFO、同优先级轮转、跨级抢占触发点、动态调级、剩余时间片和饥饿约束，并用同级、跨级和长期负载分别验收。当前实现面向单 hart，共用的 `current`、`idleproc` 和运行队列只受本地关中断保护。多核提示词还需指定每 hart 状态、队列锁及锁序、所有权、迁移与负载均衡、远程重调度 IPI、TLB 同步，防止同一 PCB 被同时选中执行。详细的扩展提示词和边界见 [模块一理解题与 RR 审查](模块一理解题与RR审查.md)。

### 功能模块三　Stride Scheduling 调度算法

**负责人**　肖子昂（2412181）、杨昊冉（2312115）

#### 模块功能描述

**需要实现或修改的函数**

```c
static int proc_stride_comp_f(void *a, void *b);
static void stride_init(struct run_queue *rq);
static void stride_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void stride_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *stride_pick_next(struct run_queue *rq);
static void stride_proc_tick(struct run_queue *rq, struct proc_struct *proc);
```

**功能说明**

肖子昂实现上述函数和 `stride_sched_class`。使用已有斜堆维护就绪集合，进程归属、节点状态和 `proc_num` 同步更新。选择回调先累计 pass，再由通用框架立即摘除被选进程，保持堆中其他节点顺序不受影响。

使用 `BIG_STRIDE=2^31-1`，以无符号半区间序列比较处理 32 位回绕。新建零 stride 进程从堆当前虚拟时间起步；已经运行过的进程即使 stride 自然回绕为零也保留其累计值。优先级零按1处理，pass至少为1，时间片耗尽只设置 `need_resched`，不在调度策略回调中直接切换。算法前置条件、优先级比例推导和限制见[模块三实现说明](模块三Stride实现说明.md)。

#### 最终提示词

Stride 实现规格要求使用已有斜堆取最小 stride，明确半区间比较的前置条件，并同步维护堆节点、`rq`、计数和时间片。测试覆盖空堆、重复入队、回绕、优先级边界和长期份额。 [Stride 实现规格全文](模块三Stride实现说明.md#本次实现提示词规格)

#### 实现迭代过程

本地独立 harness 首轮发现回绕比较方向写反，针对 `a=0xfffffff0`、`b=0x10` 增加反向断言并修正；随后加入同节点比较、重复入队与 Sanitizer 检查。最终生产 Stride 源码、实际 skew heap 和未修改的原 `tools/test_lab6.c` Stride 断言在 `-O0/-O2` 下均通过主机 ASan/UBSan 测试。测试 shim 只处理 host 与 RISC-V/框架头的差异，未替代 Stride 算法。 [检查脚本](tests/stride/run.py) · [测试源码](tests/stride/check.c) · [日志](evidence/2026-12-19-stride/host-check.log)

Stride 的测试通过了独立参考模型对拍与 QEMU 运行。使用 `SCHED=stride` 执行 `make grade` 得到 60/60。 [模型与 QEMU 实测](模块三独立验收说明.md) · [Stride 评分日志](evidence/2026-12-24-challenge1/grade-stride.log)

#### 优先级比例证明与实验

令持续就绪进程 i 的权重为 `w_i`，每获得一个等长时间片，stride 增加约 `BIG_STRIDE/w_i`。调度器总选最小 stride，因此一段长运行中，各进程累计虚拟服务量的偏差至多约一个最大 pass。由 `n_i*BIG_STRIDE/w_i ≈ n_j*BIG_STRIDE/w_j` 得 `n_i/n_j ≈ w_i/w_j`。这解释了运行时间片数与优先级成比例。

主机参考模型让优先级1和3的两个进程竞争80,000次选择，分别断言低权重获得19,000–21,000次，高权重获得59,000–61,000次；同时检查 stride 跨 `UINT32_MAX` 的选择顺序、空队列、任意摘除、零/超大权重及 tick 边界。该实验验证算法逻辑和比例趋势，不测量 QEMU 的真实抢占或墙钟公平性。

最终 QEMU 使用 `SCHED=stride` 运行原 `priority.c`，五个子进程均退出，内存回收检查通过。工作量随优先级单调增大，归一化到优先级 1 后约为 `1 : 1.71 : 2.08 : 2.93 : 3.49`。`acc` 是固定计算循环的进度。有限时间、子进程依次创建以及父进程在启动阶段参与调度都会影响这一比值。持续就绪与等长时间片条件下的长期比例由上面的参考模型检验。 [最终 QEMU 原始输出](evidence/2026-12-24-final/lab6-final-stride.log) · [独立份额分析](模块三独立验收说明.md#二独立宿主机测试不复用-checkc-的断言)

| 优先级 | PID | `acc` | 子进程退出时间（ms） |
| ---: | ---: | ---: | ---: |
| 1 | 3 | 436000 | 2020 |
| 2 | 4 | 744000 | 2020 |
| 3 | 5 | 908000 | 2010 |
| 4 | 6 | 1276000 | 2010 |
| 5 | 7 | 1520000 | 2010 |

### Challenge 1　其他基本调度算法

**负责人**　李华濂（2412351）

#### 模块功能描述

FCFS 和 SJF 复用 `sched_class` 的五个回调以及双向链表、`rq` 和 `proc_num`。两种算法都在队首选出进程，由框架负责摘除，队列为空时选择 idle。FCFS 尾插，入队和选择均为 O(1)。SJF 入队时扫描到第一个更长的任务并插在它前面，入队为 O(n)，选择为 O(1)。相同长度按入队先后排列。两种策略的时钟回调都保留现有重调度标志，任务会运行到阻塞、退出或主动让出。 [算法实现](../code/kern/schedule/nonpreemptive_sched.c) · [统一入口](../code/kern/schedule/sched.c#L52)

SJF 读取 PCB 的 `sjf_burst_hint`。受控工作负载事先声明 CPU 工作量，测试控制器在任务首次放行和阻塞唤醒前写入下一段长度，主动让出时写入该段的剩余长度。普通进程提示初值为 0，使用 5 tick 作为估计。提示在任务入队前写入，队列内的排序键保持稳定。

#### 最终提示词

第 6 条提示词明确了两种策略的抢占规则、同键顺序和 burst 长度来源，也要求四种策略使用同一工作负载比较响应、等待、周转和切换次数。 [实际提示词](prompt.md) · [测试规格和复验命令](tests/challenge1/README.md)

#### 实现迭代过程

第一次构建缺少调度器配置头，因为将依赖挂到了 `obj/kernel/` 下的目标，实际 `sched.c` 对应 `obj/kern/schedule/`。改为匹配 Makefile 的实际对象路径后，在同一构建目录依次切换 `rr → fcfs → sjf → stride → rr`，每次 ELF 符号均与所选调度类一致。 [失败日志](evidence/2026-12-24-challenge1/initial-config-build.log) · [配置依赖](../code/Makefile#L176)

#### 定量实验

每种策略在同时到达、错峰到达、长短混合、阻塞唤醒四个场景各启动三次 QEMU，每次运行四个真实 fork 子进程，共 48 次启动和 192 个进程生命周期。各策略的释放 tick、计算循环、任务优先级和单 hart 虚拟时钟相同。运行期记录到达、入队、出队、切换、阻塞、唤醒与退出，资源回收后批量输出。 [测量环境](evidence/2026-12-24-challenge1/environment.json) · [负载定义](tests/challenge1/workloads.h)

响应时间是到达至首次切入，等待时间累加就绪队列驻留时间，周转时间是到达至进入退出路径。切换数统计首次到达至最后一个工作进程进入退出路径期间不同 PID 之间的实际切换，含控制进程和 idle。时间单位为 QEMU 虚拟毫秒，表中取每组运行的均值。 [原始串口日志](evidence/2026-12-24-challenge1) · [分析脚本](tests/challenge1/analyze.py) · [逐任务数据](evidence/2026-12-24-challenge1/per_task.csv) · [汇总 CSV](evidence/2026-12-24-challenge1/summary.csv)

| 场景 | 策略 | 平均响应（ms） | 平均等待（ms） | 平均周转（ms） | 切换次数 |
| --- | --- | ---: | ---: | ---: | ---: |
| 同时到达 | FCFS | 65.78 | 65.78 | 105.80 | 4 |
| 同时到达 | RR | 57.88 | 83.26 | 123.28 | 5 |
| 同时到达 | Stride | 57.88 | 83.26 | 123.29 | 7 |
| 同时到达 | SJF | 45.76 | 45.76 | 85.78 | 5 |
| 错峰到达 | FCFS | 45.78 | 45.78 | 83.31 | 4 |
| 错峰到达 | RR | 30.51 | 43.26 | 80.78 | 5 |
| 错峰到达 | Stride | 22.88 | 40.76 | 78.28 | 7 |
| 错峰到达 | SJF | 43.28 | 43.28 | 80.81 | 4 |
| 长短混合 | FCFS | 100.80 | 100.80 | 145.82 | 4 |
| 长短混合 | RR | 47.88 | 63.25 | 108.28 | 7 |
| 长短混合 | Stride | 47.88 | 63.26 | 108.28 | 7 |
| 长短混合 | SJF | 23.25 | 23.25 | 68.27 | 5 |
| 阻塞唤醒 | FCFS | 27.53 | 47.92 | 222.91 | 12 |
| 阻塞唤醒 | RR | 27.53 | 50.42 | 225.41 | 14 |
| 阻塞唤醒 | Stride | 27.53 | 55.42 | 230.41 | 15 |
| 阻塞唤醒 | SJF | 15.02 | 22.65 | 197.65 | 13 |

长短混合时，FCFS 先运行 12 单位的长任务，后面的短任务要等待它完成。SJF 优先执行已就绪的短任务，平均等待从 FCFS 的 100.80 ms 降至 23.25 ms。错峰时长任务先获得 CPU，非抢占 SJF 要等它结束或让出，RR 和 Stride 的时间片能更早给迟到的任务运行机会。FCFS 适合长度接近、希望减少切换的任务。SJF 适合有可靠长度信息且重视平均等待的批处理，短任务持续进入时长任务可能长期等待。RR 适合按时间片反复提供运行机会，Stride 可以按权重分配 CPU，本轮使用相同优先级，权重份额由模块三的测试单独验证。这里的时长和切换次数对应指定的单 hart 虚拟时钟与工作负载。 [每轮统计](evidence/2026-12-24-challenge1/per_run.csv)

真实阻塞场景观测到切入 idle、定时唤醒和主动让出。分析器确认 FCFS/SJF 的正常进程切换对应退出、阻塞或主动让出。回调测试覆盖空队列、idle、重复入队、未知长度、等长 FIFO 及出队归属。全部 48 次运行的空闲页恢复到 31509，进程数恢复到 2。 [阻塞实测日志](evidence/2026-12-24-challenge1/sjf-blocking-1.log)

---

## 五、测试与验证

### 5.1 复验命令

在包含 `code/` 和 `report/` 的 Lab6 目录运行。进入 QEMU 后，按 `Ctrl+A`、松开后按 `X` 退出。

```bash
conda activate os2026
make -C code -j4 build-hello
make -C code qemu
make -C code -j4 SCHED=stride build-priority
make -C code SCHED=stride qemu
make -C code grade
for policy in stride fcfs sjf; do
  make -C code SCHED="$policy" grade || break
done

python3 report/tests/stride/run.py
python3 report/tests/stride_accept/run.py
LAB6_REPORT_RUN=$(mktemp -d /tmp/lab6-report-run.XXXXXX)
python3 report/tests/challenge1/run.py --output "$LAB6_REPORT_RUN/data"
```

[RR 实测数据](evidence/2026-12-12-rr-handoff/run-02/result.json) · [Challenge 1 实验脚本](tests/challenge1/README.md)

### 5.2 实际输出与现象

| 场景 | 实测结果 |
| --- | --- |
| 正常构建与 QEMU 启动 | `build-hello` 通过，PMM、页表、VMM 自检成功，输出 `hello pass.` 和 `init check memory pass.` |
| PCB 和 RR 队列 | 实际观测 8 个新 PCB。原包 RR 断言输出 `[Test RR Scheduler] PASS`，额外边界检查通过 |
| 定时器与调度点 | 空 `current` 的两次真实定时中断均计数，调度转发为 0。idle 的节拍置标志。普通内核线程耗尽余额后仍在原上下文，随后在显式调度点切换 |
| SIE 和上下文切换 | 两个内核线程按 `A0 → B0 → A1 → B1` 运行，从切换恢复后 SIE 初值 0 和 1 各自保持 |
| 用户态 RR 与回收 | 四个用户进程按 `4 → 5 → 6 → 7 → 4` 连续轮转两圈，相邻切换间隔 5 tick。最终空闲页数为 31544，进程数为 2，队列为空 |
| Stride 算法主机模型 | 实际生产 Stride C 源码和斜堆在 `-O0/-O2` ASan/UBSan 下通过，覆盖回绕和 1:3 长期份额 |

RR 两圈轮转的切换点为 21、26、31、36 和 41、46、51、56 tick。日志中，这八次切换均有 `RR-TICK`、`RR-SAFE`、`RR-SELECT` 三条连续记录，分别对应标志置位、用户 Trap 尾部及选中后摘除。 [完整实测结果](evidence/2026-12-12-rr-handoff/run-02/result.json) · [串口日志](evidence/2026-12-12-rr-handoff/run-02/rr_a_workload-qemu.log)

### 5.3 测试截图

下图记录 `make -j4 build-hello` 的构建输出，以及 `make qemu` 中 `hello` 的运行与内存回收。 [构建原始输出](evidence/2026-12-12-publish/lab6-build.log) · [QEMU 原始输出](evidence/2026-12-12-publish/lab6-qemu.log)

![实际构建输出](images/lab6-build.png)

![QEMU 启动、hello 和内存回收](images/lab6-qemu.png)

**独立 RR 验收。** 下图来自实际定时抢占的实时输出。日志也包含内核线程、原包 RR 断言和回收结果。 [独立镜像实时日志](evidence/2026-12-12-publish/lab6-rr.log) · [截图与原始输出校验](evidence/2026-12-12-publish/screenshots.json)

![真实用户进程的 RR 调度记录](images/lab6-rr.png)

**Stride 用户程序。** 下图记录 `SCHED=stride` 启动 `priority`、等待子进程及内存回收。 [实时日志](evidence/2026-12-24-final/lab6-final-stride.log)

![Stride 用户态 priority 运行结果](images/lab6-final-stride.png)

### 5.4 完整 `make grade` 结果

使用 RR、Stride、FCFS 和 SJF 分别执行 `make grade`，得分均为 **60/60**。评分包括 RR/Stride 断言、`priority` 进程生命周期和内核初始化检查。 [默认 RR](evidence/2026-12-24-challenge1/grade-rr.log) · [Stride](evidence/2026-12-24-challenge1/grade-stride.log) · [FCFS](evidence/2026-12-24-challenge1/grade-fcfs.log) · [SJF](evidence/2026-12-24-challenge1/grade-sjf.log)

[默认 `make grade` 的实时输出](evidence/2026-12-24-final/lab6-final-grade.log)

![最终 make grade 60 比 60](images/lab6-final-grade.png)

---

## 六、实验总结与收获

### 对操作系统的理解

- **状态与队列是两层信息。** `PROC_RUNNABLE` 同时包含正在执行和等待 CPU 的任务。把运行目标先从就绪队列摘除，能用 `rq`、链表和计数验证实际所有权。
- **中断提供控制权，切换依赖合法入口。** 时钟节拍设置重调度标志，用户 Trap 尾部和显式调度点消费请求。调度器需要保留被切走进程的内核执行位置与现场，之后才能继续原调用。
- **机制与策略可以独立验证。** 状态变更、队列操作的调用时机和 `proc_run()` 属于机制。选择队首、消耗余额和设置标志属于本次 RR 策略。退出回收和定时抢占的观测显示这两部分能协同工作。
- **算法决定不同的等待和切换特性。** FCFS 维护到达顺序，SJF 利用长度信息降低混合负载的平均等待，RR 通过时间片提供响应机会，Stride 则按权重分配调度份额。

**实验之外的 OS 知识点**包括多核负载均衡与迁移、实时调度的时限保证，以及通用系统中的 CPU burst 估计。当前数据来自单 hart、预设工作量和虚拟时钟。

### AI 协作开发的经验

我先把队列归属、计数更新和中断时机写进提示词，再用测试检查生成的代码。定位启动故障时，我查看了 OpenSBI 的入口地址和内核日志。验证调度时，我对照了节拍、用户 Trap 尾部和实际选择记录。Challenge 1 也沿用这种方法，先约定 burst 提示、同键顺序与切换条件，再检查入队、出队和切换事件。 [实际提示词](prompt.md) · [调度实验脚本](tests/challenge1/README.md)

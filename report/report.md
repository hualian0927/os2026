# 操作系统实验报告

## 实验基本信息

| 项目 | 内容 |
| --- | --- |
| **实验名称** | Lab6 进程调度 |
| **小组成员** | 李华濂（2412351）、肖子昂（2412181）、杨昊冉（2312115） |
| **完成日期** |  |
| **成员 A 阶段整理日期** | 2026-12-12 |
| **当前提交范围** | 成员 A 的前序迁移、模块一和 RR 基线；肖子昂的 Stride 算法与主机级独立检查 |

### 小组分工

| 成员 | 负责的练习或模块 | 报告分工 |
| --- | --- | --- |
| 李华濂（2412351） | 前序依赖迁移、模块一、完整 RR 与独立验收，后续负责扩展练习 | 前序迁移、模块一与二、验收和交接 |
| 肖子昂（2412181） | 模块三 Stride 算法实现 | Stride 实现、提示词与算法分析 |
| 杨昊冉（2312115） | 模块三独立验证与联合回归 | Stride 边界测试、优先级比例和联调结果 |

[实验题目](题目.txt) · [实验分工](实验六1加2分工.md) · [成员 A 交接](成员A独立验收与交接.md)

---

## 一、实验目的

1. 理解从进程唤醒、定时器节拍到上下文切换的完整路径，说明运行中的进程与就绪队列成员的区别。
2. 掌握 uCore 的调度类接口，实现默认 Round Robin（RR）调度，处理队列、时间片和 idle 边界。
3. 理解按优先级分配 CPU 时间的目标，并为后续 Stride 策略接入保留统一接口。
4. 通过实际编译、QEMU 运行和独立断言，验证 AI 辅助实现是否符合源码契约。

## 二、实验环境

| 项目 | 实际环境 |
| --- | --- |
| 开发环境 | VS Code、已有 Conda 环境 `os2026` |
| 编译与链接 | GNU Make 4.3、RISC-V GCC 13.2.0、GNU ld 2.42，`rv64gc/lp64d` |
| 模拟器 | QEMU 8.2.2，virt、单 hart、128 MiB、默认 OpenSBI |
| 调试器 | GDB Multiarch 15.1，目标架构 `riscv:rv64` |

| 成员 | AI 编程工具 | 底层模型 | 备注 |
| --- | --- | --- | --- |
| 李华濂（2412351） | Codex（VS Code） | GPT-6 | 源码与题目核对、迁移、RR 实现、独立验收和报告整理 |
| 肖子昂（2412181） | Codex | GPT-6 | 模块三 Stride 代码、推导、边界测试与报告 |
| 杨昊冉（2312115） |  |  |  |

[工具版本记录](evidence/2026-12-12-rr-handoff/run-02/toolchain.log) · [实际提示词记录](prompt.md)

## 三、实验整体逻辑分析

### 3.1 本章节的逻辑主线

Lab5 已能装载用户程序并完成创建、退出和回收。Lab6 在此基础上把进程状态管理、重新调度的时机与具体选择策略分开。硬件定时器保证内核周期性得到控制权，调度类负责根据节拍更新时间片，通用框架在安全位置处理重调度请求并切换上下文。这样，RR 用双向链表实现轮转，将来可以用相同接口接入使用斜堆的策略。

### 3.2 功能的逐步实现

1. 先按 Lab6 源码中的旧实验标记迁回内存、Trap、系统调用和进程生命周期基础，确保内核可启动、用户程序可退出并回收。
2. 初始化 PCB 的调度字段，先在启动时绑定策略，再创建会进入就绪队列的进程。定时器统一通过调度类接收节拍。
3. 实现 RR 的五个回调，让已完成的通用框架按定义进行入队、选择、出队和时间片轮转。
4. 分别用正常镜像和独立 RR 镜像验证启动、队列边界与真实切换，为后续 Stride 联调提供可校验的基线。

## 四、实验内容与实现

### 前序依赖迁移与启动适配

**负责人** 李华濂（2412351）

#### 模块功能描述

按 Lab6 的占位和接口迁回 Lab2 至 Lab5 的必要能力。物理页部分补回 `page_init()` 和 Best-Fit，恢复 SLOB 空页回收。虚拟内存部分补回 `get_pte()` 的页表分配路径、`page_insert()`、`page_remove()`、`copy_range()` 和 `dup_mmap()` 等基础操作。进程部分接回 `switch_to()`、`proc_run()`、`do_fork()`、`do_execve()`、`do_exit()`、`do_wait()` 等生命周期函数，连通用户库和内核系统调用分发。保留 Lab6 的计时和设置优先级接口，普通 fork 采用前序必做的直接复制路径。

Trap 迁移保留了栈切换和现场恢复。U 态 Trap 通过 `sscratch` 取得内核栈，S 态 Trap 继续使用原内核栈。保存的 trapframe 提供 `sstatus.SPP` 和 `sepc`，异常返回路径恢复现场后执行 `sret`。旧实验代码来源及贡献者学号保留在相关源码。 [迁移差异](evidence/2026-12-11-rr/source-diff.log) · [Trap 汇编](../code/kern/trap/trapentry.S#L68) · [进程生命周期入口](../code/kern/process/proc.c#L627)

#### 最终提示词

本节和模块一共用下方的[实现提示词原文](#实现提示词原文)。实施前的只读复核、实现后的框架分析和独立检查请求均按顺序保存在 [实际提示词记录](prompt.md)。

#### 实现迭代过程

迁移后用正常启动复核工具与内核的边界。原包的 `-device loader` 在本机 QEMU 8.2.2 上可装入镜像，OpenSBI 打印的下一阶段入口却为 `0x0`。正常运行和调试目标改用 `-kernel` 后，入口为 `0x80200000`，内核可以启动。`idt_init()` 放在 PMM 探测之前，GDB 调试目标连接运行镜像对应的本地端口。

Sv39 的非叶页表项采用仅有有效标志和页号的编码。还原原包非叶项设置 `PTE_U` 的版本时，旧内置断言能通过，但机器随后在写入探测地址时报告异常 15。因此迁移时同步修正 `check_pgdir()` 的非叶项断言，保留叶项权限检查。原包评分、测试文件及判据均保留。 [启动对照](evidence/2026-12-11-rr/README.md) · [原编码异常日志](evidence/2026-12-11-rr/legacy-pte-qemu.log)

### 功能模块一　调度器框架准备、代码更新与理解

**负责人** 李华濂（2412351）

#### 模块功能描述

```c
static struct proc_struct *alloc_proc(void);
void interrupt_handler(struct trapframe *tf);
void sched_init(void);
void wakeup_proc(struct proc_struct *proc);
void schedule(void);
void sched_class_proc_tick(struct proc_struct *proc);
```

`alloc_proc()` 保留旧 PCB 字段初始化，令 `rq=NULL`，初始化自环的 `run_link` 与空斜堆节点，设置 `time_slice=0`、`lab6_stride=0`、`lab6_priority=1`。进程在地址空间、内核栈和上下文准备完毕后由唤醒路径首次入队。时钟中断每次重装下一次事件、递增 `ticks`，在 `current` 有效时调用 `sched_class_proc_tick(current)`。idle 的节拍只设置自身的重调度标志。 [PCB 初始化](../code/kern/process/proc.c#L92) · [时钟分支](../code/kern/trap/trap.c#L100) · [时钟转发](../code/kern/schedule/sched.c#L37)

#### 最终提示词与实现迭代

以[实现提示词原文](#实现提示词原文)完成更新，再根据实际源码回答框架问题。独立验收先验证空 `current` 和 idle 的定时转发，再增加普通内核线程和用户进程两条路径，分别观察请求提出、合法切换点和返回后的 SIE。两次独立检查都通过。 [验收预期](evidence/2026-12-12-rr-handoff/预期.md) · [观测记录](成员A独立验收与交接.md)

#### 六项理解题

1. **调度类结构。** `init` 在绑定后初始化队列。进程被唤醒或仍可运行的当前进程重新排队时调用 `enqueue`。`pick_next` 选择候选或返回 `NULL`，框架再调用 `dequeue` 摘除候选。`proc_tick` 处理正在运行的普通进程收到的节拍。函数指针让共用框架通过同一接口调用不同策略。`name` 用于日志和测试识别。 [调度类定义](../code/kern/schedule/sched.h#L17)
2. **运行队列。** Lab5 没有同名 `run_queue`，其全局 `proc_list` 用于登记进程，调度时按状态过滤。Lab6 仍保留登记链，另设就绪队列。RR 使用 `run_list` 和 PCB 的 `run_link` 维护先后顺序。斜堆根 `lab6_run_pool` 和 PCB 的同名堆节点为按键选择候选提供结构。每次由当前策略维护其所用的队列结构及 `proc_num`。 [Lab5 调度代码](https://github.com/hualian0927/os2026/blob/eb81765404c6c6c1309a9a214c0c37a266b6f40e/code/kern/schedule/sched.c#L29) · [Lab6 队列定义](../code/kern/schedule/sched.h#L40)
3. **公共函数。** `sched_init()` 绑定策略和静态队列后调用 `init`。`wakeup_proc()` 修改进程状态并通过当前策略入队。`schedule()` 在本地关中断区清当前标志，对仍可运行且非 idle 的当前进程重新入队，通过策略选取并摘除进程，空队列选 idle。目标变化时才通过 `proc_run()` 调整地址空间与内核上下文。选择完成后运行进程的 `rq` 为空，恢复原调用者时按进入之前的值恢复 SIE。 [调度框架](../code/kern/schedule/sched.c#L49) · [进程切换](../code/kern/process/proc.c#L356)
4. **启动与默认绑定。** `kern_entry` 建好启动映射及内核栈后进入 `kern_init()`。安装 Trap 向量并完成 PMM、PIC、VMM 初始化后，`sched_init()` 绑定 `default_sched_class` 指向 RR。然后 `proc_init()` 创建 idle 和 init，最后启用时钟、中断并进入 idle 循环。init 创建时已经需要入队，因此调度类必须先完成初始化。 [启动入口](../code/kern/init/entry.S#L6) · [初始化次序](../code/kern/init/init.c#L19)
5. **完整调度流程。** 见下图。普通内核来源的定时中断返回原执行流。用户来源的 Trap 在派发结束后检查退出与重调度请求。idle 循环和等待、退出等路径还有显式调度点。 [Trap 尾部](../code/kern/trap/trap.c#L172)
6. **切换策略。** 新策略提供单独的 `sched_class` 实例和五个回调，纳入编译后在 `sched_init()` 绑定已声明的实例。现有框架继续维护状态、调度时机和上下文切换。当前绑定发生在启动阶段，在线切换还需迁移已有成员和状态。 [策略声明](../code/kern/schedule/default_sched.h#L4) · [默认绑定](../code/kern/schedule/sched.c#L51)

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

**负责人** 李华濂（2412351）

#### 模块功能描述

```c
static void RR_init(struct run_queue *rq);
static void RR_enqueue(struct run_queue *rq, struct proc_struct *proc);
static void RR_dequeue(struct run_queue *rq, struct proc_struct *proc);
static struct proc_struct *RR_pick_next(struct run_queue *rq);
static void RR_proc_tick(struct run_queue *rq, struct proc_struct *proc);
```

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

````text
依据原包复核，在Lab6实际工程完成本人依赖迁移、必要启动调试适配、模块一以及完整模块二RR；需解压时安全检查并保留原包基线，不覆盖已有工作。保留目标用户进程、Trap、时钟和PCB接口，补alloc_proc全部字段而不提前入队，IRQ_S_TIMER持续重装和计数并向sched_class_proc_tick转发，不写死策略；按sched_class适配迁移schedule，保留中断和队列契约。完整实现RR_init/enqueue/dequeue/pick_next/proc_tick与default_sched_class，正确维护rq/run_link/proc_num、有效时间片、空队列、idle和need_resched，符合原测试要求的RR_scheduler名称及init设置max_time_slice；不修改测试或先补Stride。先说明关键不变量再修改差异，默认保留RR；源码还有未完成Stride对象时采用明确独立构建或测试入口检查实际RR，正式工程不加空算法。给出真实命令、输出、工具适配依据和交接边界，不因链接或评分依赖而宣称整体已通过。
````

#### 实现迭代过程

初次实现后用 QEMU 运行 `hello`、`yield`、`spin` 和 `forktest`。所有程序都到达相应完成标志并通过资源回收检查。`spin` 的子进程持续执行空循环，仍被 RR 抢占，父进程随后恢复执行并回收子进程。在独立镜像里原样编译并执行原包 RR 断言，进一步检查重复入队、无效余额、队列归属、idle、SIE 和真实定时器抢占。独立验收执行了两轮，第二轮补测了普通内核线程在定时中断返回后留到显式调度点才切换的路径。 [早期运行记录](evidence/2026-12-11-rr/runtime-summary.json) · [原包 RR 断言与实测](evidence/2026-12-12-rr-handoff/run-02/rr_a_workload-qemu.log)

#### 同名函数、算法取舍与拓展思考

Lab5 和 Lab6 均提供 `schedule()`。Lab5 从当前节点之后扫描 `proc_list`，按 PCB 状态找可运行对象，最坏遍历所有登记进程。Lab6 通过策略回调选择并摘除就绪进程，RR 的尾插、取首和已知节点摘除均为常数时间。沿用旧扫描策略会跳过已建立的队列顺序和摘除规则，运行中的 PCB 可能仍被计为就绪成员。 [Lab5 schedule](https://github.com/hualian0927/os2026/blob/eb81765404c6c6c1309a9a214c0c37a266b6f40e/code/kern/schedule/sched.c#L29) · [Lab6 schedule](../code/kern/schedule/sched.c#L90)

RR 让持续就绪的同类任务轮流获得 CPU 机会，且能防止用户态纯计算任务独占处理器。它按相同时间片处理所有进程，缺少优先级和任务长度信息。短时间片通常改善交互响应，但增加上下文切换、TLB 刷新和缓存扰动。长时间片节省切换成本，排在后面的短任务可能等待更久。当前每片 5 tick，在本次 QEMU 的时钟配置下名义值约 50 ms。真实墙钟的切换延迟还受节拍对齐、处理开销和合法调度点影响。 [时钟驱动](../code/kern/driver/clock.c#L28)

若让 AI 生成优先级 RR，应明确优先级范围和排序方向、每级 FIFO、同优先级轮转、跨级抢占触发点、动态调级、剩余时间片和饥饿约束，并用同级、跨级和长期负载分别验收。当前实现面向单 hart，共用的 `current`、`idleproc` 和运行队列只受本地关中断保护。多核提示词还需指定每 hart 状态、队列锁及锁序、所有权、迁移与负载均衡、远程重调度 IPI、TLB 同步，防止同一 PCB 被同时选中执行。详细的扩展提示词和边界见 [模块一理解题与 RR 审查](模块一理解题与RR审查.md)。

### 功能模块三　Stride Scheduling 调度算法

**负责人** 肖子昂（2412181）、杨昊冉（2312115）

#### 模块功能描述

肖子昂完成 `default_sched_stride.c` 的比较器、初始化、入队、出队、最小 stride 选择、时间片 tick 和 `stride_sched_class`。使用已有斜堆维护就绪集合，进程归属、节点状态和 `proc_num` 同步更新。选择回调先累计 pass，再由通用框架立即摘除被选进程，保持堆中其他节点顺序不受影响。

使用 `BIG_STRIDE=2^31-1`，以无符号半区间序列比较处理 32 位回绕。新建零 stride 进程从堆当前虚拟时间起步；已经运行过的进程即使 stride 自然回绕为零也保留其累计值。优先级零按1处理，pass至少为1，时间片耗尽只设置 `need_resched`，不在调度策略回调中直接切换。算法前置条件、优先级比例推导和限制见[模块三实现说明](模块三Stride实现说明.md)。

#### 最终提示词

本轮实现规格全文收录于[模块三说明](模块三Stride实现说明.md#本次实现提示词规格)，并明确标注为依据题目和分工整理的规格文本，不冒充历史逐字对话。

#### 实现迭代过程

本地独立 harness 首轮发现回绕比较方向写反，针对 `a=0xfffffff0`、`b=0x10` 增加反向断言并修正；随后加入同节点比较、重复入队与 Sanitizer 检查。最终生产 Stride 源码、实际 skew heap 和未修改的原 `tools/test_lab6.c` Stride 断言在 `-O0/-O2` 下均通过主机 ASan/UBSan 测试。测试 shim 只处理 host 与 RISC-V/框架头的差异，未替代 Stride 算法。 [检查脚本](tests/stride/run.py) · [测试源码](tests/stride/check.c) · [日志](evidence/2026-12-19-stride/host-check.log)

公共 `sched_init()` 保持 RR 默认绑定，由成员 A 按分工负责策略绑定；本轮不直接修改该共享入口。当前主机没有 RISC-V GCC 和 QEMU，因此还没有 RV64 生产对象构建、真实 `priority.c` 份额运行或完整 `make grade` 证据。杨昊冉的独立 Stride 验收和全策略集成仍待完成。

#### 优先级比例证明与实验

令持续就绪进程 i 的权重为 `w_i`，每获得一个等长时间片，stride 增加约 `BIG_STRIDE/w_i`。调度器总选最小 stride，因此一段长运行中，各进程累计虚拟服务量的偏差至多约一个最大 pass。由 `n_i*BIG_STRIDE/w_i ≈ n_j*BIG_STRIDE/w_j` 得 `n_i/n_j ≈ w_i/w_j`。这解释了运行时间片数与优先级成比例。

主机参考模型让优先级1和3的两个进程竞争80,000次选择，分别断言低权重获得19,000–21,000次，高权重获得59,000–61,000次；同时检查 stride 跨 `UINT32_MAX` 的选择顺序、空队列、任意摘除、零/超大权重及 tick 边界。该实验验证算法逻辑和比例趋势，不测量 QEMU 的真实抢占或墙钟公平性。

### Challenge 1　其他基本调度算法

**负责人** 李华濂（2412351）

### Challenge 2　简化 CFS 调度算法

**负责人** 李华濂（2412351）

## 五、测试与验证

### 5.1 复验命令

在 Lab6 分支根目录运行以下命令。代码和报告分别位于 `code/` 和 `report/`。QEMU 退出按 `Ctrl+A`，松开后按 `X`。

```bash
conda activate os2026
make -C code -j4 build-hello
make -C code qemu
python3 report/tests/stride/run.py

LAB6_REPORT_RUN=$(mktemp -d /tmp/lab6-report-run.XXXXXX)
python3 report/evidence/2026-12-12-rr-handoff/verify_rr.py --output "$LAB6_REPORT_RUN/log"
```

独立脚本在临时源码副本中加入观测和工作负载。它链接正式 RR 源码和原包 RR 测试，只调用 RR 检查。单 hart QEMU 的受控时钟用于观测状态转移。 [独立验收脚本](evidence/2026-12-12-rr-handoff/verify_rr.py) · [源码摘要](evidence/2026-12-12-rr-handoff/run-02/source.sha256)

### 5.2 实际输出与现象

| 场景 | 实测结果 |
| --- | --- |
| 正常构建与 QEMU 启动 | `build-hello` 通过，PMM、页表、VMM 自检成功，输出 `hello pass.` 和 `init check memory pass.` |
| PCB 和 RR 队列 | 实际观测 8 个新 PCB。原包 RR 断言输出 `[Test RR Scheduler] PASS`，额外边界检查通过 |
| 定时器与调度点 | 空 `current` 的两次真实定时中断均计数，调度转发为 0。idle 的节拍置标志。普通内核线程耗尽余额后仍在原上下文，随后在显式调度点切换 |
| SIE 和上下文切换 | 两个内核线程按 `A0 → B0 → A1 → B1` 运行，从切换恢复后 SIE 初值 0 和 1 各自保持 |
| 用户态 RR 与回收 | 四个用户进程按 `4 → 5 → 6 → 7 → 4` 连续轮转两圈，相邻切换间隔 5 tick。最终空闲页数为 31544，进程数为 2，队列为空 |
| Stride 算法主机模型 | 实际生产 Stride C 源码和斜堆在 `-O0/-O2` ASan/UBSan 下通过，覆盖回绕和1:3长期份额；不代表 RV64 内核运行 |

最终验收记录的两圈切换点为 21、26、31、36 和 41、46、51、56 tick。日志中，这八次切换均有 `RR-TICK`、`RR-SAFE`、`RR-SELECT` 三条连续记录，分别对应标志置位、用户 Trap 尾部及选中后摘除。构建保留了原包 `testbss.c` 的数组越界警告。 [完整实测结果](evidence/2026-12-12-rr-handoff/run-02/result.json) · [串口日志](evidence/2026-12-12-rr-handoff/run-02/rr_a_workload-qemu.log)

### 5.3 测试截图

**构建与正常运行。** 下图来自本次实时的 `make -j4 build-hello` 与 `make qemu`。 [构建原始输出](evidence/2026-12-12-publish/lab6-build.log) · [QEMU 原始输出](evidence/2026-12-12-publish/lab6-qemu.log)

![实际构建输出](images/lab6-build.png)

![QEMU 启动、hello 和内存回收](images/lab6-qemu.png)

**独立 RR 验收。** 下图来自实际定时抢占的实时输出。日志也包含内核线程、原包 RR 断言和回收结果。 [独立镜像实时日志](evidence/2026-12-12-publish/lab6-rr.log) · [截图与原始输出校验](evidence/2026-12-12-publish/screenshots.json)

![真实用户进程的 RR 调度记录](images/lab6-rr.png)

### 5.4 完整 `make grade` 结果

<!-- Stride 联调后填写正式成绩、原始输出和截图。 -->

Stride 生产回调已实现，但 `sched_init()` 仍由公共绑定维护者保留默认 RR，QEMU/RISC-V 工具链当前不可用。本报告不声称双算法评分或 Stride 用户态比例已经在真实内核通过；集成后补录原始成绩、输出与截图。

## 六、实验总结与收获

### 对操作系统的理解

- **状态与队列是两层信息。** `PROC_RUNNABLE` 同时包含正在执行和等待 CPU 的任务。把运行目标先从就绪队列摘除，能用 `rq`、链表和计数验证实际所有权。
- **中断提供控制权，切换依赖合法入口。** 时钟节拍设置重调度标志，用户 Trap 尾部和显式调度点消费请求。调度器需要保留被切走进程的内核执行位置与现场，之后才能继续原调用。
- **机制与策略可以独立验证。** 状态变更、队列操作的调用时机和 `proc_run()` 属于机制。选择队首、消耗余额和设置标志属于本次 RR 策略。退出回收和定时抢占的观测显示这两部分能协同工作。
- **实验覆盖边界。** 当前仅在单 hart 验证，尚未覆盖多核并发、跨核迁移、实时调度和长期公平性，也没有测量实际系统的尾延迟。

### AI 协作开发的经验

我先用源码确认队列和中断契约，再要求 AI 在题目标记处实现，重点检查队列归属与计数是否随同一操作更新。遇到启动故障时，分别保留原 loader 和当前 `-kernel` 的日志，以 OpenSBI 的入口地址和实际内核输出定位问题。验收时把只读分析、正式源码正常启动和带观测的独立镜像分开。尤其是查看时钟处理前后的现场，再对照用户 Trap 尾部与实际选择记录，才能判断重调度请求是否在正确的位置被处理。所有实测范围和原始提示词均可复查。 [实际提示词](prompt.md) · [独立验收与交接](成员A独立验收与交接.md)

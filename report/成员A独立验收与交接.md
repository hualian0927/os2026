# Lab6 成员 A 独立验收与交接

李华濂（2412351） · 2026-12-12

本轮对默认 RR 基线重新构建并运行两份镜像。未插桩的正式源码镜像通过内存自检、hello 用户启动、退出和回收。独立镜像通过原包 RR 断言、PCB 与运行队列边界检查、真实定时中断、上下文切换与资源回收检查。正式双算法评分待 Stride 集成。 [预先列出的验收条件](evidence/2026-12-12-rr-handoff/预期.md) · [本轮完整结果](evidence/2026-12-12-rr-handoff/run-02/result.json)

## 本轮观测

| 检查项 | 实际结果 |
| --- | --- |
| 正式源码的前序迁移与启动 | `make -j4 build-hello` 成功。QEMU 打印 PMM、页表和 VMM 自检成功，再输出 `hello pass.`、`init check memory pass.` |
| 分配和原包 RR 检查 | 实际 `alloc_proc()` 返回的 8 个 PCB 均通过节点自环、斜堆节点为空、`rq=NULL`、余额 0、stride 0、优先级 1 检查。原包测试输出 `[Test RR Scheduler] PASS` |
| RR 队列边界 | 用真实策略回调验证空队列、尾插、重复入队、中间节点摘除、归属和计数。0、负数、超上限余额恢复到 5，合法余额保留，扣至 0 时设置调度标志 |
| Trap 向量与定时器 | 独立镜像的 `stvec=0xffffffffc0202530`，`sscratch=0`，SIE 关闭，时钟注册后 STIE 打开。受控放行前轮询到实际 STIP。正式启动路径打开 SIE 前也验证了向量、时钟和已入队的 init |
| 空 current 和 idle | 空 current 时连续收到 2 次定时中断，转发 0 次，第二次来自真实中断处理器重装。idle 的一次中断转发 1 次，只把 `need_resched` 置 1，余额仍为 0，且空队列调度两次均选 PID 0 |
| 内核来源的定时器与 SIE | PID 2 的余额从 1 变 0，`need_resched=1`，已就绪的线程运行次数仍为 0。到显式 `schedule()` 才切换。空队列和真实切换返回分别证实 SIE 初值 0 恢复为 0、初值 1 恢复为 1 |
| 内核线程与用户轮转 | 两个真实内核线程主动让出，执行顺序为 `A0 → B0 → A1 → B1`。用户父进程与三个 fork 子进程连续按 `4 → 5 → 6 → 7 → 4` 轮转两圈 |
| 生命周期与资源回收 | 两个内核线程完成并回收后空闲页仍为 31544。用户进程退出并回收后空闲页仍为 31544、进程数为 2、就绪队列数为 0 |

用户轮转选取连续八次有完整证据的抢占。每次都依次看到 `RR-TICK`（余额 1 变 0，当前进程保持原值）、`RR-SAFE`（用户 Trap 尾部进入合法调度点）、`RR-SELECT`（从队首取候选并已摘除）。四个进程持续就绪期间，八次切换均相隔 5 tick，摘出运行目标后有三个待运行成员。这组数据用于验证顺序和时间片契约。 [正常启动日志](evidence/2026-12-12-rr-handoff/run-02/hello-qemu.log) · [独立镜像原始日志](evidence/2026-12-12-rr-handoff/run-02/rr_a_workload-qemu.log)

| 轮次 | 全局 tick | 实际切换 |
| --- | --- | --- |
| 第一轮 | 21、26、31、36 | 4→5、5→6、6→7、7→4 |
| 第二轮 | 41、46、51、56 | 4→5、5→6、6→7、7→4 |

## 验证方式与范围

测试入口在临时目录复制实际 Lab6 源码，先用未插桩副本构建 hello，再在第二份副本加入观测和两个负载。真实 RR 文件逐字节保留，原包 `tools/test_lab6.c` 原样编译并仅调用其中的 RR 测试。独立 ELF 由链接器移除未引用的 Stride 测试段，`nm` 检查已链接实际 RR 和 RR 测试。QEMU 单 hart，独立镜像使用指令计数控制虚拟时钟。定时器由原 `clock_init()`、`clock_set_next_event()` 和真实 Trap 路径驱动。测试用的 S 态到期场景在一个真实内核线程里预置 1 tick 余额。每次运行保留编译与串口原始输出，结束后只终止该次 QEMU 并移除它的临时副本。 [测试入口](evidence/2026-12-12-rr-handoff/verify_rr.py) · [内核探针](evidence/2026-12-12-rr-handoff/rr_a_probe.c) · [用户负载](evidence/2026-12-12-rr-handoff/rr_a_workload.c) · [最终编译与符号](evidence/2026-12-12-rr-handoff/run-02/rr_a_workload-build.log)

本轮两次执行均通过。第二次增加普通内核线程的定时到期检查，报告以第二次为准。未发现需要修改生产代码的故障。构建记录里仍有原包 `user/testbss.c` 的数组越界编译警告。脚本为失败执行保留原日志和错误栈。本轮没有测量墙钟下的调度延迟或长期公平性。 [首轮结果](evidence/2026-12-12-rr-handoff/run-01/result.json) · [工具链](evidence/2026-12-12-rr-handoff/run-02/toolchain.log)

从 Lab6 根目录复验会将新输出存入独立目录。

```bash
export PATH="/home/lhl/anaconda3/envs/os2026/bin:$PATH"
LAB6_RR_RECHECK_DIR=$(mktemp -d /tmp/lab6-rr-recheck.XXXXXX)
python3 report/evidence/2026-12-12-rr-handoff/verify_rr.py \
  --output "$LAB6_RR_RECHECK_DIR/logs"
```

## 给肖子昂、杨昊冉的基线

接手目录为 [Lab6 工程](../code)。基线使用真实默认 RR，可直接运行 `make -j4 build-hello` 和 `make run-nox-hello`。源码快照包含 113 个文件，SHA-256 清单自身的摘要为 `807377fa418e373d2bbfcbb69b2e4b33636db369dfcff40f8bd0fa6c90035b92`。在接手修改前，可从 Lab6 根目录运行下方命令对照逐文件内容。 [源码 SHA-256 清单](evidence/2026-12-12-rr-handoff/run-02/source.sha256)

```bash
cd code
sha256sum -c ../report/evidence/2026-12-12-rr-handoff/run-02/source.sha256
```

- 肖子昂在模块三占位处实现真实 `stride_sched_class`。接口需保持 `pick_next()` 返回候选，由框架调用 `dequeue()` 完成摘除。就绪进程的堆节点、`proc->rq` 和 `rq->proc_num` 同步，摘除后清归属，空队列返回 `NULL`。idle 由框架兜底，tick 回调通过 `need_resched` 请求调度。 [Stride 占位](../code/kern/schedule/default_sched_stride.c#L8) · [框架调用](../code/kern/schedule/sched.c#L90)
- 杨昊冉独立验证堆的空队列、顺序、优先级比例、计数与归属，以及零优先级、溢出和时间片边界。使用实际 CPU 工作份额和独立参考模型检验 Stride。策略绑定统一在 `sched_init()`，需切换时由成员 A 对接，避免同时编辑公共入口。 [分工文件](实验六1加2分工.md) · [公共绑定](../code/kern/schedule/sched.c#L51)
- 原包测试、评分注入和 Stride 占位均已逐字节校验。最终联调需要正式运行双算法评分并记录结果。`make grade` 会同时挂载 RR 和 Stride，原评分脚本的 loader 参数还需要选用经验证可启动的 QEMU 环境。实验工程正常启动使用的 `-kernel` 与评分脚本里的启动参数分开，上一轮已记录本机 OpenSBI 的启动差异。 [评分注入](../code/tools/inject.py#L165) · [原评分启动参数](../code/tools/grade.sh#L328) · [QEMU 启动差异记录](evidence/2026-12-11-rr/README.md)

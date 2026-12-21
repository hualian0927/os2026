# Lab6 模块三：Stride 调度器实现与验证

负责人：肖子昂（2412181）。实现范围是 `default_sched_stride.c` 内的比较器、初始化、入队、出队、选择、tick 回调和 `stride_sched_class`。未接管杨昊冉负责的独立集成验收，也未修改李华濂维护的 `sched_init()` 公共绑定。

## 实现规格

Stride 为每个就绪进程保存虚拟服务量 `lab6_stride`。每次选中进程后增加 `pass=BIG_STRIDE/priority`，优先级越高，单次增加越小，后续越早再次成为最小值。实现以斜堆保存就绪进程，根节点给出最小 stride，避免每次调度扫描整个队列。

`stride_sched_class` 按原框架要求提供名称 `stride_scheduler` 及五个回调。`pick_next` 返回当前根候选并先增加其 stride；公共 `schedule()` 紧接着调用 `dequeue()`，在候选离开堆期间不会用已变更的键与其他节点比较。之后进程真正执行；下一次被重新入队时会按最新 stride 插回堆。

队列不变量：在队列中的普通进程 `proc->rq == rq`，其斜堆节点恰好属于 `rq->lab6_run_pool`，`proc_num` 计数一致；摘除后将节点重新初始化、清空 rq 并递减计数；队列空当且仅当根为 NULL 且计数为零。idle 不入普通队列，由公共框架在 `pick_next()` 返回 NULL 时选择。重复入队保持幂等，不重复计数。

新建且 stride 为零的进程加入非空队列时，以当前堆根的 stride 初始化，避免新进程总从零开始而长期抢占。进程已经运行过后即使累计 stride 正好发生 32 位回绕到零，也保留该值。零优先级按1处理；极大优先级造成整数除法结果为零时将 pass 保底为1，确保每次选择都有进展。时间片按 `MAX_TIME_SLICE` 补齐；每个 tick 扣减，耗尽后归零并设置 `need_resched`，实际切换仍由公共框架决定时机。

## 溢出比较与优先级比例

设 `half=2^31`，对两个 stride 计算 `d=(uint32_t)(a-b)`。如果 `0<d<half`，说明 a 在模序中落后于 b，因此 a 应排在后面；如果 `d>half`，a 应排在前面。d 为0时按 PID、再按 PCB 地址稳定打破平局。d 恰为 half 时先决条件不成立，实现使用 PID 作确定性回退；合法状态下不应出现该跨度。

取 `BIG_STRIDE=2^31-1`。任何合法优先级对应的单次步长都在 `[1, 2^31-1]`。Stride 调度中，刚被服务的最小项只向前增加不超过最大 pass；新任务从当前最小值加入。因此活跃 stride 窗口小于半个 32 位模数，序列数比较可以区分回绕前后的先后。该正确性依赖单调服务、队列一致和上述步长上界；损坏状态或人为注入相差至少半区间的初值不在保证范围内。

长期运行时，设进程 i 的优先级为 `w_i`，已运行时间片为 `n_i`，其虚拟 stride 约为 `n_i * BIG_STRIDE / w_i`。调度器每次选择最小 stride，使持续就绪进程之间的累计虚拟服务量保持在一个最大 pass 的误差范围内。于是 `n_i / w_i` 长期接近共同值，得到 `n_i:n_j ≈ w_i:w_j`。有限时间和整数除法会产生边界误差；主机模型以1:3优先级运行80,000次选择，检查两组计数分别落在19,000–21,000与59,000–61,000之间。

## 本次实现提示词规格

下文是依据题目和分工整理的完整实现规格，便于复现；它是本次任务的规格文本，不冒充历史对话逐字记录。

```text
只完成肖子昂（2412181）负责的Lab6模块三，在 kern/schedule/default_sched_stride.c 的 lab6 function3 占位处实现比较器、stride_init、stride_enqueue、stride_dequeue、stride_pick_next、stride_proc_tick 和 stride_sched_class。先阅读本分支的 sched.h、proc.h、skew_heap.h、sched.c、默认RR实现、原始 tools/test_lab6.c、priority.c、分工和实验题目。保持原测试、注入器、RR算法和公共调度绑定不变；不要改 sched_init/schedule 或其他成员函数。

实现完整的 Stride 类并命名 stride_scheduler。使用 rq->lab6_run_pool 和 proc->lab6_run_pool 组成的现有斜堆，以最小 stride 为堆根；比较器返回 skew_heap_merge 所需的 -1/0/1，并稳定处理相同键。正确处理 uint32_t 回绕，选取有证明界限的 BIG_STRIDE，使任意合法 pass 小于 2^31，并明确活跃键跨度的前置条件。不能用有符号强转产生未定义或实现相关行为。

stride_init 初始化 run_list、proc_num、MAX_TIME_SLICE 和空堆根。enqueue/dequeue 要同步斜堆节点、proc->rq 和 proc_num，忽略 idle，避免重复入队，摘除后重置节点。新进程合理初始化虚拟时间，已运行进程重新入队时保留累计 stride；不能仅用 stride==0 区分新进程，因为回绕可以得到0。priority=0 时安全视为1；BIG_STRIDE/priority若为0则最少增加1。pick_next 空队列返回NULL，非空返回最小项并增加该进程的pass；结合本框架 schedule 随后立即 dequeue 的调用顺序证明堆序安全。proc_tick按MAX_TIME_SLICE消耗时间，耗尽后置need_resched，不在回调内切换。

遵守idle由框架兜底、运行进程已不在就绪队列中的接口契约。给出真实最小差异，不新增占位后端、不篡改评分条件、不改他人公共绑定。添加只调用实际生产Stride代码和实际skew_heap的独立测试，覆盖空队列、稳定平局、任意节点删除、重复入队、零/大优先级、时间片边界、回绕顺序与长期CPU份额比例；使用独立参考计数或数学预期，不能只重复实现。运行可以获得的编译和测试，区分主机逻辑检查、RV64对象编译、真实QEMU和完整grade的证据范围。报告推导与限制，并指出需要公共调度维护者切换sched_init绑定后才能做用户priority.c的真实Stride运行。
```

## 验证范围

从 Lab6 根目录运行：

```bash
python3 report/tests/stride/run.py
```

脚本在 `-O0/-O2` 下使用 Apple Clang、AddressSanitizer 和 UndefinedBehaviorSanitizer，直接包含生产 `default_sched_stride.c` 和生产 `skew_heap.h`，并调用原 `tools/test_lab6.c` 中未修改的 Stride 评分函数。它还检查空/非空队列、计数及归属、重复入队、摘除后节点复位、回绕顺序、优先级份额和时间片耗尽。测试依赖的硬件 atomic 与内核日志头由临时 shim 替换；仅把框架 `offsetof` 改用编译器 intrinsic，避免教学代码的空指针成员偏移写法触发 UBSan。原测试中的 RR 类只提供非空接口 stub，Stride 测试调用真实生产回调。算法主体和斜堆没有替换。最终输出见[主机检查日志](evidence/2026-12-19-stride/host-check.log)。

本机没有 `riscv64-unknown-elf-gcc/ld` 与 `qemu-system-riscv64`，故本轮未编译 RV64 内核对象、未启动真实用户 `priority` 程序，也未运行完整 `make grade`。本分支 `sched_init()` 仍按分工保留 RR 默认绑定；只有公共绑定负责人在集成时切换到 `stride_sched_class` 后，运行优先级用户程序才会实际经过 Stride。模块三 host 测试 PASS 不表示内核级 Stride 或全套评分通过。

## 接口交接

- 公共绑定维护者在联调时令 `sched_init()` 选择 `stride_sched_class`；不要删除 RR 定义，原评分注入同时检查两种调度类。
- 集成端需在绑定后运行原 `make grade`、`priority` 和生命周期回归，检查用户进程份额、斜堆计数、PID/PCB 生命周期与空闲页恢复。
- 活跃 Stride 差应小于 `2^31`；改变运行进程优先级应在它从就绪堆摘除时更新，不能原地修改堆中元素的比较键。
- 这里的并发契约仍是现有单 hart、本地中断保护框架；不声称支持 SMP 锁、跨核迁移或远程重调度。

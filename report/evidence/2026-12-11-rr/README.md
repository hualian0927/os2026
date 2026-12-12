# Lab6 第 2 轮实现与验证

李华濂（2412351） · 2026-12-11

工程为 [code](../../../code)，原包 [lab6.zip](../../lab6.zip) 和本地初始基线 均已保留。校验了 ZIP 的路径、条目类型、重名和 CRC，并将基线的 113 个文件逐字节与 ZIP 比对。前序函数以 Lab5 的 `eb81765404c6c6c1309a9a214c0c37a266b6f40e` 为来源，按 Lab6 的占位和接口迁移。 [源码差异与原包校验](source-diff.log)

## 构建、启动与调试

本机使用已有 `os2026` 环境中的 GDB 15.1，配合系统 RISC-V GCC 13.2、GNU ld 2.42 和 QEMU 8.2.2。编译显式指定 `rv64gc/lp64d` 以保留 RV64 双精度 ABI，并支持项目汇编使用的 CSR 和 `fence.i`。原 `-device loader` 在该 QEMU 上将镜像装入内存，但 OpenSBI 记录的下一阶段地址为 `0x0`。改用 `-kernel` 后地址为 `0x80200000`。GDB 入口优先找交叉 GDB，再用 `gdb-multiarch`，QEMU 调试端口默认只在本机监听。 [Makefile](../../../code/Makefile) · [旧启动参数输出](legacy-loader-qemu.log) · [当前启动输出](make-debug.log)

```bash
export PATH="/home/lhl/anaconda3/envs/os2026/bin:$PATH"
cd code
make -j4 build-hello
make run-nox-hello
```

调试时先运行 `make -j4 build-hello`，再分别在两个终端的同一目录运行 `make debug` 和 `make gdb`。在 GDB 输入 `hbreak schedule`、`continue` 和 `p sched_class->name` 可验证默认绑定。退出 QEMU 可按 `Ctrl+A`，松开后按 `X`。本次实际使用独立端口运行两个目标，并命中 `schedule()`。 [GDB 完整记录](make-gdb.log)

移植 Sv39 页表时同步调整了内核内置 `check_pgdir()` 的非叶项断言，检查保留位为零，并保留原来的叶项权限检查。在临时副本中还原原包的非叶编码和该断言时，虽然旧自检通过，QEMU 随后在写入探测地址时报告异常 15。原包评分工具、RR/Stride 测试文件和用户测试程序均与原包逐字节相同。 [页表代码](../../../code/kern/mm/pmm.c#L531) · [旧编码探测输出](legacy-pte-qemu.log)

## 实际结果

| 检查 | 实际输出 |
| --- | --- |
| `make -j4 build-hello` | 退出码 0，原包 `testbss.c` 有数组越界编译警告 |
| `make run-nox-hello` 启动 `hello` | `hello pass.` |
| QEMU 启动 `yield` | `yield pass.` |
| QEMU 启动 `spin` | `spin may pass.` |
| QEMU 启动 `forktest` | `forktest pass.` |
| 独立镜像执行原包 RR 断言 | `[Test RR Scheduler] PASS` |
| 独立镜像调试 `spin` 的时钟节拍 | 第 5 个 tick，PID 3 的 `time_slice` 由 1 减到 0，`need_resched` 由 0 变为 1 |

四个用户程序结束后，内核的资源回收检查均输出 `init check memory pass.`。其中 `yield`、`spin` 和 `forktest` 在临时副本各自运行 `make -j4 build-<程序>`，实际工程的镜像保持为 `hello`。 [编译输出](build-hello.log) · [正常入口日志](run-nox-hello.log) · [用户程序日志摘要](runtime-summary.json)

独立 RR 检查在临时副本中把原样的 `tools/test_lab6.c` 加入编译，并只在该副本 `sched_init()` 末尾调用 `test_lab6_rr_scheduler()`。随后执行 `make -j4 build-spin` 并启动 QEMU。链接器 `--gc-sections` 移除了未引用的 Stride 测试，`nm` 检查了最终 ELF 的符号。 [独立编译](rr-only-build.log) · [QEMU 输出](rr-only-qemu.log) · [时钟节拍 GDB 记录](rr-only-gdb.log)

## 交接边界

- `alloc_proc()` 初始化链表和斜堆节点，首次唤醒由框架入队。调度时 `pick_next` 选出候选项，`schedule()` 再调用相应的 `dequeue`。进程运行时已离开就绪队列，空队列回退到 `idleproc`。
- Stride 接入时应维护堆节点、`proc->rq` 和 `rq->proc_num`，保留有效的剩余时间片、在需要时重置时间片，并在时间片耗尽时设置 `need_resched`。公共绑定集中在 `sched_init()`，当前选择 RR。
- 六项理解题与进一步边界检查按指南留在后续轮次。原 `make grade` 同时注入 RR 和 Stride 检查，且其 QEMU 参数仍使用原包的 loader 写法。Stride 联调及全量评分待完成，本轮结果只覆盖已列出的验证。

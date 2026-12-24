# Lab6 Challenge 1 调度验证

正式内核在 `sched_init()` 统一选择策略。命令行的 `SCHED=rr|stride|fcfs|sjf` 更新生成头文件及相关对象，默认 RR。以下命令均从 Lab6 分支根目录或本地 `lab6/` 运行。

```bash
make -C code SCHED=sjf build-hello
make -C code SCHED=sjf qemu

LAB6_CH1_RUN=$(mktemp -d /tmp/lab6-ch1-run.XXXXXX)
python3 report/tests/challenge1/run.py --output "$LAB6_CH1_RUN/data" --repetitions 3
python3 report/tests/challenge1/analyze.py "$LAB6_CH1_RUN/data"
```

`run.py` 需要 GNU Make、RISC-V 交叉工具链、QEMU 和 Python 3.10 以上。可用 `--policy`、`--case` 缩小矩阵。测试在临时源码副本插入探针和测试系统调用，RR、Stride、FCFS 和 SJF 的算法源码逐字节一致。QEMU virt 采用单 hart、128 MiB、10 MHz timebase，`-icount shift=3,align=off,sleep=off` 使用指令计数推进虚拟时间。

## 工作负载

每次四个 fork 用户子进程。控制进程在全部子进程建立后启动释放计时，并通过真实 `waitpid` 回收。子进程在规定的 tick 由测试时钟回调首次放行，阻塞用例使用同一回调定时唤醒。每单位 CPU 工作是 625000 次两指令循环，名义上约 1 tick。所有策略执行相同的循环次数，任务采用相同优先级。SJF 在任务入队前取得已知的 burst 长度提示，0 表示未知并使用 5 tick 的估计。同一任务第二次就绪时，测试会写入新的提示。

| 场景 | 到达偏移（tick） | 第一段 CPU 工作 | 补充 |
| --- | --- | --- | --- |
| simultaneous | 0、0、0、0 | 6、2、4、4 | 检查相同长度保持入队顺序 |
| staggered | 0、2、4、7 | 8、2、3、2 | 短任务在长任务运行途中到达 |
| mixed | 0、0、0、1 | 12、2、1、3 | 同时包含长任务、短任务与迟到任务 |
| blocking | 0、0、2、2 | 4、2、2、1 | 分别睡眠 14、12、11、14 tick 后执行 3、1、4、2 单位。第一个任务在第一段运行 1 单位后主动 yield |

## 原始记录与计算口径

每个 `CH1 EVENT` 包含事件类型、tick、`rdtime`、PID 和附加值。A 为首次到达，E/D 为入队/出队，S 为真实的 `proc_run` 切换入口（两个 PID 不同），F 为进入退出路径，B/W 为阻塞/唤醒，Y 为主动让出。S 记录区分运行中的进程和自选后继续的进程。运行期事件写入内存，退出回收完成才经串口批量输出。

- 响应时间等于首次切入减到达，周转时间等于进入退出路径减到达。
- 等待时间累加同一任务每段 E 到 D 的间隔，睡眠期间单独记录。
- 实际切换数统计首次到达至最后一个工作进程进入退出路径之间的 S，包括 idle 和控制进程。另列至少一端为工作进程的次数。
- `per_task.csv` 是每个任务的时间和指标，`per_run.csv` 是每次运行的四任务均值和切换计数，`summary.csv` 是三次运行的均值。

分析器核对每种策略所收到的工作负载、到达 tick、阻塞唤醒、队列配对、非抢占切换理由和回收计数，并按事件重新检查 FCFS 及 SJF 的选择顺序。测试镜像还直接验证两个策略的空队列、idle 过滤、重复入队、同键顺序、未知长度、出队归属和节拍不强制抢占。 [本次原始日志与结果](../../evidence/2026-12-24-challenge1)

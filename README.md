# os Lab6 进程调度

完成调度框架、RR、Stride 和 Challenge 1 的非抢占 FCFS、SJF。四种策略绑定下的 `make grade` 均为 **60/60**。 [实验报告](report/report.md) · [评分输出](report/evidence/2026-12-24-final/lab6-final-grade.log) · [Challenge 1 结果](report/evidence/2026-12-24-challenge1/summary.csv)

```bash
make -C code grade
make -C code SCHED=sjf build-hello
make -C code SCHED=sjf qemu
```

`SCHED` 可选 `rr`、`stride`、`fcfs`、`sjf`，默认 RR。 [QEMU 调度对照复验](report/tests/challenge1/README.md)

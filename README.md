# uCore Lab6 进程调度

本分支包含已独立验收的成员 A 基线。源码在 `code/`，报告按课程模板整理，已填写前序迁移、调度框架和默认 RR。 [实验报告](report/report.md) · [成员 A 验收与交接](report/成员A独立验收与交接.md)

```bash
conda activate os2026
make -C code -j4 build-hello
make -C code qemu
```

QEMU 中按 `Ctrl+A`，松开后按 `X` 退出。两份独立镜像均已验证，原包 RR 断言通过，真实用户进程轮转及回收详见报告。Stride 与双算法 `make grade` 留待联调，报告中的 Stride 和挑战练习章节预留空白。 [复验命令与结果](report/report.md#五测试与验证) · [源码校验清单](report/evidence/2026-12-12-rr-handoff/run-02/source.sha256)

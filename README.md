# uCore Lab6 进程调度

本分支包含成员 A 的前序迁移、调度框架和默认 RR，以及肖子昂实现的 Stride 调度类。Stride 已通过主机模型 ASan/UBSan 检查；公共默认绑定仍为 RR，真实 Stride 用户运行、杨昊冉的独立验收及完整 grade 待集成。 [实验报告](report/report.md) · [模块三实现说明](report/模块三Stride实现说明.md) · [成员 A 验收与交接](report/成员A独立验收与交接.md)

```bash
conda activate os2026
make -C code -j4 build-hello
make -C code qemu
python3 report/tests/stride/run.py
```

QEMU 中按 `Ctrl+A`，松开后按 `X` 退出。成员 A 的 RR 基线已有两份独立镜像验收；肖子昂 Stride 的生产调度类已完成，并有 `-O0/-O2` 主机 Sanitizer 检查及1:3份额模型。Stride 默认绑定、真实 QEMU 优先级负载、杨昊冉独立验收和双算法 `make grade` 仍待集成。 [复验命令与结果](report/report.md#五测试与验证) · [Stride 检查](report/tests/stride/README.md) · [源码校验清单](report/evidence/2026-12-12-rr-handoff/run-02/source.sha256)

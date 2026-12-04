# uCore Lab5：用户程序

本分支为小组实验五的阶段交付。

- `code/`：目标Lab5源码，已完成必要迁移、双向Trap、模块一分发适配及肖子昂的模块二实现。
- `report/report.md`：李华濂阶段报告及肖子昂模块二报告；模块三四章节待填写。
- `report/prompt.md`：实际记录暂停状态说明，未补造对话。
- `report/images/`：实际截图待补清单。
- `report/tests/`、`report/evidence/`：独立检查入口及原始文本证据。
- [阶段交接](report/成员A阶段交接说明.md)：接口、版本和后续任务。

肖子昂（2412181）已补齐完整模块二，说明见[模块二实现与验证](report/模块二实现与验证说明.md)。主机独立测试覆盖 ELF/exec/wait 和失败回滚；杨昊冉的模块三、四仍待完成。完整内核和grade尚未通过，另有 print_pgdir 缺项及框架页表冲突，详见报告。

```bash
python3 report/tests/module_two/run.py
# 以下历史测试需原 RISC-V GCC/QEMU/os2026 环境
conda activate os2026
python3 report/tests/foundation/run.py
python3 report/tests/module_one/run.py
python3 report/tests/module_one/run.py --timer-only
```

生产构建使用`cd code && make`，当前因未完成模块而链接失败。独立检查只在临时镜像使用明确标注的后端探针，正式源码中没有空后端。

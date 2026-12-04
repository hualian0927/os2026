# Lab5截图索引与待补项

2026-12-04本地新增12张`dual-*.png`，均来自正式hello在匹配QEMU4.1.1环境中的实际双重GDB界面，完整图注、命令和限制见[双重GDB说明](../系统调用双重GDB调试与答辩说明.md)。`dual-09a`为补充的sret分支检查图。原始日志及抓取前缀哈希见`../evidence/2026-12-04-dual-gdb/round-9xjb4jt8/dual-summary.json`。本轮尚未提交Git。

这些双 GDB 图本身不覆盖默认 QEMU 8.2.2 启动或原评分；后两者已单独验证通过（页表非叶项按 Sv39 修复后，默认 8.2.2 正式 `make qemu` 启动、原 `make grade` 130/130，见报告）。以下较早阶段建议图片仍按各自真实范围补充，不用日志绘制图片替代终端截图。

| 建议文件名 | 截取内容 | 限定范围 |
|---|---|---|
| foundation-checks.png | python3 report/tests/foundation/run.py的结果 | 独立基础镜像，不是正式启动 |
| syscall-interface.png | 模块一interface-O2/console.log对应实际终端的断言结果 | 软件构造Trap帧，不是U态ecall |
| user-syscall.png | 模块一真实user-O2检查与USER_SYSCALL_PASS | 实际U态链，do_*为观察探针 |
| timer-before-after.png | 已保留的修复前超时与修复后USER_TIMER_PASS真实运行界面 | 时钟通知修复，不是真实父子切换 |
| formal-qemu.png | 默认环境的make qemu | 页表非叶项 Sv39 修复后默认 8.2.2 已正式启动通过；4.1.1 正式 hello 的双重 GDB 调试图另列于上述文档 |
| formal-grade.png | 原判据make grade的完整结果 | 最终原判据 make grade 已实测 130/130（默认 8.2.2），完整输出见报告 evidence；早期加载适配前 0/130 仅为历史诊断 |

原始console和构建日志在report/evidence中；上表建议的独立命名文件仍未创建，本轮新增的12张dual图已经存在。

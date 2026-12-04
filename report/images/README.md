# 实际截图索引

本次实际运行窗口截图：

| 图片 | 内容与范围 |
|---|---|
| formal-qemu-current.png | 默认 QEMU 8.2.2 正式 hello、自检及 init 回收 |
| formal-grade.png | 原注入和判据的实时完整评分 130/130；另一次输出交错失败保留在报告 |
| formal-cow-current.png | 正式 COW 用户程序与资源回收 |
| formal-exec-current.png | 真实 U 态 exec 替换旧 mm，新程序退出码 42 |

原始 PTY 输出及图片/日志前缀哈希分别见 `../evidence/2026-12-04-review/live-xq6bmjvv/screenshots.json`（评分）和 `../evidence/2026-12-04-review/live-csd1txhw/screenshots.json`（三个用户程序）。图片来自可见 Qt 窗口接收实际进程输出；没有回放历史日志或编辑图像。初次采集的 formal-qemu.png/formal-cow.png/formal-exec.png 因水平滚动位置不佳未作为报告截图使用，原字节保留。

`dual-*.png` 共 12 张，是 QEMU 4.1.1 与其匹配历史 ELF 的双重 GDB 现场。说明见 [双重 GDB 文档](../系统调用双重GDB调试与答辩说明.md)，原始哈希见 `../evidence/2026-12-04-dual-gdb/round-9xjb4jt8/dual-summary.json`，不能把它们标成当前 QEMU 8.2.2 调试图。

重新采集可执行 `QT_QPA_PLATFORM=xcb /home/lhl/anaconda3/bin/python3 report/tools/capture_review.py`（在分支根目录）；新窗口截图写入本目录的独立 live-* 子目录，不覆盖本次图片。

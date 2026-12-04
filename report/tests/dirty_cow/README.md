# Dirty COW 机制对照与受控检查

从实验分支根目录运行 `python3 report/tests/dirty_cow/run.py`。

此入口使用真实生产 `proc.c/pmm.c/vmm.c`、分配器和页表。测试镜像以确定性交错演示缓存旧物理页 pin 后直接写入如何破坏另一进程的数据，再通过真实 `copy_to_user` 和实际 S 态访存验证 COW 隔离，最后检查真正只读 VMA 拒绝及空闲页恢复。`-O0/-O2` 分别构建和运行。

不安全写例程只存在于测试镜像；正式源码没有加入漏洞开关。测试没有运行 Linux 的文件映射、GUP 或 madvise，也没有声称复现 CVE-2016-5195。进程退出后置状态由支架建立，真实用户 exit/wait 生命周期另由正式程序验证。

首次检查因缺少 hello ELF 的链接符号而失败；runner 现嵌入实际构建的 hello ELF，不使用假二进制或假后端。原失败和本次成功日志分别保留在 `report/evidence/2026-12-04-final/dirty-cow-*` 中，完整说明见主报告 Challenge 一节。

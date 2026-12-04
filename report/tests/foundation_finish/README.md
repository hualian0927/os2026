# 基础收尾独立检查

在lab5分支根目录执行：

```bash
conda activate os2026
python3 report/tests/foundation_finish/run.py
```

脚本复用现有RISC-V GCC和QEMU，链接实际entry.S、pmm.c、Best-Fit、trapentry.S及控制台、DTB。kern_init和trap是明确的测试支架，没有fork、exec、exit等生产后端；每个QEMU有8秒超时，仅清理自己启动的进程。日志和独立ELF位于report/evidence/2026-12-04-foundation-finish/printer-*。

## 打印检查

- 在真实satp切到另一个根表后调用实际print_pgdir，而boot_pgdir_va仍指旧根，验证读取的是生效根表。
- 构造三级页表、4KiB、2MiB和1GiB叶项，核对VA/PA闭区间、真实R/W/X/U、A/D及继承的G；相邻4KiB叶合并，根索引255与256不能跨非规范地址空洞合并。
- 1GiB叶目标可以为物理地址0，打印器只能显示它，不能当成下级表或读MMIO。
- 检查U/A/D非叶保留位、末级非叶、保留高位、W无R、未对齐大页、不可读下级物理表和循环引用的诊断。
- SIE原为0/1均恢复；比较整组页表和数据页，确保没有写表或分配页；退出后页数恢复。早于page_init调用时拒绝读取尚未确认的直接映射。

两优化级别均使用真实QEMU，输出按构造的实际PTE/物理地址逐项核对，不只查一个PASS字符串。没有在物理裸模式或Sv48下运行额外镜像，这两种模式仅按代码分支诊断为不支持。

## 仅供讨论的非叶修改实验

脚本生成单独candidate_pmm.c，只将get_pte的两处非叶构造改为ptd_create，原check_pgdir断言保持原样，不修改生产源码或原评分：

1. 调用原check_pgdir，必须在原`boot_pgdir_va[0] & PTE_U`断言处拒绝该候选；输出EXPECTED_ORIGINAL_ASSERT。这是预期矛盾观测，不是自检通过。
2. 另一个独立镜像不调用原自检，只研究该候选的实际硬件访问，验证真实load/store、物理内容和资源恢复；输出CANDIDATE_HARDWARE_PASS。这不是正式内核或评分通过。

本实验不临时改生产PTE来迎合测试，不删除、反转或跳过正式评分断言。拟议的框架/自检一致性修改仅以diff文本交助教确认；生产get_pte与原断言仍保留。

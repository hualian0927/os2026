# Lab5模块三独立检查

在lab5分支根目录执行：

```bash
conda activate os2026
python3 report/tests/module_three/run.py
python3 report/tests/module_three/run_exit_range.py
```

复用RISC-V GCC、QEMU和os2026工具；run.py在-O0/-O2下运行。普通镜像有15秒超时，exit_range小镜像有8秒超时，仅清理本脚本启动的QEMU。

## 实际链接内容

主fixture包含实际proc.c，以访问其静态copy_mm、alloc_proc、copy_thread和管理结构；pmm_driver.c只暴露实际pmm.c中的初始化，不重写分配/映射算法。链接实际vmm.c、SLOB kmalloc.c、Best-Fit、sched.c、进程/Trap汇编、hash.c、DTB、控制台和原test_lab5.c。

真实proc_init通过模块二kernel_thread和模块三do_fork创建init，执行未修改的test_lab5_process_create，并核对其内核帧。为使实际init_main函数指针及引用可链接，脚本用当前Makefile重建并嵌入真实hello ELF；没有运行该ELF或init_main。

随后构造受控父mm，检查：

- 普通fork独立mm/根表/物理页、VMA顺序/范围/权限、整页内容、子修改不改变父内容。
- 稀疏区、跨2MiB表边界、跨1GiB根索引和整个没有映射的VMA。
- 子帧a0=0、输入epc/sp/status/s2保留、可信内核栈位置、真实forkret上下文。
- CLONE_VM只增加mm_count，Page.ref保持映射数；显式copy_range(share=1)则增加页引用。
- PID唯一、哈希查找、全局链、父子兄弟链以及中间子节点删除。
- 18个实际heap/page分配失败点逐个注入，父映射/内容/引用保持，失败不发布进程、物理页和堆对象恢复。
- copy_range显式共享时的表分配失败、目标已有映射拒绝及引用恢复。
- 初始进程上限、人工制造发布前达到上限时的私有/共享mm回滚；成功和失败路径的SIE=0/1恢复。

## 支架与局限

- 故障预算拦截实际管理器alloc回调并委托真实Best-Fit；kmalloc/kfree仅由测试链接器包装，以计数和拒绝指定分配，实际SLOB仍执行。SLOB保留arena页，所以物理页恢复以预热后的缓存状态为基线，另检查所有公开堆对象计数归零。
- do_exit、kmonitor及schedule只有测试链接守卫，若执行就panic，不返回假成功。wakeup_proc是真实sched.c函数；没有重写创建或唤醒算法。
- 子线程没有被实际切入执行。fixture在回收检查时先自行建立退出后的mm/僵尸状态，再调用真实do_wait验证接口；这不是do_exit实现或完整生命周期通过。
- 发布前上限检查使用受控计数变化触发稀有分支，不证明SMP并发正确。测试中sie来源保持0，只有已安装受控Trap入口后才测试SIE=1。
- 生产get_pte的非叶U规则保持不变，所有用户页内容通过真实物理页的内核直映访问；没有将新用户表作为CPU用户态地址空间执行。因此它证明复制与记账，不证明真实U态fork。正式启动仍有已知页表冲突和模块四缺失。
- 原评分只在此运行Process Create检查，不声称Syscall、Process Control或完整grade通过。没有加入COW、换页或任意用户大页复制；copy_range的输入约定为框架的4KiB用户映射。

run_exit_range.py使用独立非活动根表，分别检查跨空洞后的中间表回收，以及清理一个范围时保留范围外的有效映射。修复前两个失败的原始日志和旧源码保存在本轮round-*目录；当前命令复现修复后检查。若需重现旧失败，应在独立副本恢复该旧pmm.c，不回退正式工作区。

模块二旧主机check.c包含自己的do_fork观察替身，与现在实际proc.c中的新定义静态冲突；它未被本轮修改，也不作为当前通过依据。后续如继续使用，应单独更新其隔离链接方案，不能据它的旧替身推断当前真实fork已通过。

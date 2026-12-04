> 2026-12-04 本次复核更新：本文正文保留对应历史阶段及当时的版本限制。当前非叶项修复、QEMU 8.2.2 评分、Dirty COW 对照、截图及已知输出交错风险，以 [主报告](report.md) 与 [审查索引](evidence/2026-12-04-review/summary.json) 为准；不要把历史“待实现/默认环境失败”当作当前状态。

# Lab5 COW挑战实现与验证说明

李华濂，2412351；核验日期：2026-12-04。工程为 `/home/lhl/os2026-lab5/code`，分支为 `lab5`，本轮未提交、未推送。

## 1. 本次完成范围与必做基线

本次在普通fork、进程生命周期及原评分通过以后加入COW。前一阶段的普通fork由我接续完成，模块四也由我接续完成；肖子昂（2412181）已完成的装载、执行、等待等模块二主体及原有署名继续保留，历史迁移来源2312115等标记也保留。本次对`do_wait`的修改仅是COW写回缓冲区的衔接，不把整个函数计为我重新实现。

开始时还没有满足“必做全部通过”的条件，所以我先处理了三个实际阻塞，再冻结普通fork基线。这三个修复与COW增量分开保存。

| 实际问题 | 证据与处理 | 性质 |
| --- | --- | --- |
| QEMU4.1.1下评分GDB报`Truncated register 37 in remote 'g' packet`，内核未继续执行 | 在评分生成的GDB命令中增加`file bin/kernel`和RV64架构设置 | 调试连接适配，没有改评分断言 |
| forktest打印通过，但init最终空闲页少2页 | GDB确认进程数已回到2，SLOB中有整页空闲块；在`kfree`后回收完全空闲的后备页，保留不足一页的两端 | 必做资源回收修复，没有改最终页数断言 |
| divzero输出0，原评分要求-1 | 原C表达式除零属于未定义行为，实际反汇编没有除法；改为真实RV64 `divw`，由处理器计算结果 | 用户测试的RV64适配，原预期文本和分值保留；不是“用户测试源码完全未改” |

评分实际经历116/130、123/130，最后达到130/130。早期连接失败日志也保留，不能把连接失败当作用户程序已执行。

必做证据位于[evidence/2026-12-04-cow-gate/round-tot5ql_6](evidence/2026-12-04-cow-gate/round-tot5ql_6/)，其中`grade-required-final.log`为130/130的完整输出，`forktest-before-gdb.log`、`grade-after-gdb-setup.log`、`grade-after-slob-reclaim.log`保留修复前结果。必做最终控制台日志捕获到12份，最后一份遇到成功清理的文件竞争；完整评分输出仍保留了全部用例结果。本次COW回归另外完整归档了13份控制台日志。

冻结基线在[evidence/2026-12-04-cow/increment-2412351/required-baseline](evidence/2026-12-04-cow/increment-2412351/required-baseline/)，不含COW。96个源码文件的清单见`baseline-source.json`，清单摘要为`a8fbb6465c64c902f43a06b05a29a3996299d9f9ebb778d67010efba92e43ba8`，对应Git HEAD为`091714fca5d4db8aad260f50c8d43d364bdafb74`，但冻结内容还包含已检查的本地改动，不能仅用这个提交号复现。

**COW 增量本身不改页表非叶项；** 该增量在 QEMU 4.1.1 调试构建上验证。默认 QEMU 8.2.2 曾拒绝原 `get_pte` 生成的 U=1 非叶项、而原 `check_pgdir` 又断言该位必须为 1；这一 Sv39 违规已在后续集成阶段单独修复（非叶构造改为 `PTE_V`、非叶断言改为「V 有效且 R/W/X/U/A/D 为 0」），修复后默认 8.2.2 连同 COW 的原评分达到 130/130。COW 增量与该项修复相互独立，没有在 COW 内掩盖该问题。

## 2. 最小改动及接口

相对已经通过的必做基线，COW仅改以下六个生产文件，详见[cow-vs-required-baseline.diff](evidence/2026-12-04-cow/increment-2412351/cow-vs-required-baseline.diff)。

| 文件 | 本次内容 |
| --- | --- |
| `kern/mm/mmu.h` | 用PTE软件保留位bit8定义`PTE_COW=0x100` |
| `kern/mm/vmm.h` | COW事务与写缓冲区准备接口；默认`LAB5_COW=1` |
| `kern/mm/vmm.c` | `cow_lookup`、`dup_mmap_cow`、事务提交/清理、写故障解除、内核写用户缓冲区准备 |
| `kern/process/proc.c` | `copy_mm/do_fork`接入事务；`do_wait`写回前解除COW并重新核验待回收子进程 |
| `kern/trap/trap.c` | 仅接收经过验证的用户态store/AMO页故障，成功后重试原指令 |
| `user/cowtest.c` | 真实用户态测试程序 |

原`dup_mmap`及`copy_range`普通复制实现继续保留，供必做对照。生产默认fork走新的`dup_mmap_cow`，而不是把`copy_range(..., share)`的含义改成COW。`LAB5_COW=0`只用于从编译开始就固定的普通复制对照镜像，不允许运行中切换。

相对冻结基线，`trapentry.S/SAVE_ALL`、`trapframe`、调度、切换、启动汇编、`pmm.c`及`tools/test_lab5.c`、注入器、评分脚本均逐文件保持不变。`load_icode`等模块二主体未重写；`do_wait`保留原策略，只增加本次署名的写回衔接。必做适配中的评分GDB设置和divzero改动已经在冻结基线中，不混入COW差异。

## 3. 状态、引用与TLB约束

`mm_count`表示共享同一个地址空间的进程数量，`Page.ref`表示某物理数据页被映射引用的数量。普通COW fork创建新的mm和页表，数据页暂时共享；`CLONE_VM`继续共享同一个mm，增加`mm_count`，不会因为增加一个进程就重复增加同一PTE的页引用。

| 场景 | 父/当前PTE | 子/另一PTE | 页引用与结果 |
| --- | --- | --- | --- |
| 原可写私有页 | W=1，COW=0 | 尚无 | 引用1 |
| 普通fork成功 | W=0，COW=1 | 同一PPN，W=0，COW=1 | 引用2；父旧可写TLB必须失效 |
| 原本真正只读页fork | W=0，COW=0 | 同一PPN，W=0，COW=0 | 引用增加，但写入不能升级权限 |
| 多引用COW页发生合法写入 | 写入者换新PPN，W=1，COW=0 | 其他PTE不变 | 新页引用1，旧页引用减1 |
| 只剩一个引用的COW页写入 | 同一PPN，W=1，COW=0 | 无其他引用 | 不分配、不复制，引用仍为1 |
| COW复制分配失败 | 原PPN、权限、内容不变 | 其他映射不变 | 返回`-E_NO_MEM`，不能释放旧共享页 |
| 删除/退出 | 清除本地址空间PTE | 其他映射保留 | 引用减1，最后一个引用才释放 |

父页降权用`tlb_invalidate`同步失效；解除COW用实际`page_insert`更新映射和失效。复制后如果页面有执行权限，还执行`fence.i`。这里仅保证当前单hart，未实现多hart TLB shootdown。

## 4. fork的准备、发布与失败清理

`copy_mm`为普通fork建立新的mm和根页表，`dup_mmap_cow`按VMA顺序创建子VMA并建立共享数据页的子PTE。空洞不分配数据页；每个子PTE增加一次页引用。先登记VMA，再填充页表，使部分成功的页表也能由`exit_mmap`清理。

准备阶段持有父mm锁，事务日志只借用父PTE和Page指针，不额外拥有页引用。**所有可能失败的分配完成前，父PTE保持原状。** 子进程内核栈、子帧和上下文准备好以后，`do_fork`在发布临界区重新检查进程上限；通过后调用不分配内存的`cow_fork_commit`，降权父页并刷新TLB，然后完成PID、哈希、父子兄弟链和可运行状态的发布。没有把整个复制过程放进长期关中断区。

准备失败或发布前再次达到进程上限时，释放事务日志和父mm锁，清理未发布子mm的数据映射、各级页表、VMA、根页、内核栈和PCB；原共享mm只减回本次增加的共享计数。原父PTE和原数据内容均保留。发布成功后释放日志，子进程的PTE继续持有其数据页引用。

本实现拒绝可写的同一mm内物理页别名，以及已在别处以普通可写方式共享的数据页，避免fork时只保护部分可写入口。当前程序不会建立这种映射；这是一项明确的支持边界，不能声称支持任意共享内存。只读页共享仍允许。

## 5. 用户写故障和内核写回

`exception_handler`只把来自U态的`CAUSE_STORE_PAGE_FAULT`交给COW处理，使用`tval`定位地址。`cow_resolve_write`要求地址位于允许写的VMA内、通过栈保护检查、已有有效的4KiB用户叶项，并且W=0、COW=1。页表大页、交换项、保留页、空闲块头、无有效引用的页和异常权限组合均拒绝；不会将真正只读页改为可写。

多引用时先分配并复制整页，再替换写入者映射；单引用时只改权限。成功不推进`epc`，让`sret`后重试原store/AMO。数据页分配失败时旧映射不变，异常入口以`-E_NO_MEM`退出当前用户进程；不合法的写故障按原策略退出。任意S态页故障仍是错误，不进行笼统的COW恢复。

内核写用户缓冲区不能只看VMA允许写就直接`memcpy`。`user_write_begin`先核验整个范围、当前mm和权限，持有mm锁，逐页解除COW；成功后`copy_to_user_prepared`再核验可写叶项并写入，`user_write_end`释放锁。原`copy_to_user`接入这套流程。跨页准备中途失败时可能已有部分页合法地私有化，但不会写入任何待传输数据，旧共享页不会被误释放。

`do_wait`沿用肖子昂原来的“写回成功才回收子进程”规则：先找到僵尸，离开中断临界区准备写缓冲区，再进入临界区核对同一个PID、PCB、父进程和僵尸状态。写回失败返回`-E_INVAL`，保留僵尸及其哈希/亲属关系。准备不能在长期关中断区内等待mm锁，回收正在使用的内核栈等原规则也不改变。

## 6. 实际验证及复现

先进入工作树，以下命令会在本次独立证据目录中创建自己的镜像和日志，不改正式测试断言。

```bash
conda activate os2026
cd /home/lhl/os2026-lab5
python3 report/tests/cow/run.py
python3 report/tests/cow/real_user.py
python3 report/tests/cow/full_grade.py
```

| 已执行项目 | 观察与实际结果 | 证据范围 |
| --- | --- | --- |
| 正式源码`make -j2` | 编译及链接成功 | 证明编译；不能单独证明启动 |
| 独立真实函数检查，`-O0/-O2` | 17个分配失败点、发布前进程上限失败、父PTE/页数/堆对象恢复；共享和只读权限、复制、单引用零分配、再次fork均通过 | 链接真实proc/pmm/vmm和分配器，检查实际页表、字节、引用和链表；没有执行用户进程 |
| 内核写准备失败检查，`-O0/-O2` | 跨页第二次分配失败时无有效载荷写入、锁释放、已完成的私有化仍有效；后续恢复成功 | 独立分配失败注入，只作用于测试 |
| 实际`do_wait`写回分配失败 | 保留僵尸、哈希、亲属链；随后正常回收，页数和对象数恢复 | 独立支架手动建立退出后置状态，不冒充真实do_exit运行 |
| CLONE_VM及别名检查 | 共享mm计数与页引用保持区分，从共享mm组再普通fork后私有写正确；不支持的可写别名返回错误 | 元数据检查 |
| 正式`cowtest`，默认优化级别 | 真实ecall、用户store/AMO、父子写隔离、再次fork、wait缓冲区COW、无效指针不消费子进程、只读/零地址写拒绝；`cowtest pass.`及`init check memory pass.` | 正式内核、正式装载/调度/生命周期，无后端替身，QEMU4.1.1（非叶修复后默认8.2.2同样通过） |
| COW正式原评分 | **130/130**，原注入和判据，13份控制台日志归档 | QEMU4.1.1；非叶项Sv39修复后默认8.2.2亦达130/130 |
| 普通复制对照 | 模块三`LAB5_COW=0`下原独立断言在O0/O2通过 | 固定的必做比较镜像，不是COW性能测试 |

最终结果见：

- [独立检查summary](evidence/2026-12-04-cow/increment-2412351/checks-hk_4mg9j/summary.json)及其`cow-O0/console.log`、`cow-O2/console.log`。
- [正式用户测试summary](evidence/2026-12-04-cow/increment-2412351/real-user-eu0prehv/summary.json)、[原始控制台](evidence/2026-12-04-cow/increment-2412351/real-user-eu0prehv/console.log)。
- [COW原评分summary](evidence/2026-12-04-cow/increment-2412351/full-grade-q1vwi5h4/summary.json)、[完整评分输出](evidence/2026-12-04-cow/increment-2412351/full-grade-q1vwi5h4/grade.log)及`archive`中的13份原始日志。
- [普通复制对照](evidence/2026-12-04-module-three/checks-675vhvo3/summary.json)。

独立支架使用单独启动入口和受控分配失败注入，禁止意外调度/Trap；没有往生产源码放空后端。它直接检查PTE、Page.ref、物理内容、进程链和资源数，不只看PASS字符串。正式用户测试则使用实际生产入口和后端，并在测试中的断言成立后打印完成标志。评分归档包装仅在原脚本返回后、自动清理前保存日志，返回原退出码，不改变评分行为。

如果手动演示真实用户程序：

```bash
cd /home/lhl/os2026-lab5/code
make build-cowtest
make qemu QEMU=/home/lhl/anaconda3/envs/os2026/bin/qemu-system-riscv64-debug
# 演示结束按Ctrl+A，再按X退出本次QEMU。
# 恢复默认hello镜像：make build-hello
```

本轮最终已把工作树镜像恢复为默认hello并编译；`cowtest`和评分的匹配ELF/镜像保存在各自证据子目录，不能拿默认hello的符号混调cowtest。

## 7. 尚未验证的边界

本轮未发现已运行COW用例中的新故障；不据此推断实现不存在其他Bug。实际发生并修复的是第1节的必做阻塞，失败日志与修复前源码均保留。

分配失败测试验证了解除COW返回`-E_NO_MEM`及旧映射保持，但尚未在真实用户写故障现场强制耗尽物理页，单独观察异常入口的OOM退出链。未另行动态触发S态非法写的panic，未新增用户取指/加载故障用例，未覆盖跨页或不对齐原子指令、LR/SC、任意嵌套Trap、多hart并发、真实物理CPU、交换或用户大页映射。`copy_to_user`要求目标为当前mm；不提供远程mm写入接口。

Dirty COW的完整Linux漏洞复现不属于本轮已经完成的证据，不能写成已复现或已修复Linux漏洞；本实现已验证的相关防线是内核写回必须经过COW解除，以及检查、解除和写回期间的mm锁。后续若完成指导书要求的漏洞比较或模拟，应另列实际场景、失败和修复证据。

未修改其他实验、未重写Git历史、未提交或推送。本轮公开对话另按当前要求归档到`prompt.md`，不补录此前暂停记录的内容。
